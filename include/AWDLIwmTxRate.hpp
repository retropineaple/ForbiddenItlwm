#pragma once
// AWDL TX LQ rate table builder and BA-feedback rate stepper for hal_iwm.
//
// Some Apple peers (e.g. iPhone 17 / Apple N1) fail most A-MPDUs sent at
// static VHT80 2SS MCS9 SGI BCC with 0 us MPDU density, collapsing BA ACK
// rates to <10%. This helper builds LDPC-first VHT80 tables with SISO antenna
// alternation and optional 1SS STBC, maps MPDU density microseconds to Intel
// STA_FLG_AGG_MPDU_DENS bits, and probes across a high-to-low PHY ladder until
// a high-ACK (>=85%) profile is found or the highest effective-goodput profile
// is selected (with a gentle linear efficiency ramp across 65..80% ACK).
#include <stddef.h>
#include <stdint.h>
#ifdef KERNEL
#include <libkern/libkern.h>
#else
#include <stdio.h>
#endif

namespace ItlAWDL {

constexpr unsigned kIwmLqTableSize = 16;
constexpr uint8_t kIwmLqStepCount = 8;
constexpr uint8_t kIwmLqFirst1ssStep = 3;
constexpr uint8_t kIwmDefaultAggFrameLimit = 63;
constexpr uint8_t kIwmMaxAggFrameLimit = 63;

// Intel ucode rate_n_flags bit definitions (verified by static_assert in
// itlwm/hal_iwm/mac80211.cpp against rs.h / if_iwmreg.h).
constexpr uint32_t kIwmRateMcsHtMsk       = 1U << 8;
constexpr uint32_t kIwmRateMcsVhtMsk      = 1U << 26;
constexpr uint32_t kIwmRateMcsChanWidth20 = 0U << 11;
constexpr uint32_t kIwmRateMcsChanWidth80 = 2U << 11;
constexpr uint32_t kIwmRateMcsSgiMsk      = 1U << 13;
constexpr uint32_t kIwmRateMcsAntPos      = 14;
constexpr uint32_t kIwmRateMcsAntAbMsk    = 3U << 14;
constexpr uint32_t kIwmRateMcsLdpcMsk     = 1U << 27;
constexpr uint32_t kIwmRateVhtNssPos      = 4;

// Intel ADD_STA station_flags MPDU density definitions.
constexpr uint32_t kIwmStaFlgAggMpduDensShift = 23;
constexpr uint32_t kIwmStaFlgAggMpduDens2Us   = 4U << kIwmStaFlgAggMpduDensShift;
constexpr uint32_t kIwmStaFlgAggMpduDens4Us   = 5U << kIwmStaFlgAggMpduDensShift;
constexpr uint32_t kIwmStaFlgAggMpduDens8Us   = 6U << kIwmStaFlgAggMpduDensShift;
constexpr uint32_t kIwmStaFlgAggMpduDens16Us  = 7U << kIwmStaFlgAggMpduDensShift;

// Intel LQ_CMD ss_params definitions (when IWM_UCODE_TLV_API_LQ_SS_PARAMS is set).
constexpr uint32_t kIwmLqSsStbc1ssAllowed = 1U << 0;
constexpr uint32_t kIwmLqSsParamsValid    = 1U << 31;

inline uint32_t iwmMpduDensityFlag(unsigned densUS) {
    switch (densUS) {
        case 2:  return kIwmStaFlgAggMpduDens2Us;
        case 4:  return kIwmStaFlgAggMpduDens4Us;
        case 8:  return kIwmStaFlgAggMpduDens8Us;
        case 16: return kIwmStaFlgAggMpduDens16Us;
        default: return 0;
    }
}

inline unsigned sanitizeMpduDensityUS(int densUS) {
    switch (densUS) {
        case 0:
        case 2:
        case 4:
        case 8:
        case 16:
            return static_cast<unsigned>(densUS);
        default:
            return 4;
    }
}

inline uint8_t sanitizeAggFrameLimit(int limit) {
    if (limit >= 2 && limit <= kIwmMaxAggFrameLimit)
        return static_cast<uint8_t>(limit);
    return kIwmDefaultAggFrameLimit;
}

inline uint16_t awdlLqStepPhyMbps(uint8_t step, bool vht80) {
    if (vht80) {
        static constexpr uint16_t kVht80Phy[kIwmLqStepCount] = {
            867, // step 0: VHT80 2SS MCS9..7 SGI (2 retries/rate)
            650, // step 1: VHT80 2SS MCS7..5 SGI (2 retries/rate)
            526, // step 2: VHT80 2SS MCS6..4 LGI (2 retries/rate)
            433, // step 3: VHT80 1SS MCS9 SGI + STBC
            390, // step 4: VHT80 1SS MCS8 SGI + STBC
            390, // step 5: VHT80 1SS MCS8 SGI (ANT_B first)
            325, // step 6: VHT80 1SS MCS7 SGI + STBC
            263, // step 7: VHT80 1SS MCS6 LGI
        };
        return step < kIwmLqStepCount ? kVht80Phy[step] : 263;
    }
    return step == 0 ? 144 : 72;
}

struct IwmLqTableResult {
    uint32_t rates[kIwmLqTableSize]{};
    uint8_t mimoDelim = 0;
    uint8_t primaryAnt = 1;
    bool allowStbc1ss = false;
};

// Build the 16-entry Intel LQ rate table for AWDL peer STA TX aggregation.
//
// When `vht80` is true and `has2ss` is true (2SS steps mirror rs.cpp with 2
// retries per primary MCS before falling back to SISO and OFDM):
//   step 0: VHT80 2SS MCS9,8,7 SGI (x2 each) -> 1SS MCS7..2 SGI (A<->B) -> OFDM
//   step 1: VHT80 2SS MCS7,6,5 SGI (x2 each) -> 1SS MCS7..2 SGI (A<->B) -> OFDM
//   step 2: VHT80 2SS MCS6,5,4 LGI (x2 each) -> 1SS MCS6..1 LGI (A<->B) -> OFDM
//   step 3: VHT80 1SS MCS9..3 SGI + STBC (A<->B) -> 1SS MCS4..0 LGI -> OFDM
//   step 4: VHT80 1SS MCS8..2 SGI + STBC (A<->B) -> 1SS MCS4..0 LGI -> OFDM
//   step 5: VHT80 1SS MCS8..2 SGI (ANT_B first, B<->A) -> 1SS MCS4..0 LGI -> OFDM
//   step 6: VHT80 1SS MCS7..1 SGI + STBC (A<->B) -> 1SS MCS4..0 LGI -> OFDM
//   step 7: VHT80 1SS MCS6..0 LGI (A<->B) -> HT20 1SS MCS5..1 LGI -> OFDM
//
// When `vht80` is false and `has2ss` is true:
//   step 0: HT20 2SS MCS15..10 SGI -> 1SS MCS7..2 SGI (A<->B) -> OFDM
//   step >= 1: HT20 1SS MCS7..0 SGI (A<->B) -> OFDM
inline IwmLqTableResult buildAwdlLqTable(bool vht80, bool has2ss, uint8_t txAntMask,
                                         bool preferBcc, uint8_t step,
                                         bool stbcAllowed = true) {
    IwmLqTableResult out{};
    const bool haveA = (txAntMask & 1U) != 0;
    const bool haveB = (txAntMask & 2U) != 0;
    const uint8_t antA = haveA ? 1U : 2U;
    const uint8_t antB = haveB ? 2U : antA;
    const bool preferAntB = (step == 5) && haveB;
    const uint8_t firstAnt = preferAntB ? antB : antA;
    const uint8_t secondAnt = (firstAnt == antA) ? antB : antA;
    const uint32_t abAnt = kIwmRateMcsAntAbMsk;

    out.primaryAnt = firstAnt;
    unsigned idx = 0;
    unsigned sisoToggle = 0;
    const auto nextSisoAnt = [&]() -> uint32_t {
        const uint8_t a = (has2ss && haveA && haveB && (sisoToggle & 1U)) ? secondAnt : firstAnt;
        ++sisoToggle;
        return static_cast<uint32_t>(a) << kIwmRateMcsAntPos;
    };
    const auto push = [&](uint32_t rnf) {
        if (idx < kIwmLqTableSize)
            out.rates[idx++] = rnf;
    };
    const auto pushOfdm = [&]() {
        push(0x09U | nextSisoAnt()); // 24 Mbps
        push(0x0BU | nextSisoAnt()); // 18 Mbps
        push(0x05U | nextSisoAnt()); // 12 Mbps
        push(0x0DU | nextSisoAnt()); //  6 Mbps
    };

    if (vht80 && has2ss) {
        const uint32_t ldpcPrimary = preferBcc ? 0U : kIwmRateMcsLdpcMsk;
        if (step == 0 || step == 1) {
            const uint32_t base2ss = (1U << kIwmRateVhtNssPos) | kIwmRateMcsVhtMsk |
                kIwmRateMcsChanWidth80 | kIwmRateMcsSgiMsk | ldpcPrimary | abAnt;
            const uint32_t topMcs = (step == 0) ? 9U : 7U;
            for (uint32_t mcs = topMcs; mcs + 2U >= topMcs; --mcs) {
                push(mcs | base2ss);
                push(mcs | base2ss);
                if (mcs == topMcs - 2U)
                    break;
            }
            out.mimoDelim = static_cast<uint8_t>(idx);
            const uint32_t base1ss = kIwmRateMcsVhtMsk |
                kIwmRateMcsChanWidth80 | kIwmRateMcsSgiMsk | ldpcPrimary;
            for (uint32_t mcs = 7; mcs >= 2; --mcs)
                push(mcs | base1ss | nextSisoAnt());
            pushOfdm();
        } else if (step == 2) {
            const uint32_t base2ss = (1U << kIwmRateVhtNssPos) | kIwmRateMcsVhtMsk |
                kIwmRateMcsChanWidth80 | ldpcPrimary | abAnt;
            for (uint32_t mcs = 6; mcs >= 4; --mcs) {
                push(mcs | base2ss);
                push(mcs | base2ss);
            }
            out.mimoDelim = static_cast<uint8_t>(idx);
            const uint32_t base1ss = kIwmRateMcsVhtMsk |
                kIwmRateMcsChanWidth80 | ldpcPrimary;
            for (int mcs = 6; mcs >= 1; --mcs)
                push(static_cast<uint32_t>(mcs) | base1ss | nextSisoAnt());
            pushOfdm();
        } else if (step == 3 || step == 4 || step == 5 || step == 6) {
            out.mimoDelim = 0;
            out.allowStbc1ss = stbcAllowed && (step == 3 || step == 4 || step == 6);
            const int topMcs = (step == 3) ? 9 : (step == 4 || step == 5) ? 8 : 7;
            const int lowMcs = topMcs - 6;
            const uint32_t base1ssSgi = kIwmRateMcsVhtMsk |
                kIwmRateMcsChanWidth80 | kIwmRateMcsSgiMsk | ldpcPrimary;
            for (int mcs = topMcs; mcs >= lowMcs; --mcs)
                push(static_cast<uint32_t>(mcs) | base1ssSgi | nextSisoAnt());
            const uint32_t base1ssLgi = kIwmRateMcsVhtMsk |
                kIwmRateMcsChanWidth80 | ldpcPrimary;
            for (int mcs = 4; mcs >= 0; --mcs)
                push(static_cast<uint32_t>(mcs) | base1ssLgi | nextSisoAnt());
            pushOfdm();
        } else {
            out.mimoDelim = 0;
            const uint32_t base1ssLgi = kIwmRateMcsVhtMsk |
                kIwmRateMcsChanWidth80 | ldpcPrimary;
            for (int mcs = 6; mcs >= 0; --mcs)
                push(static_cast<uint32_t>(mcs) | base1ssLgi | nextSisoAnt());
            const uint32_t baseHt1ss = kIwmRateMcsHtMsk | kIwmRateMcsChanWidth20;
            for (int mcs = 5; mcs >= 1; --mcs)
                push(static_cast<uint32_t>(mcs) | baseHt1ss | nextSisoAnt());
            pushOfdm();
        }
    } else if (has2ss && step == 0) {
        const uint32_t base2ss = kIwmRateMcsHtMsk | kIwmRateMcsChanWidth20 |
            kIwmRateMcsSgiMsk | abAnt;
        for (uint32_t mcs = 15; mcs >= 10; --mcs)
            push(mcs | base2ss);
        out.mimoDelim = static_cast<uint8_t>(idx);
        const uint32_t base1ss = kIwmRateMcsHtMsk | kIwmRateMcsChanWidth20 |
            kIwmRateMcsSgiMsk;
        for (uint32_t mcs = 7; mcs >= 2; --mcs)
            push(mcs | base1ss | nextSisoAnt());
        pushOfdm();
    } else {
        out.mimoDelim = 0;
        const uint32_t base1ss = kIwmRateMcsHtMsk | kIwmRateMcsChanWidth20 |
            kIwmRateMcsSgiMsk;
        for (int mcs = 7; mcs >= 0; --mcs)
            push(static_cast<uint32_t>(mcs) | base1ss | nextSisoAnt());
        const uint8_t ofdm[8] = {0x0CU, 0x08U, 0x0AU, 0x09U, 0x0BU, 0x05U, 0x0FU, 0x0DU};
        for (uint8_t p : ofdm)
            push(static_cast<uint32_t>(p) | nextSisoAnt());
    }

    while (idx < kIwmLqTableSize)
        push(0x0DU | nextSisoAnt());
    return out;
}

// Evaluates BA notification feedback in short windows and probes down the
// high-to-low PHY ladder until a clean (>=85% BA ACK) profile is found. Once
// a profile is accepted, hysteresis (>=65% BA ACK) keeps it stable across minor
// RF dips. If no profile reaches >=85%, after evaluating through `maxStep` it
// settles on the profile with the highest effective goodput proxy (PHY * ACK%
// with a gentle linear efficiency weight from 75% at 65% ACK to 100% at 80%
// ACK, avoiding discontinuous cliffs). If a settled step later degrades
// below 60% ACK for two consecutive windows, it switches to a clean known step
// or unlocks a bounded re-probe so a polluted initial probe cannot deadlock TX.
struct TxBaRateStepper {
    static constexpr uint32_t kMinBatches = 32;
    static constexpr uint32_t kMinTxed = 768;
    static constexpr uint8_t kMinBatchTxed = 4;
    static constexpr uint8_t kStepSettleSkipBatches = 2;
    static constexpr uint8_t kLockAckPct = 85;
    static constexpr uint8_t kHoldAckPct = 65;
    static constexpr uint8_t kSettledHoldAckPct = 60;
    static constexpr uint8_t kCleanSwitchAckPct = 75;
    static constexpr uint8_t kFullScoreAckPct = 80;
    static constexpr uint8_t kSettledBadLimit = 2;
    static constexpr uint8_t kReprobeHoldoffWindows = 6;
    static constexpr uint8_t kMaxReprobes = 1;
    static constexpr uint8_t kUntestedPct = 255;

    uint8_t startStep = 0;
    uint8_t maxStep = kIwmLqStepCount - 1;
    uint8_t currentStep = 0;
    uint8_t bestStep = 0;
    uint8_t bestAckPct = 0;
    uint32_t bestScore = 0;
    bool vht80Mode = true;
    bool hasBest = false;
    bool stepAccepted = false;
    bool settled = false;
    uint8_t settledBadWindows = 0;
    uint8_t reprobeHoldoff = 0;
    uint8_t reprobes = 0;
    uint8_t settleSkipBatches = 0;
    uint32_t winBatches = 0;
    uint32_t winTxed = 0;
    uint32_t winAcked = 0;
    uint32_t stepChanges = 0;
    uint8_t lastAckPct = kUntestedPct;
    uint8_t stepAckPct[kIwmLqStepCount]{
        kUntestedPct, kUntestedPct, kUntestedPct, kUntestedPct,
        kUntestedPct, kUntestedPct, kUntestedPct, kUntestedPct
    };

    static uint32_t effectiveScore(uint8_t step, uint8_t ackPct, bool vht80) {
        const uint32_t phy = awdlLqStepPhyMbps(step, vht80);
        if (ackPct < kHoldAckPct) {
            // Below 65% BA ACK, A-MPDU retries and BA head-of-line stalls
            // dominate airtime: rank strictly by ACK% so failing 2SS profiles
            // cannot override cleaner 1SS steps with inflated nominal PHY.
            return static_cast<uint32_t>(ackPct) * 1000U + phy;
        }
        // Usable (>=65%) profiles always outscore degraded (<65%) ones.
        // Across 65..79%, gently ramp efficiency weight w from 75% to 100%
        // linearly (75 at 65%, 83 at 70%, 86 at 72%, 91 at 75%, 96 at 78%,
        // 100 at 80%) so minor dips do not over-penalize high-PHY 2SS steps.
        uint32_t w = 100U;
        if (ackPct < kFullScoreAckPct) {
            const uint32_t d = static_cast<uint32_t>(ackPct - kHoldAckPct);
            w = 75U + (d * 25U) / (kFullScoreAckPct - kHoldAckPct);
        }
        const uint32_t goodput = (phy * static_cast<uint32_t>(ackPct) * w) / 100U;
        return 100000U + goodput;
    }

    void clearWindow() {
        winBatches = 0;
        winTxed = 0;
        winAcked = 0;
    }

    void reset(uint8_t newMaxStep = kIwmLqStepCount - 1,
               uint8_t newStartStep = 0,
               bool newVht80Mode = true) {
        maxStep = newMaxStep < kIwmLqStepCount ? newMaxStep : static_cast<uint8_t>(kIwmLqStepCount - 1);
        startStep = newStartStep <= maxStep ? newStartStep : maxStep;
        currentStep = startStep;
        bestStep = startStep;
        bestAckPct = 0;
        bestScore = 0;
        vht80Mode = newVht80Mode;
        hasBest = false;
        stepAccepted = false;
        settled = false;
        settledBadWindows = 0;
        reprobeHoldoff = 0;
        reprobes = 0;
        settleSkipBatches = 0;
        clearWindow();
        lastAckPct = kUntestedPct;
        for (uint8_t i = 0; i < kIwmLqStepCount; ++i)
            stepAckPct[i] = kUntestedPct;
    }

    bool hasMeasured() const {
        for (uint8_t i = 0; i < kIwmLqStepCount; ++i) {
            if (stepAckPct[i] != kUntestedPct)
                return true;
        }
        return false;
    }

    void recomputeBest() {
        hasBest = false;
        bestStep = startStep;
        bestAckPct = 0;
        bestScore = 0;
        for (uint8_t i = startStep; i <= maxStep && i < kIwmLqStepCount; ++i) {
            if (stepAckPct[i] == kUntestedPct)
                continue;
            const uint32_t score = effectiveScore(i, stepAckPct[i], vht80Mode);
            if (!hasBest || score > bestScore ||
                (score == bestScore && stepAckPct[i] > bestAckPct)) {
                hasBest = true;
                bestScore = score;
                bestAckPct = stepAckPct[i];
                bestStep = i;
            }
        }
    }

    void formatStats(char *buf, size_t size) const {
        if (!buf || size == 0)
            return;
        int pos = snprintf(buf, size, "step=%u best=%u(%u%%) settled=%d [",
                           static_cast<unsigned>(currentStep),
                           static_cast<unsigned>(bestStep),
                           static_cast<unsigned>(bestAckPct),
                           settled ? 1 : 0);
        for (uint8_t i = 0; i < kIwmLqStepCount && pos > 0 && static_cast<size_t>(pos) + 8 < size; ++i) {
            const char *sep = i ? "," : "";
            if (stepAckPct[i] == kUntestedPct)
                pos += snprintf(buf + pos, size - static_cast<size_t>(pos), "%s-", sep);
            else
                pos += snprintf(buf + pos, size - static_cast<size_t>(pos), "%s%u",
                                sep, static_cast<unsigned>(stepAckPct[i]));
        }
        if (pos > 0 && static_cast<size_t>(pos) + 2 <= size)
            snprintf(buf + pos, size - static_cast<size_t>(pos), "]");
    }

    // Record one BA notification. Returns true iff `currentStep` changed and
    // the caller should schedule an LQ update on the command gate.
    bool noteBa(uint8_t txed, uint8_t acked) {
        // Ignore tiny control/ACK batches (e.g. QUIC ACKs during RX transfers)
        // so receive-side traffic does not corrupt TX rate selection.
        if (txed < kMinBatchTxed)
            return false;
        // Skip the first few in-flight BA notifications right after an LQ
        // table switch so residual batches sent at the previous rate do not
        // pollute the new step's measurement window.
        if (settleSkipBatches > 0) {
            --settleSkipBatches;
            return false;
        }
        ++winBatches;
        winTxed += txed;
        winAcked += acked <= txed ? acked : txed;
        if (winBatches < kMinBatches || winTxed < kMinTxed)
            return false;

        const uint8_t pct = static_cast<uint8_t>((winAcked * 100U) / winTxed);
        lastAckPct = pct;
        if (currentStep < kIwmLqStepCount)
            stepAckPct[currentStep] = pct;
        recomputeBest();
        clearWindow();

        if (settled) {
            if (pct >= kSettledHoldAckPct) {
                settledBadWindows = 0;
                if (reprobeHoldoff > 0)
                    --reprobeHoldoff;
                return false;
            }
            if (reprobeHoldoff > 0) {
                --reprobeHoldoff;
                return false;
            }
            if (++settledBadWindows < kSettledBadLimit)
                return false;
            settledBadWindows = 0;
            if (hasBest && bestStep != currentStep && bestAckPct >= kCleanSwitchAckPct) {
                currentStep = bestStep;
                ++stepChanges;
                settleSkipBatches = kStepSettleSkipBatches;
                return true;
            }
            if (reprobes < kMaxReprobes && startStep < maxStep) {
                ++reprobes;
                settled = false;
                stepAccepted = false;
                const uint8_t failedStep = currentStep;
                for (uint8_t i = 0; i < kIwmLqStepCount; ++i)
                    stepAckPct[i] = kUntestedPct;
                if (failedStep < kIwmLqStepCount)
                    stepAckPct[failedStep] = pct;
                recomputeBest();
                // If a 2SS step degraded, continue stepping down into lower 2SS/1SS
                // profiles; if a 1SS step degraded, re-probe from startStep so a
                // transient Away dip cannot trap TX in slow 1SS for the whole session.
                const uint8_t nextStep =
                    (vht80Mode && failedStep >= kIwmLqFirst1ssStep && startStep < failedStep)
                        ? startStep
                        : (failedStep < maxStep
                               ? static_cast<uint8_t>(failedStep + 1)
                               : startStep);
                if (nextStep != currentStep) {
                    currentStep = nextStep;
                    ++stepChanges;
                    settleSkipBatches = kStepSettleSkipBatches;
                    return true;
                }
            } else {
                reprobeHoldoff = kReprobeHoldoffWindows;
            }
            return false;
        }

        if (pct >= kLockAckPct) {
            stepAccepted = true;
            return false;
        }
        if (stepAccepted && pct >= kHoldAckPct)
            return false;

        stepAccepted = false;
        if (currentStep < maxStep) {
            ++currentStep;
            ++stepChanges;
            settleSkipBatches = kStepSettleSkipBatches;
            return true;
        }
        settled = true;
        settledBadWindows = 0;
        reprobeHoldoff = reprobes ? kReprobeHoldoffWindows : 0;
        if (bestStep != currentStep) {
            currentStep = bestStep;
            ++stepChanges;
            settleSkipBatches = kStepSettleSkipBatches;
            return true;
        }
        return false;
    }
};

} // namespace ItlAWDL
