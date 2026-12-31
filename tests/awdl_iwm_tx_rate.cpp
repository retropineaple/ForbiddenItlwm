#include <AWDLIwmTxRate.hpp>
#include <cassert>
#include <cstdio>
#include <cstring>

namespace {

uint8_t rateAnt(uint32_t rnf) {
    return static_cast<uint8_t>((rnf >> ItlAWDL::kIwmRateMcsAntPos) & 3U);
}

void testLqTables() {
    using namespace ItlAWDL;

    // Step 0 default: VHT80 2SS MCS9,8,7 SGI LDPC (2 retries each, mirroring rs.cpp),
    // followed by 1SS fallback alternating A<->B.
    const auto s0 = buildAwdlLqTable(true, true, 0x3, false, 0);
    assert(s0.rates[0] == 0x0c00f019U);
    assert(s0.rates[1] == 0x0c00f019U);
    assert(s0.rates[2] == 0x0c00f018U);
    assert(s0.rates[3] == 0x0c00f018U);
    assert(s0.rates[4] == 0x0c00f017U);
    assert(s0.rates[5] == 0x0c00f017U);
    assert(s0.mimoDelim == 6);
    assert(!s0.allowStbc1ss);
    assert(s0.primaryAnt == 1);
    assert((s0.rates[6] & kIwmRateMcsLdpcMsk) != 0);
    assert((s0.rates[6] & kIwmRateMcsVhtMsk) != 0);
    assert(rateAnt(s0.rates[6]) == 1);
    assert(rateAnt(s0.rates[7]) == 2);

    // Step 0 with preferBcc (-itlv80bcc): 0x0400f019 (BCC).
    const auto s0Bcc = buildAwdlLqTable(true, true, 0x3, true, 0);
    assert(s0Bcc.rates[0] == 0x0400f019U);
    assert((s0Bcc.rates[0] & kIwmRateMcsLdpcMsk) == 0);

    // Step 1: VHT80 2SS MCS7,6,5 SGI LDPC (2 retries each, 650 Mbps golden 2SS step).
    const auto s1 = buildAwdlLqTable(true, true, 0x3, false, 1);
    assert((s1.rates[0] & kIwmRateMcsVhtMsk) != 0);
    assert((s1.rates[0] & kIwmRateMcsLdpcMsk) != 0);
    assert((s1.rates[0] & kIwmRateMcsSgiMsk) != 0);
    assert((s1.rates[0] & 0x1fU) == 0x17U); // NSS2 MCS7
    assert(s1.rates[1] == s1.rates[0]);
    assert((s1.rates[2] & 0x1fU) == 0x16U); // NSS2 MCS6
    assert((s1.rates[4] & 0x1fU) == 0x15U); // NSS2 MCS5
    assert(s1.mimoDelim == 6);
    assert(!s1.allowStbc1ss);

    // Step 2: VHT80 2SS MCS6,5,4 LGI LDPC (2 retries each, no SGI bit).
    const auto s2 = buildAwdlLqTable(true, true, 0x3, false, 2);
    assert((s2.rates[0] & kIwmRateMcsVhtMsk) != 0);
    assert((s2.rates[0] & kIwmRateMcsLdpcMsk) != 0);
    assert((s2.rates[0] & kIwmRateMcsSgiMsk) == 0);
    assert((s2.rates[0] & 0x1fU) == 0x16U); // NSS2 MCS6
    assert(s2.rates[1] == s2.rates[0]);
    assert(s2.mimoDelim == 6);
    assert(!s2.allowStbc1ss);

    // Step 3: VHT80 1SS MCS9 SGI LDPC + STBC (A<->B alternation).
    const auto s3 = buildAwdlLqTable(true, true, 0x3, false, 3, true);
    assert(s3.mimoDelim == 0);
    assert(s3.allowStbc1ss);
    assert(s3.primaryAnt == 1);
    assert((s3.rates[0] & kIwmRateMcsVhtMsk) != 0);
    assert((s3.rates[0] & kIwmRateMcsLdpcMsk) != 0);
    assert((s3.rates[0] & kIwmRateMcsSgiMsk) != 0);
    assert((s3.rates[0] & 0x3fU) == 0x09U); // 1SS MCS9
    assert(rateAnt(s3.rates[0]) == 1);
    assert(rateAnt(s3.rates[1]) == 2);
    assert(rateAnt(s3.rates[2]) == 1);

    // Step 3 with stbcAllowed=false (-itlawdlnostbc).
    const auto s3NoStbc = buildAwdlLqTable(true, true, 0x3, false, 3, false);
    assert(!s3NoStbc.allowStbc1ss);
    assert(s3NoStbc.primaryAnt == 1);

    // Step 4: VHT80 1SS MCS8 SGI LDPC + STBC (A<->B toggle).
    const auto s4 = buildAwdlLqTable(true, true, 0x3, false, 4, true);
    assert(s4.mimoDelim == 0);
    assert(s4.allowStbc1ss);
    assert(s4.primaryAnt == 1);
    assert((s4.rates[0] & 0x3fU) == 0x08U);
    assert(rateAnt(s4.rates[0]) == 1);
    assert(rateAnt(s4.rates[1]) == 2);

    // Step 5: VHT80 1SS MCS8 SGI LDPC, ANT_B primary, B<->A toggle, no STBC.
    const auto s5 = buildAwdlLqTable(true, true, 0x3, false, 5, true);
    assert(s5.primaryAnt == 2);
    assert(!s5.allowStbc1ss);
    assert((s5.rates[0] & 0x3fU) == 0x08U);
    assert(rateAnt(s5.rates[0]) == 2);
    assert(rateAnt(s5.rates[1]) == 1);

    // Step 6: VHT80 1SS MCS7 SGI LDPC + STBC.
    const auto s6 = buildAwdlLqTable(true, true, 0x3, false, 6, true);
    assert(s6.allowStbc1ss);
    assert(s6.primaryAnt == 1);
    assert((s6.rates[0] & 0x3fU) == 0x07U);
    assert(rateAnt(s6.rates[0]) == 1);

    // Step 7: VHT80 1SS MCS6 LGI LDPC fallback.
    const auto s7 = buildAwdlLqTable(true, true, 0x3, false, 7, true);
    assert(!s7.allowStbc1ss);
    assert((s7.rates[0] & kIwmRateMcsSgiMsk) == 0);
    assert((s7.rates[0] & 0x3fU) == 0x06U);

    // Non-VHT 2SS step 1 falls back to 1SS HT20 with A<->B alternation.
    const auto ht1ss = buildAwdlLqTable(false, true, 0x3, false, 1);
    assert(ht1ss.mimoDelim == 0);
    assert((ht1ss.rates[0] & kIwmRateMcsHtMsk) != 0);
    assert((ht1ss.rates[0] & 0xffU) == 7U);
    assert(rateAnt(ht1ss.rates[0]) == 1);
    assert(rateAnt(ht1ss.rates[1]) == 2);
}

void testSanitizers() {
    using namespace ItlAWDL;
    assert(sanitizeMpduDensityUS(0) == 0);
    assert(sanitizeMpduDensityUS(2) == 2);
    assert(sanitizeMpduDensityUS(4) == 4);
    assert(sanitizeMpduDensityUS(8) == 8);
    assert(sanitizeMpduDensityUS(16) == 16);
    assert(sanitizeMpduDensityUS(3) == 4);
    assert(sanitizeMpduDensityUS(-1) == 4);
    assert(iwmMpduDensityFlag(0) == 0);
    assert(iwmMpduDensityFlag(4) == kIwmStaFlgAggMpduDens4Us);
    assert(iwmMpduDensityFlag(8) == kIwmStaFlgAggMpduDens8Us);

    assert(sanitizeAggFrameLimit(0) == kIwmDefaultAggFrameLimit);
    assert(sanitizeAggFrameLimit(1) == kIwmDefaultAggFrameLimit);
    assert(sanitizeAggFrameLimit(16) == 16);
    assert(sanitizeAggFrameLimit(32) == 32);
    assert(sanitizeAggFrameLimit(63) == 63);
    assert(sanitizeAggFrameLimit(64) == kIwmDefaultAggFrameLimit);
}

// Feed one full evaluation window (respecting any post-switch settle skip)
// with batches of `txed` frames and `acked` ACKs, returning the final noteBa() result.
bool feedWindow(ItlAWDL::TxBaRateStepper &s, uint8_t txed, uint8_t acked) {
    while (s.settleSkipBatches > 0)
        assert(!s.noteBa(txed, acked));
    const unsigned batches = (ItlAWDL::TxBaRateStepper::kMinTxed + txed - 1U) / txed;
    const unsigned count = batches > ItlAWDL::TxBaRateStepper::kMinBatches
        ? batches : ItlAWDL::TxBaRateStepper::kMinBatches;
    bool changed = false;
    for (unsigned i = 0; i < count; ++i)
        changed = s.noteBa(txed, acked);
    return changed;
}

void testStepperHealthyStaysOnStep0() {
    ItlAWDL::TxBaRateStepper s;
    s.reset();
    for (int w = 0; w < 3; ++w)
        assert(!feedWindow(s, 32, 30)); // 93% ACK >= 85%
    assert(s.currentStep == 0);
    assert(s.stepChanges == 0);
    assert(s.stepAccepted);
    assert(s.stepAckPct[0] == 93);

    // Mild RF dip to 75% stays on accepted Step 0 (hysteresis >= 65%).
    assert(!feedWindow(s, 32, 24)); // 75%
    assert(s.currentStep == 0);
    assert(s.stepChanges == 0);
}

void testStepperSkipsTinyAckBatches() {
    ItlAWDL::TxBaRateStepper s;
    s.reset();
    // Receive-direction QUIC ACKs (txed 1..3) must never advance or pollute windows.
    for (int i = 0; i < 200; ++i) {
        assert(!s.noteBa(1, 0));
        assert(!s.noteBa(2, 0));
        assert(!s.noteBa(3, 1));
    }
    assert(s.currentStep == 0);
    assert(s.winBatches == 0 && s.winTxed == 0);
    assert(!s.hasMeasured());
}

void testStepperLocksOnClean1ssStepAndSkipsStaleInFlightBatches() {
    ItlAWDL::TxBaRateStepper s;
    s.reset();
    // Step 0 (2SS MCS9) gets 12% ACK -> advances to step 1 and arms settleSkipBatches.
    assert(feedWindow(s, 32, 4));
    assert(s.currentStep == 1);
    assert(s.stepAckPct[0] == 12);
    assert(s.settleSkipBatches == ItlAWDL::TxBaRateStepper::kStepSettleSkipBatches);

    // Two residual 0% in-flight batches from the old LQ table must be ignored
    // without polluting Step 1's winBatches/winTxed.
    assert(!s.noteBa(32, 0));
    assert(!s.noteBa(32, 0));
    assert(s.settleSkipBatches == 0 && s.winBatches == 0 && s.winTxed == 0);

    // Step 1 (2SS MCS7) gets 18% ACK -> advances to step 2.
    assert(feedWindow(s, 32, 6));
    assert(s.currentStep == 2);

    // Step 2 (2SS MCS6 LGI) gets 62% ACK (< 85% lock) -> keeps probing step 3!
    assert(feedWindow(s, 32, 20));
    assert(s.currentStep == 3);

    // Step 3 (1SS MCS9+STBC) gets 93% ACK (>= 85%) -> locks immediately!
    assert(!feedWindow(s, 32, 30));
    assert(!feedWindow(s, 32, 30));
    assert(s.currentStep == 3);
    assert(s.bestStep == 3);
    assert(s.stepAccepted);
    assert(s.stepChanges == 3);

    char buf[128] = {};
    s.formatStats(buf, sizeof(buf));
    assert(std::strcmp(buf, "step=3 best=3(93%) settled=0 [12,18,62,93,-,-,-,-]") == 0);
}

void testStepperPenalizesDegraded2ssVsClean1ss() {
    using ItlAWDL::TxBaRateStepper;
    static_assert(TxBaRateStepper::kMinBatches == 32, "expected kMinBatches == 32");
    static_assert(TxBaRateStepper::kMinTxed == 768, "expected kMinTxed == 768");
    static_assert(TxBaRateStepper::kStepSettleSkipBatches == 2, "expected kStepSettleSkipBatches == 2");

    // With the gentle linear 65..80% weight (75..100%), 2SS Step 2 (526 @ 69%)
    // beats slower 1SS Step 6 (325 @ 75%) and Step 7 (263 @ 79% / 80%).
    assert(TxBaRateStepper::effectiveScore(2, 69, true) >
           TxBaRateStepper::effectiveScore(6, 75, true));
    assert(TxBaRateStepper::effectiveScore(2, 69, true) >
           TxBaRateStepper::effectiveScore(7, 79, true));
    assert(TxBaRateStepper::effectiveScore(2, 69, true) >
           TxBaRateStepper::effectiveScore(7, 80, true));
    // Clean 1SS Step 3 (433 @ 80%) still beats borderline 2SS Step 2 (526 @ 65% / 69%),
    // and Step 3 (433 @ 85%) still beats borderline Step 1 (650 @ 65%).
    assert(TxBaRateStepper::effectiveScore(3, 80, true) >
           TxBaRateStepper::effectiveScore(2, 65, true));
    assert(TxBaRateStepper::effectiveScore(3, 80, true) >
           TxBaRateStepper::effectiveScore(2, 69, true));
    assert(TxBaRateStepper::effectiveScore(3, 85, true) >
           TxBaRateStepper::effectiveScore(1, 65, true));
    // Clean 2SS Step 0 (867 @ 78%) still dominates everything.
    assert(TxBaRateStepper::effectiveScore(0, 78, true) >
           TxBaRateStepper::effectiveScore(3, 95, true));
    // Below 65% ACK, higher ACK% strictly beats inflated nominal 2SS PHY.
    assert(TxBaRateStepper::effectiveScore(7, 53, true) >
           TxBaRateStepper::effectiveScore(1, 50, true));
    assert(TxBaRateStepper::effectiveScore(6, 64, true) >
           TxBaRateStepper::effectiveScore(0, 55, true));
    // Usable (>=65%) always beats degraded (<65%).
    assert(TxBaRateStepper::effectiveScore(7, 65, true) >
           TxBaRateStepper::effectiveScore(0, 64, true));
}

void testStepperAllSub65PicksHighestAckAndCapsReprobes() {
    ItlAWDL::TxBaRateStepper s;
    s.reset();
    // Reproduce real sub-65% trace [39,50,46,32,40,50,44,53] -> must pick Step 7 (56%),
    // NOT Step 1 (50% 2SS).
    const uint8_t acks[8] = {12, 16, 14, 10, 12, 16, 14, 18}; // /32 = 37,50,43,31,37,50,43,56%
    for (int step = 0; step < 8; ++step) {
        const bool changed = feedWindow(s, 32, acks[step]);
        assert(step < 7 ? changed : !changed);
    }
    assert(s.settled);
    assert(s.currentStep == 7 && s.bestStep == 7);

    // Degrade Step 7 twice -> allows exactly 1 bounded re-probe.
    assert(!feedWindow(s, 32, 14)); // 43% (1st bad window)
    assert(feedWindow(s, 32, 14));  // 43% (2nd bad window -> wraps to Step 0)
    assert(!s.settled && s.currentStep == 0 && s.reprobes == 1);

    // Re-probe finishes with Step 6 winning at 62% (20/32).
    const uint8_t reprobeAcks[8] = {10, 12, 14, 16, 16, 18, 20, 16};
    for (int step = 0; step < 8; ++step)
        assert(feedWindow(s, 32, reprobeAcks[step]));
    assert(s.settled && s.currentStep == 6 && s.reprobes == 1);

    // Even after holdoff + bad windows, reprobes stays capped at 1 (no LQ churn).
    for (int w = 0; w < 12; ++w)
        assert(!feedWindow(s, 32, 14));
    assert(s.settled && s.currentStep == 6 && s.reprobes == 1);
}

void testStepperGoodputSettleAndDegrade() {
    ItlAWDL::TxBaRateStepper s;
    s.reset();
    // No step reaches >=85%, so all 8 steps are probed and highest effective goodput wins.
    // With the gentle linear 65..80% weight, Step 1 (650 @ 68%) beats Step 5 (390 @ 81%).
    const uint8_t acks[8] = {4, 22, 18, 20, 20, 26, 24, 26}; // out of 32: 12,68,56,62,62,81,75,81%
    for (int step = 0; step < 8; ++step) {
        assert(s.currentStep == step);
        assert(feedWindow(s, 32, acks[step]));
    }
    assert(s.settled);
    assert(s.currentStep == 1);
    assert(s.bestStep == 1);
    assert(s.bestAckPct == 68);

    // One dip below 60% does NOT flip immediately (2-window hysteresis).
    assert(!feedWindow(s, 32, 8)); // 25%
    assert(s.currentStep == 1 && s.settled && s.settledBadWindows == 1);

    // Recovery back >= 60% resets bad window streak.
    assert(!feedWindow(s, 32, 24)); // 75%
    assert(s.currentStep == 1 && s.settled && s.settledBadWindows == 0);

    // If a settled 1SS step (step 5) later degrades twice below 60% with no other
    // clean step >= 75%, re-probe wraps back to startStep (step 0) so 2SS is re-evaluated.
    ItlAWDL::TxBaRateStepper s2;
    s2.reset();
    const uint8_t lowAll[8] = {16, 18, 18, 18, 18, 22, 18, 16}; // step 5 wins at 68% (<75%)
    for (int step = 0; step < 8; ++step)
        assert(feedWindow(s2, 32, lowAll[step]));
    assert(s2.settled && s2.currentStep == 5);
    assert(!feedWindow(s2, 32, 14)); // 43% (1st bad)
    assert(feedWindow(s2, 32, 14));  // 43% (2nd bad -> wraps to step 0)
    assert(!s2.settled && s2.currentStep == 0 && s2.reprobes == 1);
}

void testStepperSettledRecoveryAndReprobe() {
    ItlAWDL::TxBaRateStepper s;
    s.reset();
    // Simulate an initial probe polluted by an Away window: Step 1 wins at 68%,
    // steps 2..7 are all dragged down to 50-56% -> settles on Step 1.
    const uint8_t polluted[8] = {10, 22, 16, 18, 16, 18, 18, 16}; // 31,68,50,56,50,56,56,50%
    for (int step = 0; step < 8; ++step)
        assert(feedWindow(s, 32, polluted[step]));
    assert(s.settled && s.currentStep == 1);

    // Real load drops Step 1 to 43% for 2 consecutive windows -> must NOT deadlock!
    assert(!feedWindow(s, 32, 14)); // 1st bad window: 43%
    assert(s.settled && s.currentStep == 1);

    assert(feedWindow(s, 32, 14)); // 2nd bad window: 43% -> unlocks re-probe to Step 2!
    assert(!s.settled);
    assert(s.currentStep == 2);
    assert(s.reprobes == 1);

    // Clean re-probe finds Step 3 (1SS MCS9+STBC) at 93% -> locks immediately!
    assert(feedWindow(s, 32, 20)); // Step 2: 62% -> Step 3
    assert(s.currentStep == 3);
    assert(!feedWindow(s, 32, 30)); // Step 3: 93% -> locked!
    assert(!feedWindow(s, 32, 30));
    assert(s.currentStep == 3 && s.stepAccepted);
}

void testStepperSettledDirectSwitchToCleanStep() {
    ItlAWDL::TxBaRateStepper s;
    s.reset();
    // Initial probe: Step 2 @ 81% beats Step 5 @ 81%.
    const uint8_t acks[8] = {4, 6, 26, 20, 20, 26, 20, 20};
    for (int step = 0; step < 8; ++step)
        assert(feedWindow(s, 32, acks[step]));
    assert(s.settled && s.currentStep == 2);

    // Step 2 degrades to 43% for 2 windows -> switches directly to clean Step 5 (81% >= 75%).
    assert(!feedWindow(s, 32, 14));
    assert(feedWindow(s, 32, 14));
    assert(s.settled && s.currentStep == 5 && s.reprobes == 0);
}

void testStepperDegradesFromPreviouslyAcceptedStep() {
    ItlAWDL::TxBaRateStepper s;
    s.reset(7, 2, true); // Start at step 2
    assert(s.currentStep == 2);
    // Initial lucky window at 93% accepts step 2.
    assert(!feedWindow(s, 32, 30));
    assert(s.stepAccepted);

    // Later real bulk load drops step 2 to 43% (< 65% hold): recomputes bestScore
    // so step 2's stale 93% does not poison settlement, and advances to step 3.
    assert(feedWindow(s, 32, 14));
    assert(s.currentStep == 3);
    assert(s.stepAckPct[2] == 43);

    // Probe 3..7 with step 5 at 81% (highest score) -> settles on step 5, not stale step 2.
    const uint8_t acks[5] = {16, 16, 26, 24, 24};
    for (int i = 0; i < 5; ++i)
        assert(feedWindow(s, 32, acks[i]));
    assert(s.settled);
    assert(s.currentStep == 5);
    assert(s.bestStep == 5);
}

void testStepperSmoothCurveAndRealTrace() {
    using ItlAWDL::TxBaRateStepper;

    // Verify smooth monotonic transition across 74% -> 75% (no cliff jump).
    const uint8_t smoothSteps[2] = {1, 7};
    for (uint8_t step : smoothSteps) {
        const uint32_t s74 = TxBaRateStepper::effectiveScore(step, 74, true);
        const uint32_t s75 = TxBaRateStepper::effectiveScore(step, 75, true);
        assert(s75 > s74);
        assert((s75 - 100000U) * 100U <= (s74 - 100000U) * 125U);
    }

    // Real Intel 9560 trace regression: Step 1 (650 Mbps SGI @ 72%) beats
    // Step 7 (263 Mbps LGI @ 75%), while a truly clean fast 1SS Step 3 @ 93% wins.
    assert(TxBaRateStepper::effectiveScore(1, 72, true) >
           TxBaRateStepper::effectiveScore(7, 75, true));
    assert(TxBaRateStepper::effectiveScore(3, 93, true) >
           TxBaRateStepper::effectiveScore(1, 72, true));

    // Full 8-step probe on real trace [63, 72, 66, 46, 54, 66, 58, 69]
    // settles on Step 1 instead of getting trapped at Step 7.
    TxBaRateStepper s;
    s.reset();
    const uint8_t tracePct[8] = {63, 72, 66, 46, 54, 66, 58, 69};
    for (int step = 0; step < 8; ++step) {
        assert(s.currentStep == step);
        assert(feedWindow(s, 100, tracePct[step]));
    }
    assert(s.settled);
    assert(s.currentStep == 1);
    assert(s.bestStep == 1);
    assert(s.bestAckPct == 72);
}

} // namespace

int main() {
    testLqTables();
    testSanitizers();
    testStepperHealthyStaysOnStep0();
    testStepperSkipsTinyAckBatches();
    testStepperLocksOnClean1ssStepAndSkipsStaleInFlightBatches();
    testStepperPenalizesDegraded2ssVsClean1ss();
    testStepperSmoothCurveAndRealTrace();
    testStepperAllSub65PicksHighestAckAndCapsReprobes();
    testStepperGoodputSettleAndDegrade();
    testStepperSettledRecoveryAndReprobe();
    testStepperSettledDirectSwitchToCleanStep();
    testStepperDegradesFromPreviouslyAcceptedStep();
    std::puts("awdl_iwm_tx_rate: passed");
    return 0;
}
