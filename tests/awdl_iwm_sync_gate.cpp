#include <AWDLIwmSyncGate.hpp>
#include <cassert>
#include <cstdio>

namespace {

// Build a PeerSchedule anchored at `anchorTimeUS` (start of EAW 0) with the
// given 16-entry channel sequence and `assumeZero = true`.
ItlAWDL::PeerSchedule makeSchedule(const uint8_t seq[16], uint64_t anchorTimeUS,
                                   uint8_t ourChannel = 149) {
    ItlAWDL::PeerSchedule s{};
    s.assumeZero = true;
    s.reset();
    ItlAWDL::PeerSyncInfo info{};
    info.awCounter = 0;       // EAW 0
    info.awPeriodTU = 16;     // 16 TU = 16384 us; 1 EAW = 65536 us
    info.downCounterTU = 64;  // full 64 TU left in EAW 0
    info.presenceMode = 4;
    for (unsigned k = 0; k < 16; ++k)
        info.channels[k] = seq[k];
    s.note(info, anchorTimeUS, ourChannel);
    assert(s.known());
    assert(s.eawUS == 65536);
    assert(s.awUS() == 16384);
    return s;
}

void testFlexibleZeroSlotsNeverPause() {
    using namespace ItlAWDL;
    // Peer advertises many 0 (0xffff flexible/unspecified) slots plus one
    // explicit foreign channel (ch 6 at slot 8).
    const uint8_t seq[16] = {
        149, 0, 0, 0, 0, 0, 0, 0,
        6,
        0, 149, 0, 0, 0, 0, 0
    };
    const uint64_t t0 = 1000000ULL;
    PeerSchedule sched = makeSchedule(seq, t0);
    IwmAwSyncGate gate{};
    uint64_t waitUS = 0;

    // Walk across flexible 0-slots 1..7 (up to 6 ms before slot 8): never pause
    // and never skip BA stats.
    const uint64_t zeroStart = t0 + 1ULL * 65536ULL;
    const uint64_t beforeSlot8 = t0 + 8ULL * 65536ULL - IwmAwSyncGate::kForeignPauseEarlyUS - 1000;
    for (uint64_t t = zeroStart; t <= beforeSlot8; t += 4000) {
        assert(!gate.shouldWait(sched, t, &waitUS, false, true));
        assert(!gate.shouldSkipBaForAway(sched, t));
    }
    assert(gate.awayPauses == 0 && gate.awayDefer == 0 && gate.late == 0);

    // Slot 8 (ch 6): pauses cleanly during active bulk TX (allowAwayPause=true).
    const uint64_t slot8Start = t0 + 8ULL * 65536ULL;
    assert(gate.shouldWait(sched, slot8Start + 10000, &waitUS, false, true));
    assert(waitUS > 0 && waitUS <= IwmAwSyncGate::kAwayMaxWaitUS);
    assert(gate.shouldSkipBaForAway(sched, slot8Start + 10000));
    assert(gate.awayPauses == 1);

    // Slot 9 (flexible 0-slot) immediately opens once the 1 ms late margin passes.
    const uint64_t slot9Open = t0 + 9ULL * 65536ULL + kPeerResumeLateUS + 500;
    assert(!gate.shouldWait(sched, slot9Open, &waitUS, false, true));
    assert(!gate.awayActive);
}

void testDataInfraIdleCrossesChannel6Cleanly() {
    using namespace ItlAWDL;
    // Data + Infra Idle: 15 slots on ch 149, slot 8 on ch 6 (65.536 ms).
    const uint8_t seq[16] = {
        149, 149, 149, 149, 149, 149, 149, 149,
        6,
        149, 149, 149, 149, 149, 149, 149
    };
    const uint64_t t0 = 2000000ULL;
    PeerSchedule sched = makeSchedule(seq, t0);
    IwmAwSyncGate gate{};

    // Slot 7 middle: on ch 149, bulk TX -> Open.
    uint64_t waitUS = 999;
    const uint64_t slot7Mid = t0 + 7ULL * 65536ULL + 30000ULL;
    assert(!gate.shouldWait(sched, slot7Mid, &waitUS, false, true));
    assert(!gate.shouldSkipBaForAway(sched, slot7Mid));
    assert(gate.awayPauses == 0 && gate.late == 0);

    // Walk across the entire slot 8 Away run (5 ms early + 65.536 ms ch 6 + 1 ms late)
    // in 2 ms ticks.
    const uint64_t slot8Start = t0 + 8ULL * 65536ULL;
    const uint64_t awayBegin = slot8Start - IwmAwSyncGate::kForeignPauseEarlyUS;
    const uint64_t awayEnd = slot8Start + 65536ULL + kPeerResumeLateUS;
    unsigned deferredTicks = 0;
    for (uint64_t t = awayBegin; t < awayEnd; t += 2000) {
        waitUS = 0;
        const bool held = gate.shouldWait(sched, t, &waitUS, false, true);
        assert(held);
        assert(waitUS > 0 && waitUS <= IwmAwSyncGate::kAwayMaxWaitUS);
        assert(gate.shouldSkipBaForAway(sched, t));
        ++deferredTicks;
    }
    assert(deferredTicks >= 35);
    assert(gate.awayPauses == 1);
    assert(gate.awayDefer == deferredTicks);
    assert(gate.awayForced == 0);
    assert(gate.late == 0);

    // Immediately after returning to ch 149 (+0.5 ms and +10 ms after late margin):
    // send gate opens, while BA skip grace still protects in-flight BAs for 15 ms.
    const uint64_t justBack = awayEnd + 500;
    assert(!gate.shouldWait(sched, justBack, &waitUS, false, true));
    assert(!gate.awayActive);
    assert(gate.shouldSkipBaForAway(sched, justBack));
    assert(gate.shouldSkipBaForAway(sched, gate.lastAwayUS + 10000));

    // After the 15 ms grace expires, BA notifications feed the stepper again.
    const uint64_t settledBack = gate.lastAwayUS + IwmAwSyncGate::kAwayBaGraceUS + 1000;
    assert(!gate.shouldWait(sched, settledBack, &waitUS, false, true));
    assert(!gate.shouldSkipBaForAway(sched, settledBack));
}

void testDoubleForeignChannelExhaustsWithoutSawtooth() {
    using namespace ItlAWDL;
    // Two consecutive ch 6 slots (~135 ms total): cap at 75 ms once and stay
    // open until peer leaves ch 6 (no 50 ms sawtooth re-pause).
    const uint8_t seq[16] = {
        149, 149, 149, 149, 149, 149, 149, 149,
        6, 6,
        149, 149, 149, 149, 149, 149
    };
    const uint64_t t0 = 3000000ULL;
    PeerSchedule sched = makeSchedule(seq, t0);
    IwmAwSyncGate gate{};
    uint64_t waitUS = 0;

    const uint64_t awayStart = t0 + 8ULL * 65536ULL;
    // First 74 ms held continuously (75 ms ceiling).
    for (uint64_t dt = 0; dt < IwmAwSyncGate::kAwayMaxWaitUS; dt += 2000)
        assert(gate.shouldWait(sched, awayStart + dt, &waitUS, false, true));
    assert(gate.awayPauses == 1);
    assert(gate.awayForced == 0);

    // At 75 ms: trips once and stays open for the entire remainder of slot 9!
    assert(!gate.shouldWait(sched, awayStart + IwmAwSyncGate::kAwayMaxWaitUS, &waitUS, false, true));
    assert(gate.awayForced == 1);
    assert(!gate.awayActive && gate.awayExhausted);

    for (uint64_t dt = IwmAwSyncGate::kAwayMaxWaitUS + 2000; dt < 130000; dt += 2000) {
        assert(!gate.shouldWait(sched, awayStart + dt, &waitUS, false, true));
        assert(gate.shouldSkipBaForAway(sched, awayStart + dt));
    }
    // No sawtooth: still only 1 pause!
    assert(gate.awayPauses == 1 && gate.awayForced == 1);

    // Once peer returns on slot 10, awayExhausted clears cleanly.
    const uint64_t slot10Mid = t0 + 10ULL * 65536ULL + 20000ULL;
    assert(!gate.shouldWait(sched, slot10Mid, &waitUS, false, true));
    assert(!gate.awayExhausted && !gate.awayActive);
}

void testRxAndNonBulkNeverPauseAndBulkDetector() {
    using namespace ItlAWDL;
    const uint8_t seq[16] = {
        149, 149, 149, 149, 149, 149, 149, 149,
        6,
        149, 149, 149, 149, 149, 149, 149
    };
    const uint64_t t0 = 4000000ULL;
    PeerSchedule sched = makeSchedule(seq, t0);
    IwmAwSyncGate gate{};
    uint64_t waitUS = 0;

    // During RX (QUIC ACKs) or idle/setup (allowAwayPause=false), explicit ch 6
    // NEVER blocks TX.
    const uint64_t slot8Mid = t0 + 8ULL * 65536ULL + 20000ULL;
    assert(!gate.shouldWait(sched, slot8Mid, &waitUS, false, false));
    assert(!gate.shouldWait(sched, slot8Mid, &waitUS, true, false));
    assert(gate.awayPauses == 0 && gate.awayDefer == 0);

    // PeerBulkState integration: stays inactive during low-rate traffic, activates
    // on sustained >=1000 fps bulk TX, and clears after two quiet checks.
    assert(!gate.noteBulkTx(1000000ULL, 0));
    assert(!gate.noteBulkTx(1250000ULL, 50));    // 200 fps -> inactive
    assert(gate.noteBulkTx(1500000ULL, 400));    // 1400 fps -> active
    assert(gate.bulk.active && gate.bulk.changes == 1);
    assert(gate.noteBulkTx(1750000ULL, 410));    // 1st quiet check (40 fps) -> stays active
    assert(!gate.noteBulkTx(2000000ULL, 420));   // 2nd quiet check -> inactive
    assert(!gate.bulk.active && gate.bulk.changes == 2);
}

static_assert(ItlAWDL::IwmAwSyncGate::kAwWindowUS == 4000, "kAwWindowUS must be 4000");
static_assert(ItlAWDL::IwmAwSyncGate::kDozeMaxWaitUS == 18000, "kDozeMaxWaitUS must be 18000");
static_assert(ItlAWDL::IwmAwSyncGate::kForeignDrainEarlyUS == 10000, "kForeignDrainEarlyUS must be 10000");

void testDoze18msCapAnd4msWindow() {
    using namespace ItlAWDL;
    const uint8_t seq[16] = {
        149, 149, 149, 149, 149, 149, 149, 149,
        6,
        149, 149, 149, 149, 149, 149, 149
    };
    const uint64_t t0 = 5000000ULL;
    PeerSchedule sched = makeSchedule(seq, t0);
    IwmAwSyncGate gate{};
    uint64_t waitUS = 0;

    // Inside the 4 ms awake window -> send immediately.
    assert(!gate.shouldWait(sched, t0 + 3999, &waitUS, true, false));
    assert(gate.late == 0 && gate.defer == 0);

    // Dozing 5 ms into AW 0 (11.384 ms left <= 18 ms cap) -> deferred instead of late.
    assert(gate.shouldWait(sched, t0 + 5000, &waitUS, true, false));
    assert(waitUS == 11384 && gate.defer == 1 && gate.late == 0 && gate.awayDefer == 0);

    // Dozing 10 ms into AW 0 (6.384 ms left <= 18 ms cap) -> deferred.
    assert(gate.shouldWait(sched, t0 + 10000, &waitUS, true, false));
    assert(waitUS == 6384 && gate.defer == 2 && gate.awayDefer == 0);
}

void testForeignDrainAndSetupAwayPause() {
    using namespace ItlAWDL;
    const uint8_t seq[16] = {
        149, 0, 0, 149, 149, 149, 149, 149,
        6,
        0, 149, 149, 149, 149, 149, 149
    };
    const uint64_t t0 = 6000000ULL;
    PeerSchedule sched = makeSchedule(seq, t0);
    IwmAwSyncGate gate{};
    uint64_t waitUS = 0;

    const uint64_t slot8Start = t0 + 8ULL * 65536ULL;
    // Before 10 ms drain window -> neither drain nor away.
    assert(!gate.inForeignDrain(sched, slot8Start - 10001));
    assert(!gate.inForeignAway(sched, slot8Start - 10001));

    // Inside 5..10 ms before ch 6 -> inForeignDrain() true, inForeignAway() still false.
    assert(gate.inForeignDrain(sched, slot8Start - 10000));
    assert(!gate.inForeignAway(sched, slot8Start - 10000));
    assert(gate.inForeignDrain(sched, slot8Start - 7000));
    assert(!gate.inForeignAway(sched, slot8Start - 7000));

    // Inside 5 ms before ch 6 -> both true.
    assert(gate.inForeignDrain(sched, slot8Start - 5000));
    assert(gate.inForeignAway(sched, slot8Start - 5000));

    // Flexible 0-slots never trigger drain or setup away pause.
    const uint64_t slot1Mid = t0 + 1ULL * 65536ULL + 2000;
    assert(!gate.inForeignDrain(sched, slot1Mid));
    assert(!gate.shouldWait(sched, slot1Mid, &waitUS, false, true));
    assert(gate.awayPauses == 0);

    // Non-bulk setup passing allowAwayPause=true pauses on ch 6 within kAwayMaxWaitUS.
    assert(gate.shouldWait(sched, slot8Start + 10000, &waitUS, true, true));
    assert(waitUS > 0 && waitUS <= IwmAwSyncGate::kAwayMaxWaitUS);
    assert(gate.awayPauses == 1);
}

void testNonSocialChannelExtendedAwayCeiling() {
    using namespace ItlAWDL;
    // Shared-PHY fallback on ch 48: iPhone 17 Data + Infra Idle spends 6 slots
    // (393 ms) on ch 149, then returns to ch 48 at slots 6-7 and 14-15.
    const uint8_t seq[16] = {
        149, 149, 149, 149, 149, 149, 48, 48,
        6, 149, 149, 149, 149, 149, 48, 48
    };
    const uint64_t t0 = 7000000ULL;
    PeerSchedule sched = makeSchedule(seq, t0, 48);
    assert(sched.presentEntries() == 4);
    IwmAwSyncGate gate{};
    uint64_t waitUS = 0;

    // Cross the entire 6-slot ch 149 run (393.2 ms + 1 ms resume margin) using
    // kMultiSlotAwayMaxWaitUS (450 ms) without forcing premature release.
    const uint64_t runEnd = t0 + 6ULL * 65536ULL + kPeerResumeLateUS;
    for (uint64_t t = t0 + 1000; t < runEnd; t += 4000) {
        assert(gate.shouldWait(sched, t, &waitUS, false, true,
                               IwmAwSyncGate::kMultiSlotAwayMaxWaitUS));
        assert(waitUS > 0 && waitUS <= IwmAwSyncGate::kMultiSlotAwayMaxWaitUS);
    }
    assert(gate.awayPauses == 1 && gate.awayForced == 0);

    // Opens immediately once slot 6 (ch 48) begins after the resume margin.
    assert(!gate.shouldWait(sched, runEnd + 500, &waitUS, false, true,
                            IwmAwSyncGate::kMultiSlotAwayMaxWaitUS));
    assert(!gate.awayActive && !gate.awayExhausted);
}

} // namespace

int main() {
    testFlexibleZeroSlotsNeverPause();
    testDataInfraIdleCrossesChannel6Cleanly();
    testDoubleForeignChannelExhaustsWithoutSawtooth();
    testRxAndNonBulkNeverPauseAndBulkDetector();
    testDoze18msCapAnd4msWindow();
    testForeignDrainAndSetupAwayPause();
    testNonSocialChannelExtendedAwayCeiling();
    std::puts("awdl_iwm_sync_gate: passed");
    return 0;
}
