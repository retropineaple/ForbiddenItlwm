// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace ItlIwmAWDL {

constexpr uint8_t socialChannels[] = {6, 44, 149};
constexpr uint32_t rocAuxMac = 4;
constexpr unsigned rocMaxVisits = 96;
constexpr uint64_t rocRestUS = 2000000;
// Advance by 48 TU relative to a 16-slot (1024 TU) AWDL cycle. Even with
// three channels in rotation, each channel samples a changing peer phase.
constexpr uint64_t rocProbePeriodUS = 1072 * 1024;
constexpr unsigned rocDiagnosticChannels[] = {6, 40, 44, 149};
struct RocMccProfile {
    uint32_t status = 0, count = 0;
    uint16_t country = 0;
    uint8_t source = 0, mask = 0, listenMask = 0;
    uint32_t flags[sizeof(rocDiagnosticChannels) / sizeof(rocDiagnosticChannels[0])] = {};
};
constexpr uint64_t rocNotifyTimeoutUS = 250000;
constexpr unsigned rocTxDurationTU = 76;
// Request the auxiliary window 48 TU before its advertised slot. The firmware
// starts it 40 TU after the command, leaving an 8 TU processing margin before
// the peer's 64 TU receive slot while giving the host more time to queue it.
constexpr unsigned rocTxDelayTU = 40;
constexpr uint64_t rocTxLeadUS = 48 * 1024;
constexpr uint64_t rocTxSlotUS = 64 * 1024;
constexpr uint64_t rocTxCycleUS = 8 * rocTxSlotUS;
constexpr uint64_t rocTxPlanCycleUS = 16 * rocTxSlotUS;
constexpr uint64_t rocTxGuardUS = 2000;
constexpr uint64_t rocTxTestUS = 600000000;

// The native uptime AWDL clock has epoch zero. ROC mode is explicit; a zero
// clock epoch must never be reused as the "not a ROC request" sentinel.
constexpr bool rocSyncPlanRequested(bool rocMode, uint64_t clockEpochUS)
{
    (void)clockEpochUS;
    return rocMode;
}

enum RocTxGate : uint32_t {
    rocTxGateDisabled       = 1U << 0,
    rocTxGatePhase          = 1U << 1,
    rocTxGateChannel        = 1U << 2,
    rocTxGateChannelMap     = 1U << 3,
    rocTxGatePlanSlot       = 1U << 4,
    rocTxGateHomeChannel    = 1U << 5,
    rocTxGateBusy           = 1U << 6,
    rocTxGateTestWindow     = 1U << 7,
    rocTxGateBeforeSlot     = 1U << 8,
    rocTxGateScanGuard      = 1U << 9,
    rocTxGateStartAlignment = 1U << 10,
    rocTxGateClockRead      = 1U << 11,
    rocTxGateDwell           = 1U << 12,
    rocTxGateRingBusy        = 1U << 13,
    rocTxGateAntenna          = 1U << 14,
    rocTxGateBuild             = 1U << 15,
    rocTxGateFrame              = 1U << 16,
    rocTxGateRate                = 1U << 17,
    rocTxGateEnqueue             = 1U << 18,
    rocTxGateScheduleLate       = 1U << 19,
    rocTxGateWindowNoSync       = 1U << 20,
    rocTxGateListenerUnbound    = 1U << 21,
    rocTxGateNativeAddress      = 1U << 22,
    rocTxGateHomeMismatch       = 1U << 23,
    rocTxGateAddressMismatch    = 1U << 24,
    rocTxGateNoStartEvent       = 1U << 25,
};

struct RocTxPreflight {
    bool enabled = false;
    bool running = false;
    bool channelMatches = false;
    bool channelMapKnown = false;
    bool planSlotAllowed = false;
    bool homeMatches = false;
    bool quiet = false;
    bool testWindowOpen = false;
    bool slotDue = false;
    bool scanGuardClear = false;
};

constexpr uint32_t rocTxPreflightGateMask(const RocTxPreflight &state)
{
    uint32_t gates = 0;
    if (!state.enabled) gates |= rocTxGateDisabled;
    if (!state.running) gates |= rocTxGatePhase;
    if (!state.channelMatches) gates |= rocTxGateChannel;
    if (!state.channelMapKnown) gates |= rocTxGateChannelMap;
    if (!state.planSlotAllowed) gates |= rocTxGatePlanSlot;
    if (!state.homeMatches) gates |= rocTxGateHomeChannel;
    if (!state.quiet) gates |= rocTxGateBusy;
    if (!state.testWindowOpen) gates |= rocTxGateTestWindow;
    if (!state.slotDue) gates |= rocTxGateBeforeSlot;
    if (!state.scanGuardClear) gates |= rocTxGateScanGuard;
    return gates;
}

struct RocTxContext {
    bool addressReady = false;
    bool homeMatches = false;
    bool addressMatches = false;
};

constexpr uint32_t rocTxContextGateMask(const RocTxContext &context)
{
    uint32_t gates = 0;
    if (!context.addressReady) gates |= rocTxGateNativeAddress;
    if (!context.homeMatches) gates |= rocTxGateHomeMismatch;
    if (context.addressReady && !context.addressMatches) gates |= rocTxGateAddressMismatch;
    return gates;
}

constexpr bool rocTxWindowOpen(uint64_t now, uint64_t stopAt)
{
    return stopAt && now < stopAt;
}

constexpr bool rocTxWindowExpired(uint64_t now, uint64_t stopAt)
{
    return stopAt && now >= stopAt;
}

constexpr uint32_t rocTxLatenessUS(uint64_t now, uint64_t slot)
{
    const uint64_t delta = now > slot ? now - slot : 0;
    return delta > 0xffffffffULL ? 0xffffffffU : uint32_t(delta);
}

constexpr uint32_t rocTxEarlyUS(uint64_t now, uint64_t slot)
{
    const uint64_t delta = slot > now ? slot - now : 0;
    return delta > 0xffffffffULL ? 0xffffffffU : uint32_t(delta);
}

constexpr uint16_t rocTxPlanSlotBit(unsigned slot)
{
    return slot < 16 ? uint16_t(1U << slot) : 0;
}

// macOS indexes its native 16-entry plan from its uptime AWDL clock, whose
// extended-AW epoch is zero. Keep auxiliary visits on those same boundaries;
// rebasing the plan for each probe would put the channel entries in different
// windows from the ones advertised by the native interface.
constexpr unsigned rocTxPlanSlotAt(uint64_t timeUS)
{
    return unsigned((timeUS / rocTxSlotUS) & 15);
}

constexpr uint64_t rocTxPlanSlotStartAfter(uint64_t nowUS, unsigned planSlot,
                                           unsigned minimumAheadSlots = 2)
{
    if (planSlot >= 16)
        return 0;
    const uint64_t eaw = nowUS / rocTxSlotUS;
    uint64_t ahead = (planSlot - unsigned(eaw & 15)) & 15;
    if (ahead < minimumAheadSlots)
        ahead += ((minimumAheadSlots - ahead + 15) / 16) * 16;
    return (eaw + ahead) * rocTxSlotUS;
}

constexpr bool rocTxDtim(unsigned beaconTU, unsigned dtim)
{
    return uint64_t(beaconTU) * dtim >= rocTxDurationTU + 20;
}

inline void rocTxSchedule(uint8_t first, uint8_t second, uint8_t (&slots)[16])
{
    for (unsigned i = 0; i < 16; ++i)
        slots[i] = 0;
    slots[0] = first;
    slots[8] = second ? second : first;
}

// GP2 is a wrapping 32-bit microsecond device clock. Accept only small
// deltas from this command's device and host clock sample.
constexpr bool rocTxAligned(uint64_t sample, uint32_t requestGp2, uint32_t startGp2,
                            uint64_t slot)
{
    const uint32_t delay = startGp2 - requestGp2;
    const uint64_t start = sample + delay;
    return delay <= rocTxDelayTU * 1024 && start + rocTxGuardUS <= slot &&
        start + rocTxDurationTU * 1024 >= slot + rocTxSlotUS + rocTxGuardUS;
}

constexpr bool rocTxCanPost(uint64_t now, uint64_t slot, uint32_t gp2, uint32_t startGp2,
                            uint32_t lifetime)
{
    const uint32_t elapsed = gp2 - startGp2;
    return now >= slot && now + lifetime + rocTxGuardUS <= slot + rocTxSlotUS &&
        uint64_t(elapsed) + lifetime + rocTxGuardUS <= rocTxDurationTU * 1024;
}

constexpr bool rocTxCompletionMatches(unsigned index, unsigned ownedIndex, unsigned head,
                                      unsigned tail, unsigned next, unsigned queued)
{
    return queued == 1 && index == ownedIndex && index == tail && next == head;
}

constexpr bool rocChannelAllowed(uint32_t flags)
{
    // Intel NVM/MCC flags: VALID, ACTIVE and 20 MHz, without RADAR.
    constexpr uint32_t required = (1U << 0) | (1U << 3) | (1U << 8);
    return (flags & required) == required && !(flags & (1U << 4));
}

constexpr bool rocListenChannelAllowed(uint32_t flags)
{
    // Passive channels may be visited for RX only. Keep the channel valid at
    // 20 MHz and reject radar/DFS channels; this does not grant TX permission.
    constexpr uint32_t required = (1U << 0) | (1U << 8);
    return (flags & required) == required && !(flags & ((1U << 4) | (1U << 7)));
}

inline uint8_t rocAllowedChannels(const uint8_t *channels, const uint32_t *flags, size_t count)
{
    uint8_t mask = 0;
    for (unsigned i = 0; i < sizeof(socialChannels); ++i) {
        for (size_t entry = 0; entry < count; ++entry) {
            if (channels[entry] == socialChannels[i] && rocChannelAllowed(flags[entry]))
                mask |= 1U << i;
        }
    }
    return mask;
}

inline uint8_t rocListenAllowedChannels(const uint8_t *channels, const uint32_t *flags, size_t count)
{
    uint8_t mask = 0;
    for (unsigned i = 0; i < sizeof(socialChannels); ++i) {
        for (size_t entry = 0; entry < count; ++entry) {
            if (channels[entry] == socialChannels[i] && rocListenChannelAllowed(flags[entry]))
                mask |= 1U << i;
        }
    }
    return mask;
}

constexpr uint8_t rocNextChannel(unsigned station, unsigned visit, uint8_t mask)
{
    // Start in the AP's band, preferring 149 near the upper 5 GHz channels.
    const unsigned first = station <= 14 ? 0 : station < 149 ? 1 : 2;
    uint8_t eligible[sizeof(socialChannels)] = {};
    unsigned count = 0;
    for (unsigned i = 0; i < sizeof(socialChannels); ++i) {
        const unsigned slot = (first + i) % sizeof(socialChannels);
        if ((mask & (1U << slot)) && socialChannels[slot] != station)
            eligible[count++] = socialChannels[slot];
    }
    return count ? eligible[visit % count] : 0;
}

struct RocChannelPlan {
    uint8_t first = 0, second = 0, requestedMask = 0;
};

inline RocChannelPlan rocChannelPlan(const uint8_t *requested, size_t count, unsigned station,
                                     uint8_t allowedMask, unsigned fallbackVisit = 0)
{
    RocChannelPlan result{};
    unsigned counts[sizeof(socialChannels)] = {};
    if (requested) {
        for (size_t entry = 0; entry < count; ++entry) {
            for (unsigned index = 0; index < sizeof(socialChannels); ++index) {
                if (requested[entry] == socialChannels[index] && requested[entry] != station) {
                    result.requestedMask |= uint8_t(1U << index);
                    if (allowedMask & (1U << index))
                        ++counts[index];
                }
            }
        }
    }
    // Prefer channels macOS names most often; channel order breaks ties.
    unsigned firstIndex = sizeof(socialChannels), secondIndex = sizeof(socialChannels);
    for (unsigned index = 0; index < sizeof(socialChannels); ++index) {
        if (!counts[index]) continue;
        if (firstIndex == sizeof(socialChannels) || counts[index] > counts[firstIndex]) {
            secondIndex = firstIndex;
            firstIndex = index;
        } else if (secondIndex == sizeof(socialChannels) || counts[index] > counts[secondIndex]) {
            secondIndex = index;
        }
    }
    if (firstIndex != sizeof(socialChannels)) {
        result.first = socialChannels[firstIndex];
        if (secondIndex != sizeof(socialChannels))
            result.second = socialChannels[secondIndex];
        return result;
    }
    // The bounded legacy fallback is only for the period before macOS has a
    // plan. A stable but empty/ineligible native plan must not become a guessed
    // channel list.
    if (!requested || !count)
        result.first = rocNextChannel(station, fallbackVisit, allowedMask);
    return result;
}

struct RocSyncPlan {
    uint8_t channels[16] = {};
    uint16_t txSlots = 0;
    uint8_t requestedMask = 0;
};

inline int rocSocialChannelIndex(uint8_t channel)
{
    for (unsigned index = 0; index < sizeof(socialChannels); ++index)
        if (channel == socialChannels[index])
            return int(index);
    return -1;
}

// Keep macOS's 16-slot order. The associated channel is kept as a home-channel
// slot; other channels survive only when the current firmware/host masks allow
// at least listening. txSlots separately marks entries where active TX is
// permitted, so a passive listen-only channel is never used for transmission.
inline RocSyncPlan rocSyncPlan(const uint8_t *requested, size_t count, unsigned home,
                               uint8_t txMask, uint8_t listenMask)
{
    RocSyncPlan result{};
    if (!requested)
        return result;
    if (count > 16)
        count = 16;
    for (size_t slot = 0; slot < count; ++slot) {
        const uint8_t channel = requested[slot];
        const int index = rocSocialChannelIndex(channel);
        if (index >= 0 && channel != home)
            result.requestedMask |= uint8_t(1U << index);
        if (!channel)
            continue;
        if (channel == home) {
            result.channels[slot] = channel;
            continue;
        }
        if (index < 0)
            continue;
        const uint8_t bit = uint8_t(1U << index);
        if (!((txMask | listenMask) & bit))
            continue;
        result.channels[slot] = channel;
        if (txMask & bit)
            result.txSlots |= uint16_t(1U << slot);
    }
    // The legacy encoding requires a nonzero first entry. Use the associated
    // channel there when macOS left it empty or the current policy filtered it.
    if (!result.channels[0] && home)
        result.channels[0] = uint8_t(home);
    return result;
}

inline unsigned rocSyncNextSlot(const RocSyncPlan &plan, unsigned home, unsigned after,
                                bool transmitOnly, unsigned minimumGapSlots = 2)
{
    for (unsigned distance = minimumGapSlots; distance <= 16 + minimumGapSlots; ++distance) {
        const unsigned slot = (after + distance) & 15;
        const uint8_t channel = plan.channels[slot];
        if (!channel || channel == home || (transmitOnly && !(plan.txSlots & (1U << slot))))
            continue;
        return slot;
    }
    return 16;
}

constexpr uint8_t rocChannelForCycle(const RocChannelPlan &plan, unsigned cycle)
{
    return (plan.second && (cycle & 1)) ? plan.second : plan.first;
}

constexpr unsigned rocDurationTU(unsigned beaconTU, unsigned dtimPeriod)
{
    // Require known DTIM timing and a wide margin for station traffic.
    const unsigned dtimTU = beaconTU * dtimPeriod;
    return dtimTU >= 96 ? 24 : 0;
}

// Legacy HS20 HOT_SPOT_CMD with the extended channel layout used by API-46.
// Wire layout from Linux iwlwifi fw/api/time-event.h and YammyItlwm's AUX ROC
// proof of concept. The normal station's MAC and PHY bindings stay untouched.
struct RocCommand {
    uint8_t bytes[44];
};

inline void rocPut32(uint8_t *p, uint32_t value)
{
    for (unsigned i = 0; i < 4; ++i)
        p[i] = uint8_t(value >> (i * 8));
}

inline RocCommand rocCommand(uint8_t channel, uint8_t auxStation, const uint8_t *address,
                             uint32_t gp2, unsigned duration, unsigned delay = 20)
{
    RocCommand command = {};
    rocPut32(command.bytes, rocAuxMac);
    rocPut32(command.bytes + 4, 1); // ADD
    rocPut32(command.bytes + 12, auxStation);
    rocPut32(command.bytes + 16, channel);
    command.bytes[20] = channel <= 14 ? 1 : 0;
    for (unsigned i = 0; i < 6; ++i)
        command.bytes[24 + i] = address[i];
    rocPut32(command.bytes + 32, gp2);
    rocPut32(command.bytes + 36, delay);
    rocPut32(command.bytes + 40, duration);
    return command;
}

struct RocEvent {
    uint32_t uid, action, status;
    uint32_t gp2 = 0;
};

// One outstanding command. The interrupt can deliver START and END before
// the synchronous command waiter resumes with the reply and its UID.
struct RocWindow {
    enum Phase { Idle, Submitted, Waiting, Running, Done, Uncertain };
    Phase phase = Idle;
    uint32_t uid = 0, startGp2 = 0, dwellUS = 0;
    RocEvent early[2] = {};
    unsigned earlyCount = 0;
    unsigned starts = 0, ends = 0;

    void notify(RocEvent event)
    {
        if (phase == Submitted) {
            if (earlyCount < 2)
                early[earlyCount++] = event;
            else
                phase = Uncertain;
            return;
        }
        if ((phase != Waiting && phase != Running) || uid != event.uid)
            return;
        if (!event.status || (event.action & 2)) {
            if (event.status && (event.action & 2) && phase == Running)
                dwellUS = event.gp2 - startGp2;
            ends += (event.action & 2) != 0;
            phase = Done;
        } else if (phase == Waiting && (event.action & 1)) {
            ++starts;
            startGp2 = event.gp2;
            phase = Running;
        }
    }

    void reply(uint32_t replyUid, uint32_t status)
    {
        if (phase != Submitted)
            return;
        uid = replyUid;
        if (status) {
            phase = earlyCount ? Uncertain : Done;
            return;
        }
        phase = Waiting;
        for (unsigned i = 0; i < earlyCount; ++i)
            notify(early[i]);
    }
};
}
