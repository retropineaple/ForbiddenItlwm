#ifndef AWDLIwmSyncSched_hpp
#define AWDLIwmSyncSched_hpp

#include <AWDLElection.hpp>
#include <stdint.h>

namespace ItlAWDL {

enum class IwmSyncReason : uint8_t {
    None = 0,
    Umi = 1,       // Urgent pending Unicast MI from macOS
    AwSlot = 2,    // Aligned EAW AW0 start (Slot 0, Slot 9, active/idle cadence)
    Fallback = 3,  // Overdue or unclocked fallback
};

struct IwmSyncDecision {
    IwmSyncReason reason = IwmSyncReason::None;
    bool isUmi = false;
    uint8_t slot = 0;  // EAW slot 0..15 when clockValid
};

struct IwmSyncScheduler {
    static constexpr uint64_t kEawUS = 65536ULL;
    static constexpr uint64_t kAwStartWindowUS = 16384ULL;   // First AW (16 TU) of the 64-TU EAW
    static constexpr uint64_t kSlot9GuardUS = 4000ULL;       // Skip 2.4->5 GHz switch blind zone on Slot 9
    static constexpr uint64_t kMinGapUS = 8000ULL;           // Minimum spacing between any sync/UMI TX
    static constexpr uint64_t kActiveFallbackUS = 100000ULL; // Unclocked active period
    static constexpr uint64_t kIdleFallbackUS = 45000ULL;    // Idle fallback / Master unaligned discovery
    static constexpr uint64_t kClockedActiveOverdueUS = 3ULL * kEawUS + kAwStartWindowUS;
    static constexpr uint64_t kClockedFollowerIdleOverdueUS = kEawUS + kAwStartWindowUS;

    // Active data slots: 0, 2, 4, 6, 9, 10, 12, 14 (0x5655).
    // Skips Slot 8 (ch 6 away window) and guarantees Slot 0 and Slot 9
    // (post-ch6-visit return slot, after kSlot9GuardUS) emit cleanly on 5 GHz,
    // while keeping total TX cadence (~7.6 frames/s) lower than blind 100 ms (10/s).
    static constexpr uint16_t kActiveSlotMask =
        (1u << 0) | (1u << 2) | (1u << 4) | (1u << 6) |
        (1u << 9) | (1u << 10) | (1u << 12) | (1u << 14);
    static constexpr uint16_t kIdleSlotMask = 0xffffu;

    uint64_t lastSyncUS = 0;
    uint32_t lastSlotKey = 0;
    bool hasLastSlot = false;

    void reset() {
        lastSyncUS = 0;
        lastSlotKey = 0;
        hasLastSlot = false;
    }

    static bool clockEawAt(const Clock &clock, uint64_t nowUS, uint32_t *eawTotal,
                           uint8_t *slot16, uint64_t *intoEawUS) {
        if (clock.eawUS == 0)
            return false;
        uint64_t into = 0;
        const uint32_t eaw = ItlAWDL::clockEawAt(clock, nowUS, &into);
        if (eawTotal)
            *eawTotal = eaw;
        if (slot16)
            *slot16 = static_cast<uint8_t>(eaw & 15u);
        if (intoEawUS)
            *intoEawUS = into;
        return true;
    }

    // Build a 16-bit active sync slot mask from a peer's 16-entry channel sequence,
    // selecting every EAW slot where the peer is explicitly on `ourChannel`.
    // Returns 0 when the peer has no explicit slots on `ourChannel` (caller falls
    // back to kActiveSlotMask).
    static uint16_t buildPresentSlotMask(const uint8_t channels[16], uint8_t ourChannel,
                                         uint8_t entryOffset = 0) {
        if (!channels || !ourChannel)
            return 0;
        uint16_t mask = 0;
        for (unsigned slot = 0; slot < 16; ++slot) {
            if (channels[(slot + entryOffset) & 15u] == ourChannel)
                mask |= static_cast<uint16_t>(1u << slot);
        }
        return mask;
    }

    IwmSyncDecision decide(uint64_t nowUS, bool dataActive, bool umiPending,
                           const Clock &clock, bool clockValid, bool isMaster,
                           uint16_t activeMaskOverride = 0) const {
        if (lastSyncUS != 0 && nowUS < lastSyncUS)
            return IwmSyncDecision{IwmSyncReason::None, false, 0};

        const bool haveLast = lastSyncUS != 0;
        const uint64_t sinceSync = haveLast ? (nowUS - lastSyncUS) : ~0ULL;

        uint32_t eawTotal = 0;
        uint8_t slot = 0;
        uint64_t intoEaw = 0;
        const bool clocked = clockValid && clockEawAt(clock, nowUS, &eawTotal, &slot, &intoEaw);

        // Priority 1: Urgent pending Unicast MI (UMI).
        if (umiPending && sinceSync >= kMinGapUS)
            return IwmSyncDecision{IwmSyncReason::Umi, true, clocked ? slot : static_cast<uint8_t>(0)};

        // Priority 2: Clocked AW0-aligned broadcast sync.
        if (clocked) {
            const uint16_t activeMask = activeMaskOverride ? activeMaskOverride : kActiveSlotMask;
            const uint16_t mask = dataActive ? activeMask : kIdleSlotMask;
            const bool slotSelected = (mask & (1u << slot)) != 0;
            const bool slotNew = !hasLastSlot || eawTotal != lastSlotKey;
            const uint64_t minIntoEaw = (dataActive && slot == 9) ? kSlot9GuardUS : 0ULL;
            if (slotSelected && slotNew && intoEaw >= minIntoEaw && intoEaw < kAwStartWindowUS && sinceSync >= kMinGapUS)
                return IwmSyncDecision{IwmSyncReason::AwSlot, false, slot};

            if (dataActive) {
                if (slot == 9 && intoEaw < kSlot9GuardUS)
                    return IwmSyncDecision{IwmSyncReason::None, false, slot};
                if (!haveLast || sinceSync >= kClockedActiveOverdueUS)
                    return IwmSyncDecision{IwmSyncReason::Fallback, false, slot};
            } else {
                if (isMaster && (!haveLast || sinceSync >= kIdleFallbackUS))
                    return IwmSyncDecision{IwmSyncReason::Fallback, false, slot};
                if (!isMaster && (!haveLast || sinceSync >= kClockedFollowerIdleOverdueUS))
                    return IwmSyncDecision{IwmSyncReason::Fallback, false, slot};
            }
            return IwmSyncDecision{IwmSyncReason::None, false, slot};
        }

        // Priority 3: Unclocked fallback.
        const uint64_t period = dataActive ? kActiveFallbackUS : kIdleFallbackUS;
        if (!haveLast || sinceSync >= period)
            return IwmSyncDecision{IwmSyncReason::Fallback, false, 0};
        return IwmSyncDecision{IwmSyncReason::None, false, 0};
    }

    void noteSent(uint64_t nowUS, const IwmSyncDecision &decision,
                  const Clock &clock, bool clockValid) {
        lastSyncUS = nowUS;
        if (decision.reason == IwmSyncReason::AwSlot && clockValid) {
            uint32_t eawTotal = 0;
            if (clockEawAt(clock, nowUS, &eawTotal, nullptr, nullptr)) {
                lastSlotKey = eawTotal;
                hasLastSlot = true;
            }
        }
    }
};

} // namespace ItlAWDL

#endif /* AWDLIwmSyncSched_hpp */
