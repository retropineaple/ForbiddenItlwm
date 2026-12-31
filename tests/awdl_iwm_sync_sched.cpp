#include <AWDLIwmSyncSched.hpp>
#include <cassert>
#include <cstdio>

namespace {

void testActiveMasterThreeSuperframes() {
    using namespace ItlAWDL;
    static_assert(IwmSyncScheduler::kActiveSlotMask == 0x5655u, "active mask mismatch");

    IwmSyncScheduler sched;
    sched.reset();
    const Clock clock = ownClock();

    const uint64_t sfUS = 16ULL * IwmSyncScheduler::kEawUS;
    const uint64_t baseUS = sfUS; // non-zero uptime at Slot 0 boundary (lastSyncUS == 0 is sentinel)
    uint16_t slotMaskSeen[3] = {};
    uint32_t slotCount[3] = {};
    uint32_t lastEaw = 0;
    bool haveLastEaw = false;

    for (uint64_t off = 0; off < 3ULL * sfUS; off += 2000ULL) {
        const uint64_t t = baseUS + off;
        const IwmSyncDecision d = sched.decide(t, true, false, clock, true, true);
        if (d.reason == IwmSyncReason::None)
            continue;

        assert(d.reason == IwmSyncReason::AwSlot);
        assert(!d.isUmi);

        uint32_t eaw = 0;
        uint8_t slot = 0;
        uint64_t intoEaw = 0;
        assert(IwmSyncScheduler::clockEawAt(clock, t, &eaw, &slot, &intoEaw));
        assert(d.slot == slot);
        if (slot == 9)
            assert(intoEaw >= IwmSyncScheduler::kSlot9GuardUS && intoEaw <= IwmSyncScheduler::kSlot9GuardUS + 2000ULL);
        else
            assert(intoEaw <= 2000ULL);
        assert(!haveLastEaw || eaw != lastEaw);
        assert((IwmSyncScheduler::kActiveSlotMask & (1u << slot)) != 0);

        const unsigned sf = static_cast<unsigned>(off / sfUS);
        assert(sf < 3);
        slotMaskSeen[sf] |= static_cast<uint16_t>(1u << slot);
        ++slotCount[sf];
        lastEaw = eaw;
        haveLastEaw = true;

        sched.noteSent(t, d, clock, true);
    }

    for (int sf = 0; sf < 3; ++sf) {
        assert(slotMaskSeen[sf] == IwmSyncScheduler::kActiveSlotMask);
        assert(slotCount[sf] == 8);
        assert((slotMaskSeen[sf] & (1u << 0)) != 0);
        assert((slotMaskSeen[sf] & (1u << 8)) == 0);
        assert((slotMaskSeen[sf] & (1u << 9)) != 0);
    }
}

void testUmiPriorityAndNonSuppression() {
    using namespace ItlAWDL;
    IwmSyncScheduler sched;
    sched.reset();
    const Clock clock = ownClock();

    // Send Slot 6 AW0 sync first (Slot 8 is skipped in active mode).
    const uint64_t slot6Start = 6ULL * IwmSyncScheduler::kEawUS;
    IwmSyncDecision d = sched.decide(slot6Start, true, false, clock, true, true);
    assert(d.reason == IwmSyncReason::AwSlot && d.slot == 6 && !d.isUmi);
    sched.noteSent(slot6Start, d, clock, true);

    // Slot 8 AW0 is skipped during active data mode.
    const uint64_t slot8Start = 8ULL * IwmSyncScheduler::kEawUS;
    d = sched.decide(slot8Start, true, false, clock, true, true);
    assert(d.reason == IwmSyncReason::None);

    // UMI arrives 10 ms before Slot 9 AW0 (and >= kMinGapUS after Slot 6): fires immediately.
    const uint64_t slot9Start = 9ULL * IwmSyncScheduler::kEawUS;
    const uint64_t umiTime = slot9Start - 10000ULL;
    assert(umiTime - slot6Start >= IwmSyncScheduler::kMinGapUS);
    d = sched.decide(umiTime, true, true, clock, true, true);
    assert(d.reason == IwmSyncReason::Umi && d.isUmi && d.slot == 8);
    sched.noteSent(umiTime, d, clock, true);

    // Slot 9 skips the 4 ms RF switch guard window, then STILL fires.
    d = sched.decide(slot9Start, true, false, clock, true, true);
    assert(d.reason == IwmSyncReason::None);
    d = sched.decide(slot9Start + IwmSyncScheduler::kSlot9GuardUS - 1ULL, true, false, clock, true, true);
    assert(d.reason == IwmSyncReason::None);
    const uint64_t slot9Ready = slot9Start + IwmSyncScheduler::kSlot9GuardUS;
    d = sched.decide(slot9Ready, true, false, clock, true, true);
    assert(d.reason == IwmSyncReason::AwSlot && !d.isUmi && d.slot == 9);
    sched.noteSent(slot9Ready, d, clock, true);

    // If a UMI fires inside Slot 9 AW0 BEFORE the scheduled broadcast, Slot 9 AW0
    // broadcast still fires once kMinGapUS has elapsed within the AW0 window.
    sched.reset();
    d = sched.decide(slot9Start, true, true, clock, true, true);
    assert(d.reason == IwmSyncReason::Umi && d.isUmi && d.slot == 9);
    sched.noteSent(slot9Start, d, clock, true);

    d = sched.decide(slot9Start + IwmSyncScheduler::kMinGapUS - 1ULL, true, false, clock, true, true);
    assert(d.reason == IwmSyncReason::None);

    d = sched.decide(slot9Start + IwmSyncScheduler::kMinGapUS, true, false, clock, true, true);
    assert(d.reason == IwmSyncReason::AwSlot && !d.isUmi && d.slot == 9);
    sched.noteSent(slot9Start + IwmSyncScheduler::kMinGapUS, d, clock, true);

    // Duplicate in same EAW after AwSlot must not fire.
    d = sched.decide(slot9Start + IwmSyncScheduler::kMinGapUS + 2000ULL, true, false, clock, true, true);
    assert(d.reason == IwmSyncReason::None);
}

void testExternalMasterOffsetClock() {
    using namespace ItlAWDL;
    IwmSyncScheduler sched;
    sched.reset();
    // anchorEaw = 42 ends at 1234567 -> EAW 43 (slot 11) starts at 1234567.
    const Clock extClock{1234567ULL, 42U, 65536ULL};

    const uint64_t nextSlot0Start = clockEawStart(extClock, 48U); // 48 & 15 == 0
    const uint64_t nextSlot9Start = clockEawStart(extClock, 57U); // 57 & 15 == 9

    // Verify slot 0 fires at external master's slot 0 start, not epoch 0 multiple.
    uint32_t eaw = 0;
    uint8_t slot = 0;
    uint64_t into = 0;
    assert(IwmSyncScheduler::clockEawAt(extClock, nextSlot0Start, &eaw, &slot, &into));
    assert(eaw == 48U && slot == 0 && into == 0);
    IwmSyncDecision d = sched.decide(nextSlot0Start, true, false, extClock, true, false);
    assert(d.reason == IwmSyncReason::AwSlot && d.slot == 0);
    sched.noteSent(nextSlot0Start, d, extClock, true);

    // Verify epoch-aligned time (not aligned to extClock) does not falsely look like AW0.
    const uint64_t unalignedSlot0 = nextSlot0Start + 30000ULL;
    assert(IwmSyncScheduler::clockEawAt(extClock, unalignedSlot0, &eaw, &slot, &into));
    assert(into == 30000ULL && into >= IwmSyncScheduler::kAwStartWindowUS);
    d = sched.decide(unalignedSlot0, true, false, extClock, true, false);
    assert(d.reason == IwmSyncReason::None);

    // Verify external master's slot 9 skips the 4 ms guard window, then fires cleanly.
    d = sched.decide(nextSlot9Start, true, false, extClock, true, false);
    assert(d.reason == IwmSyncReason::None);
    const uint64_t nextSlot9Ready = nextSlot9Start + IwmSyncScheduler::kSlot9GuardUS;
    d = sched.decide(nextSlot9Ready, true, false, extClock, true, false);
    assert(d.reason == IwmSyncReason::AwSlot && d.slot == 9);
    sched.noteSent(nextSlot9Ready, d, extClock, true);
}

void testIdleMasterVsFollower() {
    using namespace ItlAWDL;
    const Clock clock = ownClock();

    const uint64_t sfUS = 16ULL * IwmSyncScheduler::kEawUS;

    // Idle Master: fires at AW0 AND sends 45 ms discovery fallback when overdue.
    IwmSyncScheduler master;
    master.reset();
    IwmSyncDecision d = master.decide(sfUS, false, false, clock, true, true);
    assert(d.reason == IwmSyncReason::AwSlot && d.slot == 0);
    master.noteSent(sfUS, d, clock, true);

    d = master.decide(sfUS + 44999ULL, false, false, clock, true, true);
    assert(d.reason == IwmSyncReason::None);

    d = master.decide(sfUS + 45000ULL, false, false, clock, true, true);
    assert(d.reason == IwmSyncReason::Fallback && !d.isUmi && d.slot == 0);
    master.noteSent(sfUS + 45000ULL, d, clock, true);

    // Next AW0 (slot 1 at sfUS + 65536) is NOT suppressed by the 45 ms fallback!
    d = master.decide(sfUS + 65536ULL, false, false, clock, true, true);
    assert(d.reason == IwmSyncReason::AwSlot && d.slot == 1);
    master.noteSent(sfUS + 65536ULL, d, clock, true);

    // Idle Follower: fires cleanly at every AW0 (~65.5 ms cadence), no 45 ms fallback.
    IwmSyncScheduler follower;
    follower.reset();
    for (uint32_t eaw = 16; eaw < 22; ++eaw) {
        const uint64_t tStart = eaw * IwmSyncScheduler::kEawUS;
        d = follower.decide(tStart, false, false, clock, true, false);
        assert(d.reason == IwmSyncReason::AwSlot && d.slot == (eaw & 15u));
        follower.noteSent(tStart, d, clock, true);

        // At +45 ms follower stays quiet (unlike master).
        d = follower.decide(tStart + 45000ULL, false, false, clock, true, false);
        assert(d.reason == IwmSyncReason::None);
    }

    // Idle Follower overdue recovery if an AW0 window is skipped.
    // Send slot 5 slightly after AW0 start (+1000 us) so we can verify both
    // the quiet zone after slot 6 AW0 closes and the exact overdue boundary.
    IwmSyncScheduler followerOverdue;
    followerOverdue.reset();
    const uint64_t slot5Sent = 21ULL * IwmSyncScheduler::kEawUS + 1000ULL;
    d = followerOverdue.decide(slot5Sent, false, false, clock, true, false);
    assert(d.reason == IwmSyncReason::AwSlot && d.slot == 5);
    followerOverdue.noteSent(slot5Sent, d, clock, true);

    const uint64_t skippedBase = 22ULL * IwmSyncScheduler::kEawUS;
    // Still inside slot 6 AW0: AwSlot is offered (simulate caller skipping it).
    d = followerOverdue.decide(skippedBase + IwmSyncScheduler::kAwStartWindowUS - 1ULL, false, false, clock, true, false);
    assert(d.reason == IwmSyncReason::AwSlot && d.slot == 6);
    // Past slot 6 AW0, before overdue threshold: quiet.
    const uint64_t overdueAt = slot5Sent + IwmSyncScheduler::kClockedFollowerIdleOverdueUS;
    d = followerOverdue.decide(overdueAt - 1ULL, false, false, clock, true, false);
    assert(d.reason == IwmSyncReason::None);
    // At exact overdue threshold: Fallback fires.
    d = followerOverdue.decide(overdueAt, false, false, clock, true, false);
    assert(d.reason == IwmSyncReason::Fallback && !d.isUmi && d.slot == 6);
}

void testUnclockedAndBackwardsTimestamp() {
    using namespace ItlAWDL;
    const Clock badClock{0ULL, 0U, 0ULL};
    const Clock goodClock = ownClock();

    // Unclocked via clockValid=false: 100 ms active, 45 ms idle.
    IwmSyncScheduler s;
    s.reset();
    IwmSyncDecision d = s.decide(10000ULL, true, false, goodClock, false, true);
    assert(d.reason == IwmSyncReason::Fallback && !d.isUmi && d.slot == 0);
    s.noteSent(10000ULL, d, goodClock, false);

    // Backwards timestamp returns None.
    d = s.decide(9999ULL, true, true, goodClock, true, true);
    assert(d.reason == IwmSyncReason::None);

    // Active period: 100 ms.
    d = s.decide(109999ULL, true, false, goodClock, false, true);
    assert(d.reason == IwmSyncReason::None);
    d = s.decide(110000ULL, true, false, goodClock, false, true);
    assert(d.reason == IwmSyncReason::Fallback && d.slot == 0);
    s.noteSent(110000ULL, d, goodClock, false);

    // Idle period with clock.eawUS == 0 (no division by zero): 45 ms.
    d = s.decide(154999ULL, false, false, badClock, true, true);
    assert(d.reason == IwmSyncReason::None);
    d = s.decide(155000ULL, false, false, badClock, true, true);
    assert(d.reason == IwmSyncReason::Fallback && d.slot == 0);
    s.noteSent(155000ULL, d, badClock, true);

    // Null out pointers are safe in clockEawAt helper.
    assert(!IwmSyncScheduler::clockEawAt(badClock, 100ULL, nullptr, nullptr, nullptr));
    assert(IwmSyncScheduler::clockEawAt(goodClock, 100ULL, nullptr, nullptr, nullptr));
}

void testActiveOverdueFallbackWhenAw0Skipped() {
    using namespace ItlAWDL;
    IwmSyncScheduler sched;
    sched.reset();
    const Clock clock = ownClock();

    const uint64_t baseUS = 16ULL * IwmSyncScheduler::kEawUS;

    // Emit slot 6 AW0 (slot 8 is skipped in active mode, next selected slot is 9 at +3 EAWs).
    const uint64_t slot6Start = baseUS + 6ULL * IwmSyncScheduler::kEawUS;
    IwmSyncDecision d = sched.decide(slot6Start, true, false, clock, true, true);
    assert(d.reason == IwmSyncReason::AwSlot && d.slot == 6);
    sched.noteSent(slot6Start, d, clock, true);

    // Simulate full TX ring skipping slot 9 AW0 (caller never calls noteSent).
    // At slot6Start + 3 * kEawUS + kAwStartWindowUS - 1, still inside slot 9 AW0 so AwSlot is offered.
    const uint64_t overdueAt = slot6Start + IwmSyncScheduler::kClockedActiveOverdueUS;
    d = sched.decide(overdueAt - 1ULL, true, false, clock, true, true);
    assert(d.reason == IwmSyncReason::AwSlot && d.slot == 9);

    // At exactly overdueAt (just past slot 9 AW0 window), Fallback fires.
    d = sched.decide(overdueAt, true, false, clock, true, true);
    assert(d.reason == IwmSyncReason::Fallback && !d.isUmi && d.slot == 9);
    sched.noteSent(overdueAt, d, clock, true);

    // Fallback does NOT suppress the next selected slot (slot 10).
    const uint64_t slot10Start = baseUS + 10ULL * IwmSyncScheduler::kEawUS;
    d = sched.decide(slot10Start, true, false, clock, true, true);
    assert(d.reason == IwmSyncReason::AwSlot && d.slot == 10);
}

void testPeerPresentSlotMaskOverrideOnNonSocialChannel() {
    using namespace ItlAWDL;
    const uint8_t seq[16] = {
        149, 149, 149, 149, 149, 149, 48, 48,
        6, 149, 149, 149, 149, 149, 48, 48
    };
    const uint16_t mask = IwmSyncScheduler::buildPresentSlotMask(seq, 48, 0);
    assert(mask == ((1u << 6) | (1u << 7) | (1u << 14) | (1u << 15)));

    // Idle sequence with zero ch 48 entries returns 0 so caller falls back to default.
    const uint8_t idleSeq[16] = {
        149, 149, 149, 0, 0, 0, 0, 0,
        6, 149, 149, 0, 0, 0, 0, 0
    };
    assert(IwmSyncScheduler::buildPresentSlotMask(idleSeq, 48, 0) == 0);

    // With override active, AwSlot fires only on slots 6, 7, 14, 15 (not slot 0).
    IwmSyncScheduler sched;
    sched.reset();
    const Clock clock = ownClock();
    const uint64_t baseUS = 16ULL * IwmSyncScheduler::kEawUS;
    // Prime lastSyncUS right before slot 0 so overdue fallback doesn't fire at slot 0.
    IwmSyncDecision prime{IwmSyncReason::Fallback, false, 15};
    sched.noteSent(baseUS - 10000ULL, prime, clock, true);

    IwmSyncDecision d = sched.decide(baseUS, true, false, clock, true, false, mask);
    assert(d.reason == IwmSyncReason::None);

    const uint64_t slot6 = baseUS + 6ULL * IwmSyncScheduler::kEawUS;
    d = sched.decide(slot6, true, false, clock, true, false, mask);
    assert(d.reason == IwmSyncReason::AwSlot && d.slot == 6);
    sched.noteSent(slot6, d, clock, true);

    const uint64_t slot7 = baseUS + 7ULL * IwmSyncScheduler::kEawUS;
    d = sched.decide(slot7, true, false, clock, true, false, mask);
    assert(d.reason == IwmSyncReason::AwSlot && d.slot == 7);
    sched.noteSent(slot7, d, clock, true);
}

} // namespace

int main() {
    testActiveMasterThreeSuperframes();
    testUmiPriorityAndNonSuppression();
    testExternalMasterOffsetClock();
    testIdleMasterVsFollower();
    testUnclockedAndBackwardsTimestamp();
    testActiveOverdueFallbackWhenAw0Skipped();
    testPeerPresentSlotMaskOverrideOnNonSocialChannel();
    std::puts("awdl_iwm_sync_sched: passed");
    return 0;
}
