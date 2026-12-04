// Host checks for RTG share (AWDLRtgShare.hpp): which of macOS's plans move the listener onto the station's channel,
// how long a change must hold, and the widths it accepts.
#include <AWDLRtgShare.hpp>
#include <cassert>
#include <cstdio>
using namespace ItlAWDL;

int main() {
    unsigned cases = 0;
    // 2026-12-04, Continuity Camera with the iPhone on the same Wi-Fi (router 153): macOS's RealTimeGroup plan.
    const uint8_t rtg[16] = {153, 153, 149, 153, 153, 153, 153, 153, 153, 153, 149, 153, 153, 153, 153, 153};
    assert(awdlEntriesNaming(rtg, 153) == 10);
    assert(rtgSharePlan(rtg, 153));
    assert(!rtgSharePlan(rtg, 149));     // the station elsewhere: not this plan's channel
    assert(!rtgSharePlan(rtg, 0));       // not associated
    assert(!rtgSharePlan(rtg, 6));       // a station on 6: the plan doesn't name it
    cases += 5;
    // Any band: the same plan shape with the router on 2.4 GHz channel 11, or on 36.
    const uint8_t rtg11[16] = {11, 11, 149, 11, 11, 11, 11, 11, 11, 11, 149, 11, 11, 11, 11, 11};
    const uint8_t rtg36[16] = {36, 36, 149, 36, 36, 36, 36, 36, 6, 36, 149, 36, 36, 36, 36, 36};
    assert(awdlEntriesNaming(rtg11, 11) == 10 && rtgSharePlan(rtg11, 11));
    assert(awdlEntriesNaming(rtg36, 36) == 9 && rtgSharePlan(rtg36, 36));
    cases += 2;
    // Plans seen without an RTG must not move it: Infra Priority (6 of 16, 4 AWDL entries), Low Power / No Cached
    // Peers, Data + Infra (the station in macOS's Wi-Fi slots only), Idle.
    const uint8_t infraPriority[16] = {153, 153, 149, 0, 0, 0, 0, 153, 6, 153, 149, 153, 0, 0, 0, 153};
    const uint8_t lowPower[16] = {153, 0, 149, 0, 0, 0, 0, 0, 6, 0, 149, 0, 0, 0, 0, 0};
    const uint8_t dataInfra[16] = {149, 149, 149, 149, 149, 149, 153, 153, 6, 149, 149, 149, 149, 149, 153, 153};
    const uint8_t idle[16] = {153, 0, 149, 0, 0, 149, 153, 153, 6, 0, 149, 0, 0, 149, 153, 153};
    assert(awdlEntriesNaming(infraPriority, 153) == 4 && !rtgSharePlan(infraPriority, 153));
    assert(!rtgSharePlan(lowPower, 153));
    assert(awdlEntriesNaming(dataInfra, 153) == 0 && !rtgSharePlan(dataInfra, 153));
    assert(!rtgSharePlan(idle, 153));
    cases += 4;
    // The majority edge: 7 of macOS's 12 AWDL entries share, 6 (half) don't.
    uint8_t edge[16] = {36, 36, 36, 36, 36, 36, 36, 36, 36, 0, 0, 0, 0, 0, 36, 36};
    assert(awdlEntriesNaming(edge, 36) == 7 && rtgSharePlan(edge, 36));
    edge[8] = 149;
    assert(awdlEntriesNaming(edge, 36) == 6 && !rtgSharePlan(edge, 36));
    cases += 2;

    // Hold: in after 300 ms of the plan, out after 3 s without it; a flip in between starts the wait again.
    RtgShareHold h;
    const uint64_t t = 1000000000;
    assert(!h.update(true, t));
    assert(!h.update(true, t + kRtgShareEnterUS - 1));
    assert(h.update(true, t + kRtgShareEnterUS));
    assert(h.update(false, t + 1000000));
    assert(h.update(true, t + 2000000));                         // back before 3 s: the wait restarts
    assert(h.update(false, t + 2500000));
    assert(h.update(false, t + 2500000 + kRtgShareLeaveUS - 1));
    assert(!h.update(false, t + 2500000 + kRtgShareLeaveUS));
    cases += 8;
    // macOS flipping Data / Infra Priority every 0.5 s never reaches 300 ms of an RTG plan with 200 ms samples.
    RtgShareHold f;
    bool everIn = false;
    for (unsigned i = 0; i < 20; ++i)
        everIn = f.update(i % 2 == 0, t + i * 200000) || everIn;
    assert(!everIn);
    h.reset();
    assert(!h.want && !h.sinceUS);
    cases += 2;

    // Gap between transitions.
    assert(rtgShareGapOk(0, t));
    assert(!rtgShareGapOk(t, t + kRtgShareGapUS - 1));
    assert(rtgShareGapOk(t, t + kRtgShareGapUS));
    cases += 3;
    // Widths: every station width shares. 20 (with and without HT) and 40 use the primary 20 MHz; 80, 80+80 and 160
    // the primary 80 MHz. An unknown width doesn't share.
    assert(rtgShareWidthMHz(0) == 20 && rtgShareWidthMHz(1) == 20 && rtgShareWidthMHz(2) == 20);
    assert(rtgShareWidthMHz(3) == 80 && rtgShareWidthMHz(4) == 80 && rtgShareWidthMHz(5) == 80);
    assert(!rtgShareWidthMHz(6));
    cases += 3;
    // The primary 80 MHz block of any 5 GHz channel.
    assert(rtgShare80BlockFirst(36) == 36 && rtgShare80BlockFirst(48) == 36 && rtgShare80BlockFirst(52) == 52);
    assert(rtgShare80BlockFirst(64) == 52 && rtgShare80BlockFirst(100) == 100 && rtgShare80BlockFirst(112) == 100);
    assert(rtgShare80BlockFirst(116) == 116 && rtgShare80BlockFirst(132) == 132 && rtgShare80BlockFirst(144) == 132);
    assert(rtgShare80BlockFirst(149) == 149 && rtgShare80BlockFirst(161) == 149 && rtgShare80BlockFirst(165) == 165);
    assert(rtgShare80BlockFirst(177) == 165);
    assert(!rtgShare80BlockFirst(0) && !rtgShare80BlockFirst(6) && !rtgShare80BlockFirst(38) &&
           !rtgShare80BlockFirst(68) && !rtgShare80BlockFirst(96) && !rtgShare80BlockFirst(150) &&
           !rtgShare80BlockFirst(181));
    cases += 6;

    printf("awdl_rtg_share: %u cases passed\n", cases);
    return 0;
}
