#pragma once
// Peer availability-window send gate for hal_iwm (-itlawdliwmawsync).
//
// Aligns hal_iwm with hal_iwx while handling flexible (0 / 0xffff) peer slots:
// - Never pause on channel == 0 (0xffff unspecified/flexible slot in TLV 18):
//   peers actively exchange data on our channel during 0-slots, and treating
//   them as Away starves both TX and RX ACKs.
// - Only pause when the peer's schedule explicitly names a non-zero foreign
//   channel (e.g. ch 6 for 65.5 ms), AND only when the caller is in active
//   bulk TX without concurrent bulk RX (aligning with hal_iwx PeerBulkState so
//   RX-side QUIC ACKs and low-rate control frames are never blocked).
// - Cap a foreign-channel Away pause at kAwayMaxWaitUS (75 ms, enough to cross
//   a single 65.5 ms ch 6 slot + margins). Once exhausted, stay open for the
//   remainder of that foreign-channel run instead of sawtoothing pause/open.
// - SendGate::Doze keeps the lightweight 18 ms wait (covering 1 AW + margin)
//   at the start of an AW (4 ms awake window) when idle (`dozing == true`) and
//   on our channel, matching hal_iwx iface161 setup gating.
// - Exposes inForeignDrain() (10 ms before an explicit foreign-channel slot)
//   so bulk TX stops feeding new frames early and in-flight A-MPDUs drain
//   naturally before the 5 ms hardware DISABLE_TX pause.
// - Exposes shouldSkipBaForAway() so 0% BA notifications from in-flight frames
//   during or immediately after an explicit foreign-channel Away window do not
//   pollute TxBaRateStepper.
#include "AWDLPeerSchedule.hpp"

namespace ItlAWDL {

struct IwmAwSyncGate {
    static constexpr uint64_t kAwWindowUS = 4000;
    static constexpr uint64_t kDozeMaxWaitUS = 18000;
    static constexpr uint64_t kAwayMaxWaitUS = 75000;
    // Extended Away ceiling for non-social shared-PHY channels (e.g. ch 48) where
    // the peer spends 4-6 consecutive slots (262-393 ms) on ch 149 before returning.
    static constexpr uint64_t kMultiSlotAwayMaxWaitUS = kPeerPauseCeilingUS;
    static constexpr uint64_t kAwayBaGraceUS = 15000;
    // Stop feeding new frames to the aggregate queue 10 ms before an explicit
    // foreign-channel slot (e.g. ch 6) so in-flight A-MPDUs drain naturally
    // before the kForeignPauseEarlyUS hardware DISABLE_TX pause.
    static constexpr uint64_t kForeignDrainEarlyUS = 10000;
    // Pause 5 ms before an explicit foreign-channel slot (e.g. ch 6) so any
    // in-flight A-MPDU (up to 4 ms agg_time_limit) finishes on-channel before
    // the peer tunes away, eliminating boundary retries and TX DELBA.
    static constexpr uint64_t kForeignPauseEarlyUS = 5000;

    bool awayActive = false;
    bool awayExhausted = false;
    uint64_t awaySinceUS = 0;
    uint64_t awayLimitUS = 0;
    uint64_t lastAwayUS = 0;
    PeerBulkState bulk = {};

    uint32_t defer = 0;
    uint32_t late = 0;
    uint32_t awayPauses = 0;
    uint32_t awayDefer = 0;
    uint32_t awayForced = 0;

    void clearAway() {
        awayActive = false;
        awayExhausted = false;
        awaySinceUS = 0;
        awayLimitUS = 0;
    }

    void resetState() {
        clearAway();
        lastAwayUS = 0;
        bulk.active = false;
        bulk.quietChecks = 0;
        bulk.lastUS = 0;
        bulk.lastFrames = 0;
    }

    void resetAll() {
        resetState();
        bulk = {};
        defer = 0;
        late = 0;
        awayPauses = 0;
        awayDefer = 0;
        awayForced = 0;
    }

    bool noteBulkTx(uint64_t nowUS, uint32_t bigTxFrames) {
        return bulk.note(nowUS, bigTxFrames);
    }

    static bool isForeignChannelEntry(const PeerSchedule &sched, uint32_t eaw) {
        const uint8_t ch = sched.channels[(eaw + sched.entryOffset()) % kPeerSeqEntries];
        return ch != 0 && ch != sched.ourChannel;
    }

    static bool inForeignAway(const PeerSchedule &sched, uint64_t nowUS) {
        if (!sched.known() || !sched.fresh(nowUS) || !sched.eawUS)
            return false;
        uint64_t into = 0;
        const uint32_t eaw = sched.eawAt(nowUS, &into);
        if (isForeignChannelEntry(sched, eaw))
            return true;
        if (sched.eawUS - into <= kForeignPauseEarlyUS && isForeignChannelEntry(sched, eaw + 1))
            return true;
        if (into < kPeerResumeLateUS && isForeignChannelEntry(sched, eaw - 1))
            return true;
        return false;
    }

    static bool inForeignDrain(const PeerSchedule &sched, uint64_t nowUS) {
        if (!sched.known() || !sched.fresh(nowUS) || !sched.eawUS)
            return false;
        if (inForeignAway(sched, nowUS))
            return true;
        uint64_t into = 0;
        const uint32_t eaw = sched.eawAt(nowUS, &into);
        if (sched.eawUS - into <= kForeignDrainEarlyUS && isForeignChannelEntry(sched, eaw + 1))
            return true;
        return false;
    }

    static uint64_t usUntilForeignAwayEnds(const PeerSchedule &sched, uint64_t nowUS) {
        if (!sched.known() || !sched.fresh(nowUS) || !sched.eawUS)
            return 0;
        uint64_t into = 0;
        uint32_t eaw = sched.eawAt(nowUS, &into);
        if (!isForeignChannelEntry(sched, eaw)) {
            if (into < kPeerResumeLateUS && isForeignChannelEntry(sched, eaw - 1))
                return kPeerResumeLateUS - into;
            if (sched.eawUS - into <= kForeignPauseEarlyUS && isForeignChannelEntry(sched, eaw + 1)) {
                uint64_t ahead = (sched.eawUS - into) + kPeerResumeLateUS;
                ++eaw;
                for (unsigned k = 0; k < kPeerSeqEntries && isForeignChannelEntry(sched, eaw); ++k, ++eaw)
                    ahead += sched.eawUS;
                return ahead;
            }
            return 0;
        }
        uint64_t ahead = (sched.eawUS - into) + kPeerResumeLateUS;
        ++eaw;
        for (unsigned k = 0; k < kPeerSeqEntries && isForeignChannelEntry(sched, eaw); ++k, ++eaw)
            ahead += sched.eawUS;
        return ahead;
    }

    static uint64_t foreignPauseLimitUS(const PeerSchedule &sched, uint64_t nowUS,
                                        uint64_t maxWaitUS = kAwayMaxWaitUS) {
        const uint64_t untilEnd = usUntilForeignAwayEnds(sched, nowUS);
        if (untilEnd == 0)
            return 0;
        const uint64_t limit = untilEnd + 2000;
        const uint64_t ceiling = maxWaitUS ? maxWaitUS : kAwayMaxWaitUS;
        return limit > ceiling ? ceiling : limit;
    }

    // Returns true when the caller should hold TX on this tick.
    bool shouldWait(const PeerSchedule &sched, uint64_t nowUS, uint64_t *waitUS,
                    bool dozing, bool allowAwayPause = false,
                    uint64_t maxAwayWaitUS = kAwayMaxWaitUS) {
        if (!waitUS)
            return false;
        if (!sched.known() || !sched.fresh(nowUS) || !sched.eawUS) {
            clearAway();
            return false;
        }
        if (!inForeignAway(sched, nowUS)) {
            // Peer is on our channel or in a flexible (0 / 0xffff) slot.
            clearAway();
            if (dozing) {
                uint64_t into = 0;
                const uint32_t eaw = sched.eawAt(nowUS, &into);
                if (sched.presentInEntry(eaw) && into % sched.awUS() >= kAwWindowUS) {
                    const uint64_t wait = sched.usUntilPresentAw(nowUS, false);
                    if (wait == 0 || wait > kDozeMaxWaitUS) {
                        ++late;
                        return false;
                    }
                    *waitUS = wait;
                    ++defer;
                    return true;
                }
            }
            return false;
        }
        // Explicit foreign-channel Away window (ch != 0 && ch != ourChannel).
        lastAwayUS = nowUS;
        if (!allowAwayPause) {
            awayActive = false;
            awaySinceUS = 0;
            awayLimitUS = 0;
            return false;
        }
        if (awayExhausted) {
            ++late;
            return false;
        }
        if (!awayActive) {
            const uint64_t limit = foreignPauseLimitUS(sched, nowUS, maxAwayWaitUS);
            if (limit == 0)
                return false;
            awayActive = true;
            awaySinceUS = nowUS;
            awayLimitUS = limit;
            ++awayPauses;
        }
        const uint64_t elapsed = nowUS >= awaySinceUS ? nowUS - awaySinceUS : 0;
        if (elapsed >= awayLimitUS) {
            awayActive = false;
            awaySinceUS = 0;
            awayLimitUS = 0;
            awayExhausted = true;
            ++awayForced;
            return false;
        }
        const uint64_t remaining = awayLimitUS - elapsed;
        uint64_t wait = usUntilForeignAwayEnds(sched, nowUS);
        if (wait == 0 || wait > remaining)
            wait = remaining;
        *waitUS = wait;
        ++defer;
        ++awayDefer;
        return true;
    }

    // True when a BA notification arriving at `nowUS` falls inside or right
    // after an explicit foreign-channel Away window and should not pollute
    // rate-stepper statistics.
    bool shouldSkipBaForAway(const PeerSchedule &sched, uint64_t nowUS) const {
        if (inForeignAway(sched, nowUS))
            return true;
        if (awayActive)
            return true;
        if (lastAwayUS && nowUS >= lastAwayUS && nowUS - lastAwayUS < kAwayBaGraceUS)
            return true;
        return false;
    }
};

} // namespace ItlAWDL
