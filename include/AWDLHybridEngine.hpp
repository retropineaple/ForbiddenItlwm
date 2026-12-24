// Pure response validation and exchange state for the hybrid Auto Unlock ranging path.
//
// Everything here is independent of the driver and firmware, so the host tests
// (tests/awdl_hybrid_engine.cpp) exercise the same parser, PN/dialog checks,
// timing bounds, burst aggregation and retry state machine as the kext.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace ItlHybrid {

constexpr uint8_t kDefaultChannel = 6;
constexpr size_t kResponseLen[3] = { 188, 169, 121 };
constexpr unsigned kBurstCount = 4;
constexpr unsigned kFramesPerBurst = 3;
constexpr unsigned kMaxRounds = 4;
constexpr uint64_t kMaxRequestToFirstUS = 150000ULL;
constexpr uint64_t kMaxBurstGapUS = 100000ULL;
constexpr uint64_t kTimingToleranceUS = 50000ULL;
constexpr uint64_t kRoundIntervalUS = 30000ULL;
constexpr uint64_t kRoundTimeoutUS = 60000ULL;
constexpr unsigned kMaxRoundRetries = 2;
constexpr unsigned kMaxInstallRetries = 3;
constexpr size_t kMaxRequestLen = 39;

inline uint8_t normalizeChannel(uint8_t channel)
{
    if ((channel >= 1 && channel <= 14) || (channel >= 36 && channel <= 177))
        return channel;
    return kDefaultChannel;
}

struct ResponseInfo {
    uint8_t dialog;
    uint8_t followup;
    bool hasElapsed;
    uint32_t elapsedUS;
};

inline bool tlvTaken(const uint8_t *p, size_t len, size_t *off,
                     uint8_t *tag, const uint8_t **val, size_t *vlen)
{
    if (!p || !off || !tag || !val || !vlen || *off > len || len - *off < 2)
        return false;
    const size_t l = size_t(p[*off + 1]);
    if (len - *off - 2 < l)
        return false;
    *tag = p[*off];
    *val = p + *off + 2;
    *vlen = l;
    *off += 2 + l;
    return true;
}

inline bool vendorIeTaken(const uint8_t *p, size_t len, size_t *off,
                          const uint8_t **nested, size_t *nestedLen)
{
    if (!p || !off || !nested || !nestedLen || *off > len || len - *off < 2 ||
        p[*off] != 0xdd)
        return false;
    const size_t l = size_t(p[*off + 1]);
    if (l < 5 || len - *off - 2 < l)
        return false;
    const uint8_t *v = p + *off + 2;
    if (v[0] != 0x00 || v[1] != 0x17 || v[2] != 0xf2 || v[3] != 0x0b || v[4] != 0x01)
        return false;
    *nested = v + 5;
    *nestedLen = l - 5;
    *off += 2 + l;
    return true;
}

struct TlvRule {
    uint8_t tag;
    int exactLen;       // -1 means any length
    bool required;
    bool multiple;
};

inline bool validateTlvChain(const uint8_t *p, size_t len,
                             const TlvRule *rules, unsigned ruleCount)
{
    if (!p || !rules || !ruleCount || ruleCount > 4)
        return false;
    bool seen[4] = {};
    size_t off = 0;
    while (off < len) {
        uint8_t tag = 0;
        const uint8_t *val = nullptr;
        size_t vlen = 0;
        if (!tlvTaken(p, len, &off, &tag, &val, &vlen))
            return false;
        unsigned rule = 0;
        while (rule < ruleCount && rules[rule].tag != tag)
            ++rule;
        if (rule == ruleCount)
            return false;
        if (rules[rule].exactLen >= 0 && vlen != size_t(rules[rule].exactLen))
            return false;
        if (!rules[rule].multiple && seen[rule])
            return false;
        seen[rule] = true;
    }
    for (unsigned i = 0; i < ruleCount; ++i)
        if (rules[i].required && !seen[i])
            return false;
    return true;
}

inline bool parseResponse(const uint8_t *body, size_t blen, uint32_t kind,
                          struct ResponseInfo *info)
{
    if (!body || !info || kind >= 3 || blen != kResponseLen[kind] || blen < 20)
        return false;
    memset(info, 0, sizeof(*info));
    if (body[0] != 9 || body[1] != 33)
        return false;
    info->dialog = body[2];
    info->followup = body[3];
    size_t off = 20;
    const uint8_t *nested = nullptr;
    size_t nlen = 0;
    if (kind == 0) {
        if (off + 11 > blen || body[off] != 0xce || body[off + 1] != 9)
            return false;
        off += 11;
        if (!vendorIeTaken(body, blen, &off, &nested, &nlen) || off != blen)
            return false;
        static const TlvRule rules[] = {
            { 3, 0x84, true, false },
            { 2, -1, false, true },
            { 6, -1, false, true },
        };
        return validateTlvChain(nested, nlen, rules, 3);
    }
    if (kind == 1) {
        if (!vendorIeTaken(body, blen, &off, &nested, &nlen) || off != blen)
            return false;
        static const TlvRule rules[] = {
            { 2, 6, true, false },
            { 3, 0x84, true, false },
        };
        return validateTlvChain(nested, nlen, rules, 2);
    }
    if (!vendorIeTaken(body, blen, &off, &nested, &nlen) || off != 35)
        return false;
    static const TlvRule firstRules[] = {
        { 2, 6, true, false },
    };
    if (!validateTlvChain(nested, nlen, firstRules, 1))
        return false;
    if (!vendorIeTaken(body, blen, &off, &nested, &nlen) || off != blen)
        return false;
    size_t noff = 0;
    uint8_t tag = 0;
    const uint8_t *val = nullptr;
    size_t vlen = 0;
    if (!tlvTaken(nested, nlen, &noff, &tag, &val, &vlen) ||
        tag != 7 || vlen != 0x4d || noff != nlen)
        return false;
    if (val[0] != 1 || val[1] != 0 || val[2] != 0 || val[3] != 0 ||
        val[4] != 0x47 || val[5] != 0x00)
        return false;
    const uint32_t elapsed = uint32_t(val[12]) | (uint32_t(val[13]) << 8);
    if (!elapsed)
        return false;
    info->hasElapsed = true;
    info->elapsedUS = elapsed;
    return true;
}

inline bool ccmpPn(const uint8_t *frame, size_t len, uint64_t *pn)
{
    if (!pn)
        return false;
    *pn = 0;
    if (!frame || len < 32 + 20)
        return false;
    const uint8_t *iv = frame + 24;
    if (iv[2] != 0 || iv[3] != 0x20)
        return false;
    const uint64_t value = (uint64_t)iv[0] | ((uint64_t)iv[1] << 8) |
        ((uint64_t)iv[4] << 16) | ((uint64_t)iv[5] << 24) |
        ((uint64_t)iv[6] << 32) | ((uint64_t)iv[7] << 40);
    if (!value)
        return false;
    *pn = value;
    return true;
}

inline bool timingConsistent(uint32_t watchElapsedUS, bool requestTxValid,
                             uint64_t requestTxUS, uint64_t rxUS)
{
    if (!watchElapsedUS || !requestTxValid || rxUS < requestTxUS)
        return false;
    const uint64_t hostElapsedUS = rxUS - requestTxUS;
    // The host interval also includes driver/firmware TX queuing and RX task
    // latency, so it is normally longer than the Watch's receive-to-build
    // elapsed time. Reject only a watch-reported interval that is older than
    // the request-to-response host interval can account for.
    return uint64_t(watchElapsedUS) <= hostElapsedUS + kTimingToleranceUS;
}

inline int32_t median3(int32_t v0, int32_t v1, int32_t v2)
{
    if (v0 > v1) { const int32_t t = v0; v0 = v1; v1 = t; }
    if (v1 > v2) { const int32_t t = v1; v1 = v2; v2 = t; }
    if (v0 > v1) { const int32_t t = v0; v0 = v1; v1 = t; }
    return v1;
}

enum RxOutcome {
    RxIgnored = 0,
    RxAccepted = 1,
    RxBurstComplete = 2,
    RxSuccess = 3,
    RxTimingFailed = 4,
};

// State of one authenticated response exchange: four bursts of three
// responses, with increasing CCMP PN, sequential dialogs and per-burst medians.
struct BurstTracker {
    uint32_t burstsDone;
    uint32_t burstFrames;
    int32_t burstRssi[kBurstCount][kFramesPerBurst];
    int32_t burstSnr[kBurstCount][kFramesPerBurst];
    uint32_t burstChannel[kBurstCount][kFramesPerBurst];
    int32_t sampleRssi[kBurstCount];
    int32_t sampleSnr[kBurstCount];
    uint32_t sampleChannel[kBurstCount];
    uint32_t sampleCount;
    int32_t aggregateRssi;
    uint32_t frameCount;
    bool lastPnValid;
    uint64_t lastPn;
    bool dialogValid;
    uint8_t lastDialog;
    uint8_t burstFirstDialog;
    bool lastRxValid;
    uint64_t lastRxUS;

    void reset()
    {
        memset(this, 0, sizeof(*this));
    }

    RxOutcome note(const struct ResponseInfo &info, uint64_t pn, uint32_t channel,
                   int32_t rssi, int32_t snr, uint64_t rxUS,
                   bool requestTxValid, uint64_t requestTxUS)
    {
        if (burstsDone >= kBurstCount || burstFrames >= kFramesPerBurst || !rxUS)
            return RxIgnored;
        if (burstFrames == 0) {
            if (!requestTxValid || rxUS < requestTxUS ||
                rxUS - requestTxUS > kMaxRequestToFirstUS)
                return RxIgnored;
        } else if (!lastRxValid || rxUS < lastRxUS ||
                   rxUS - lastRxUS > kMaxBurstGapUS) {
            return RxIgnored;
        }
        if (!pn || (lastPnValid && pn <= lastPn))
            return RxIgnored;
        const uint32_t responseKind = burstFrames;
        if (responseKind == 0) {
            if (info.followup != 0)
                return RxIgnored;
            if (dialogValid && info.dialog != uint8_t(lastDialog + 1))
                return RxIgnored;
            burstFirstDialog = info.dialog;
        } else if (info.dialog != uint8_t(burstFirstDialog + responseKind) ||
                   info.followup != uint8_t(burstFirstDialog + responseKind - 1)) {
            return RxIgnored;
        }
        if (responseKind == 2 &&
            (!info.hasElapsed || !timingConsistent(info.elapsedUS, requestTxValid, requestTxUS, rxUS)))
            return RxTimingFailed;
        dialogValid = true;
        lastDialog = info.dialog;
        lastRxUS = rxUS;
        lastRxValid = true;
        lastPn = pn;
        lastPnValid = true;
        burstRssi[burstsDone][responseKind] = rssi;
        burstSnr[burstsDone][responseKind] = snr;
        burstChannel[burstsDone][responseKind] = channel;
        ++burstFrames;
        ++frameCount;
        if (burstFrames < kFramesPerBurst)
            return RxAccepted;
        const uint32_t b = burstsDone;
        sampleRssi[b] = median3(burstRssi[b][0], burstRssi[b][1], burstRssi[b][2]);
        if (burstSnr[b][0] > 0 && burstSnr[b][1] > 0 && burstSnr[b][2] > 0)
            sampleSnr[b] = median3(burstSnr[b][0], burstSnr[b][1], burstSnr[b][2]);
        else
            sampleSnr[b] = 0;
        sampleChannel[b] = burstChannel[b][0];
        ++burstsDone;
        sampleCount = burstsDone;
        burstFrames = 0;
        lastRxValid = false;
        if (burstsDone >= kBurstCount) {
            int32_t aggregate = sampleRssi[0];
            for (uint32_t i = 1; i < kBurstCount; ++i)
                if (sampleRssi[i] < aggregate)
                    aggregate = sampleRssi[i];
            aggregateRssi = aggregate;
            return RxSuccess;
        }
        return RxBurstComplete;
    }
};

struct RoundState {
    uint32_t roundsSent;
    uint32_t roundRetries;
};

enum class RoundAction {
    Wait,
    SendFirst,
    SendRetry,
    FailIncomplete,
    FailRetryExhausted,
};

inline RoundAction roundAction(const RoundState &rounds, bool requestTxValid,
                               uint64_t requestTxUS, uint64_t now, uint32_t burstsDone,
                               uint32_t burstFrames, bool lastRxValid, uint64_t lastRxUS,
                               bool *retry)
{
    if (retry)
        *retry = false;
    if (rounds.roundsSent > burstsDone) {
        if (burstFrames > 0) {
            if (!lastRxValid || now < lastRxUS || now - lastRxUS > kMaxBurstGapUS)
                return RoundAction::FailIncomplete;
            return RoundAction::Wait;
        }
        const bool timedOut = requestTxValid && now >= requestTxUS &&
            now - requestTxUS > kRoundTimeoutUS;
        if (!requestTxValid || timedOut) {
            if (rounds.roundRetries >= kMaxRoundRetries)
                return RoundAction::FailRetryExhausted;
            if (retry)
                *retry = true;
            return RoundAction::SendRetry;
        }
        return RoundAction::Wait;
    }
    if (rounds.roundsSent >= kMaxRounds)
        return RoundAction::Wait;
    return RoundAction::SendFirst;
}

inline void noteRequestSent(RoundState &rounds, bool retry)
{
    if (retry) {
        ++rounds.roundRetries;
    } else {
        ++rounds.roundsSent;
        rounds.roundRetries = 0;
    }
}

inline bool noteRequestFailed(RoundState &rounds)
{
    ++rounds.roundRetries;
    return rounds.roundRetries <= kMaxRoundRetries;
}

inline size_t buildRequest(uint32_t roundIndex, uint8_t *out, size_t capacity)
{
    static const uint8_t vendorIe[] = {
        0xdd, 0x17, 0x00, 0x17, 0xf2, 0x0b, 0x01,
        0x01, 0x08, 0x1b, 0x00, 0x00, 0x06, 0x06, 0x10, 0x00, 0x00,
        0x04, 0x06, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00
    };
    static const uint8_t ce[] = {
        0xce, 0x09, 0x00, 0xb2, 0x06, 0x00, 0x00, 0x1c, 0x34, 0x00, 0x00
    };
    if (!out || capacity < kMaxRequestLen)
        return 0;
    memset(out, 0, kMaxRequestLen);
    out[0] = 9;
    out[1] = 32;
    out[2] = 0x01;
    if (roundIndex == 0) {
        memcpy(out + 3, ce, sizeof(ce));
        memcpy(out + 3 + sizeof(ce), vendorIe, sizeof(vendorIe));
        return 3 + sizeof(ce) + sizeof(vendorIe);
    }
    memcpy(out + 3, vendorIe, sizeof(vendorIe));
    return 3 + sizeof(vendorIe);
}

} // namespace ItlHybrid
