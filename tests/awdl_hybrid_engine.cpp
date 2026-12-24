// Host checks for the pure hybrid Auto Unlock engine: response layouts, CCMP
// PN/dialog checks, timing, burst aggregation, retries, request building and
// plan-majority counting. No firmware or radio.
#include <AWDLHybridEngine.hpp>
#include <AWDLPlanMajority.hpp>
#include <ItlSeqlock.hpp>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>

using namespace ItlHybrid;

static void append(std::vector<uint8_t> &v, const std::vector<uint8_t> &bytes)
{
    v.insert(v.end(), bytes.begin(), bytes.end());
}
static void appendTlv(std::vector<uint8_t> &v, uint8_t tag, const std::vector<uint8_t> &value)
{
    v.push_back(tag);
    v.push_back(uint8_t(value.size()));
    append(v, value);
}
static void appendVendor(std::vector<uint8_t> &v, const std::vector<uint8_t> &nested)
{
    v.push_back(0xdd);
    v.push_back(uint8_t(5 + nested.size()));
    const uint8_t id[5] = {0x00, 0x17, 0xf2, 0x0b, 0x01};
    append(v, std::vector<uint8_t>(id, id + 5));
    append(v, nested);
}
static std::vector<uint8_t> header(uint8_t dialog, uint8_t followup)
{
    std::vector<uint8_t> v(20, 0);
    v[0] = 9;
    v[1] = 33;
    v[2] = dialog;
    v[3] = followup;
    return v;
}
static std::vector<uint8_t> response0(uint8_t dialog)
{
    std::vector<uint8_t> v = header(dialog, 0);
    const uint8_t ce[11] = {0xce, 0x09, 0x00, 0xb2, 0x06, 0x00, 0x00, 0x1c, 0x34, 0x00, 0x00};
    append(v, std::vector<uint8_t>(ce, ce + sizeof(ce)));
    std::vector<uint8_t> nested;
    appendTlv(nested, 3, std::vector<uint8_t>(0x84, 0x5a));
    appendTlv(nested, 2, std::vector<uint8_t>(14, 0x11));
    appendVendor(v, nested);
    assert(v.size() == 188);
    return v;
}
static std::vector<uint8_t> response1(uint8_t dialog, uint8_t followup)
{
    std::vector<uint8_t> v = header(dialog, followup);
    std::vector<uint8_t> nested;
    appendTlv(nested, 2, std::vector<uint8_t>(6, 0x22));
    appendTlv(nested, 3, std::vector<uint8_t>(0x84, 0x33));
    appendVendor(v, nested);
    assert(v.size() == 169);
    return v;
}
static std::vector<uint8_t> response2(uint8_t dialog, uint8_t followup, uint32_t elapsed)
{
    std::vector<uint8_t> v = header(dialog, followup);
    std::vector<uint8_t> first;
    appendTlv(first, 2, std::vector<uint8_t>(6, 0x44));
    appendVendor(v, first);
    assert(v.size() == 35);
    std::vector<uint8_t> value(0x4d, 0);
    value[0] = 1;
    value[4] = 0x47;
    value[12] = uint8_t(elapsed);
    value[13] = uint8_t(elapsed >> 8);
    std::vector<uint8_t> second;
    appendTlv(second, 7, value);
    appendVendor(v, second);
    assert(v.size() == 121);
    return v;
}
static bool parse(const std::vector<uint8_t> &v, uint32_t kind, ResponseInfo *info = nullptr)
{
    ResponseInfo local;
    return parseResponse(v.data(), v.size(), kind, info ? info : &local);
}

int main()
{
    // Channel normalization accepts both bands and falls back to the 2.4 GHz default.
    assert(normalizeChannel(1) == 1 && normalizeChannel(6) == 6 && normalizeChannel(14) == 14);
    assert(normalizeChannel(36) == 36 && normalizeChannel(149) == 149 && normalizeChannel(177) == 177);
    assert(normalizeChannel(0) == kDefaultChannel && normalizeChannel(15) == kDefaultChannel);
    assert(normalizeChannel(200) == kDefaultChannel);

    // Response layouts, bounds and fields.
    ResponseInfo info;
    {
        const auto v = response0(0x42);
        assert(parse(v, 0, &info) && info.dialog == 0x42 && info.followup == 0 && !info.hasElapsed);
        auto bad = v; bad[0] = 8; assert(!parse(bad, 0));
        bad = v; bad[1] = 32; assert(!parse(bad, 0));
        bad = v; bad.pop_back(); assert(!parse(bad, 0));
        bad = v; bad[35] = 0x18; assert(!parse(bad, 0));             // wrong vendor OUI
        bad = v; bad[20] = 0xcf; assert(!parse(bad, 0));
        bad = v; bad[172] = 9; assert(!parse(bad, 0));              // unknown TLV tag
        bad = v; bad[20 + 11 + 2 + 5] = 2;                           // missing required kind
        assert(!parse(bad, 0));
    }
    {
        const auto v = response1(0x43, 0x42);
        assert(parse(v, 1, &info) && info.dialog == 0x43 && info.followup == 0x42);
        auto bad = v; bad.resize(168); assert(!parse(bad, 1));
        bad = v; bad[20] = 0x00; assert(!parse(bad, 1));
    }
    {
        const auto v = response2(0x44, 0x43, 5000);
        assert(parse(v, 2, &info) && info.hasElapsed && info.elapsedUS == 5000);
        auto bad = v; bad.resize(120); assert(!parse(bad, 2));
        bad = response2(0x44, 0x43, 0); assert(!parse(bad, 2));
        bad = response2(0x44, 0x43, 5000); bad[35 + 2 + 2 + 4] = 0x48; assert(!parse(bad, 2));
    }
    assert(!parseResponse(nullptr, 0, 0, &info));
    assert(!parse(response0(1), 3));

    // CCMP PN extraction.
    uint8_t frame[64] = {};
    uint64_t pn = 0;
    frame[24] = 0x11; frame[25] = 0x22; frame[28] = 0x33; frame[29] = 0x44; frame[30] = 0x05; frame[31] = 0x06;
    frame[26] = 0; frame[27] = 0x20;
    assert(ccmpPn(frame, sizeof(frame), &pn) && pn == 0x060544332211ULL);
    frame[27] = 0x21; assert(!ccmpPn(frame, sizeof(frame), &pn));
    frame[27] = 0x20; memset(frame + 24, 0, 8); assert(!ccmpPn(frame, sizeof(frame), &pn));

    // Timing and median.
    assert(timingConsistent(5000, true, 1000, 6000));
    assert(timingConsistent(21569, true, 1000, 1000 + 92765));
    assert(!timingConsistent(5000, false, 1000, 6000));
    assert(!timingConsistent(5000, true, 6000, 5000));
    assert(!timingConsistent(0, true, 1000, 2000));
    assert(!timingConsistent(100000, true, 1000, 2000));
    assert(timingConsistent(51000, true, 1000, 2000));
    assert(median3(1, 2, 3) == 2 && median3(3, 1, 2) == 2 && median3(-5, -1, -3) == -3);

    // Burst state machine: four complete bursts, sequential dialogs/PNs, medians and aggregate RSSI.
    {
        BurstTracker t;
        t.reset();
        const int32_t burstRssi[4][3] = {
            {-50, -52, -48}, {-60, -62, -58}, {-40, -42, -38}, {-70, -72, -68}
        };
        uint64_t rxUS = 100000;
        uint64_t requestUS = 95000;
        uint64_t pnValue = 1;
        for (unsigned burst = 0; burst < 4; ++burst) {
            const uint8_t d = uint8_t(10 + burst * 3);
            for (unsigned kind = 0; kind < 3; ++kind) {
                std::vector<uint8_t> body = kind == 0 ? response0(d) :
                    kind == 1 ? response1(uint8_t(d + 1), d) : response2(uint8_t(d + 2), uint8_t(d + 1), 8000);
                ResponseInfo parsed;
                assert(parse(body, kind, &parsed));
                const RxOutcome out = t.note(parsed, pnValue++, 6, burstRssi[burst][kind], 20, rxUS,
                                             true, requestUS);
                if (kind < 2)
                    assert(out == RxAccepted);
                else if (burst < 3)
                    assert(out == RxBurstComplete);
                else
                    assert(out == RxSuccess);
                rxUS += 2000;
            }
            requestUS = rxUS + 1000;
            rxUS += 5000;
        }
        assert(t.frameCount == 12 && t.burstsDone == 4 && t.sampleCount == 4);
        assert(t.sampleRssi[0] == -50 && t.sampleRssi[1] == -60 &&
               t.sampleRssi[2] == -40 && t.sampleRssi[3] == -70);
        assert(t.aggregateRssi == -70 && t.sampleSnr[0] == 20 && t.sampleChannel[0] == 6);
        assert(t.note(info, 99, 6, -50, 20, rxUS, true, requestUS) == RxIgnored);
    }
    // Replay PN, wrong dialog, missing elapsed and late response are ignored/fail as expected.
    {
        BurstTracker t; t.reset();
        ResponseInfo parsed;
        auto b0 = response0(5); assert(parse(b0, 0, &parsed));
        assert(t.note(parsed, 1, 6, -50, 20, 100000, true, 90000) == RxAccepted);
        assert(t.note(parsed, 1, 6, -50, 20, 101000, true, 90000) == RxIgnored);   // replay
        assert(t.note(parsed, 2, 6, -50, 20, 300001, true, 90000) == RxIgnored);   // first response too late
        auto b1 = response1(6, 5); assert(parse(b1, 1, &parsed));
        assert(t.note(parsed, 2, 6, -50, 20, 301000, true, 90000) == RxIgnored);   // gap too long
        t.reset();
        assert(parse(b0, 0, &parsed));
        assert(t.note(parsed, 1, 6, -50, 20, 100000, true, 90000) == RxAccepted);
        auto bad1 = response1(7, 6); assert(parse(bad1, 1, &parsed));
        assert(t.note(parsed, 2, 6, -50, 20, 105000, true, 90000) == RxIgnored);   // wrong dialog
        auto b1good = response1(6, 5); assert(parse(b1good, 1, &parsed));
        assert(t.note(parsed, 2, 6, -50, 20, 105000, true, 90000) == RxAccepted);
        auto bad2 = response2(7, 6, 60000); assert(parse(bad2, 2, &parsed));
        assert(t.note(parsed, 3, 6, -50, 20, 155000, true, 150000) == RxTimingFailed);
        t.reset();
        assert(parse(b0, 0, &parsed));
        assert(t.note(parsed, 1, 6, -50, 20, 100000, true, 90000) == RxAccepted);
        assert(parse(b1good, 1, &parsed));
        assert(t.note(parsed, 2, 6, -50, 20, 105000, true, 90000) == RxAccepted);
        auto delayed2 = response2(7, 6, 21569); assert(parse(delayed2, 2, &parsed));
        assert(t.note(parsed, 3, 6, -50, 20, 200000, true, 90000) == RxBurstComplete);
    }
    // Retry state machine: bounded timeouts and failed submissions.
    {
        RoundState r = {0, 0};
        bool retry = false;
        assert(roundAction(r, false, 0, 1000, 0, 0, false, 0, &retry) == RoundAction::SendFirst);
        noteRequestSent(r, false);
        assert(r.roundsSent == 1 && r.roundRetries == 0);
        assert(roundAction(r, true, 1000, 62000, 0, 0, false, 0, &retry) == RoundAction::SendRetry && retry);
        noteRequestSent(r, true);
        assert(r.roundRetries == 1);
        assert(roundAction(r, true, 1000, 62000, 0, 0, false, 0, &retry) == RoundAction::SendRetry && retry);
        noteRequestSent(r, true);
        assert(r.roundRetries == 2);
        assert(roundAction(r, true, 1000, 62000, 0, 0, false, 0, &retry) == RoundAction::FailRetryExhausted);
        RoundState f = {0, 0};
        assert(noteRequestFailed(f) && f.roundRetries == 1);
        assert(noteRequestFailed(f) && f.roundRetries == 2);
        assert(!noteRequestFailed(f));
        RoundState inc = {1, 0};
        assert(roundAction(inc, true, 1000, 105000, 0, 1, true, 42000, &retry) == RoundAction::Wait);
        assert(roundAction(inc, true, 1000, 143000, 0, 1, true, 42000, &retry) == RoundAction::FailIncomplete);
        RoundState done = {4, 0};
        assert(roundAction(done, false, 0, 1000, 4, 0, false, 0, &retry) == RoundAction::Wait);
    }
    // Request frames.
    {
        uint8_t body[kMaxRequestLen] = {};
        const size_t first = buildRequest(0, body, sizeof(body));
        assert(first == 39 && body[0] == 9 && body[1] == 32 && body[2] == 1);
        const size_t next = buildRequest(1, body, sizeof(body));
        assert(next == 28 && body[0] == 9 && body[1] == 32 && body[2] == 1);
        assert(buildRequest(0, body, sizeof(body) - 1) == 0);
        assert(buildRequest(0, nullptr, sizeof(body)) == 0);
    }
    // AWDL plan-majority counting (both bands).
    {
        const uint8_t plan24[16] = {6, 6, 6, 6, 6, 6, 6, 6, 1, 6, 6, 6, 6, 6, 6, 6};
        const ItlAWDL::PlanMajority m24 = ItlAWDL::planMajority(plan24, 1, 14);
        assert(m24.channel == 6 && m24.count == 11 && m24.slots == 12);
        const uint8_t plan5[16] = {149, 149, 149, 149, 44, 44, 44, 44, 149, 149, 149, 149, 0, 0, 0, 0};
        const ItlAWDL::PlanMajority m5 = ItlAWDL::planMajority(plan5, 36, 177);
        assert(m5.channel == 149 && m5.count == 8 && m5.slots == 12);
    }
    // Seqlock snapshot helper.
    {
        struct Snapshot { uint32_t a; uint32_t b; } value = {1, 2}, out = {0, 0};
        volatile uint32_t seq = 0;
        ItlSeqlock::write(seq, value, [](Snapshot &v) { v.a = 7; v.b = 9; });
        assert(ItlSeqlock::read(seq, value, &out) && out.a == 7 && out.b == 9);
        assert(seq == 2);
    }
    puts("AWDL hybrid engine: parser, PN, bursts, retries and plan majority OK");
}
