#pragma once
#include <stdint.h>
namespace ItlAWDL {
// Continuity Camera and Sidecar run as a real-time group (RTG). With the peer on the Mac's Wi-Fi network, macOS's
// RealTimeGroup plan puts AWDL on the router's channel: 2026-12-04, router on 153, plan
// "153 153 149 153 153 153 153 153 153 153 149 153 153 153 153 153" ("AWDL ON:[infra(153) 84%] ... RealTimeGroup",
// "Preferred Channel List (1): 153"). A Broadcom Mac then runs AWDL on the router's channel and width
// (buildAWDLChanSequence keeps the router's chanspec). The listener here stayed on 149 and ran entries 2 and 10
// only, so the iPhone squeezed an 11.5 Mbit/s stream into 2 of 16 entries and lost about 44% of it.
// While such a plan holds, the listener (and the scheduler's handle) join the station's binding on its PHY context:
// one channel for both MACs, no time-sharing, no session protection taking the station's airtime (option C, 12-03).

// macOS's AWDL entries are those outside 6, 7, 14 and 15 (its Wi-Fi slots). Infra Priority and Data + Infra plans
// put the station's channel in at most 4 of these 12 (e.g. "153 153 149 0 0 0 0 153 6 153 149 153 0 0 0 153");
// the RTG plan above puts it in 10.
constexpr unsigned kRtgShareMinEntries = 8;
// The plan must hold this long before the listener moves over (macOS can flip Data / Infra Priority every 0.5 s),
// and be gone this long before it moves back. Transitions are at least kRtgShareGapUS apart, except a safety
// move back (the station's channel or width changed under the shared listener).
constexpr uint64_t kRtgShareEnterUS = 300000, kRtgShareLeaveUS = 3000000, kRtgShareGapUS = 2000000;

inline unsigned awdlEntriesNaming(const uint8_t (&plan)[16], unsigned channel)
{
    unsigned n = 0;
    for (unsigned i = 0; i < 16; ++i)
        n += (i & 7) < 6 && channel && plan[i] == channel;
    return n;
}

// Whether macOS's plan is an RTG plan on the station's 5 GHz channel.
inline bool rtgSharePlan(const uint8_t (&plan)[16], unsigned station)
{
    return station >= 36 && station <= 177 && awdlEntriesNaming(plan, station) >= kRtgShareMinEntries;
}

// Why the listener isn't shared (ITLAWDLCoexRtgShare "why").
enum : uint32_t {
    kRtgWhyOff = 0x1,        // -itlawdlnortgshare, or the listener isn't on its own context (-itlawdlcoexmulti)
    kRtgWhyPlan = 0x2,       // no plan, or not an RTG plan on the station's channel
    kRtgWhyStation = 0x4,    // not associated, or the station isn't on 5 GHz
    kRtgWhyWidth = 0x8,      // the station's width isn't 20 or 80 MHz (the widths the listener's code handles)
    kRtgWhyUnusable = 0x10,  // the firmware's map doesn't let the listener start on the station's channel
    kRtgWhyBusy = 0x20,      // a move, a second-channel visit or a session is in the way (tried again next tick)
};

// The held decision: a change of the condition counts only once it has lasted kRtgShareEnterUS (to share) or
// kRtgShareLeaveUS (to go back).
struct RtgShareHold {
    bool want = false;
    uint64_t sinceUS = 0;
    bool update(bool condition, uint64_t nowUS)
    {
        if (condition == want) {
            sinceUS = 0;
            return want;
        }
        if (!sinceUS)
            sinceUS = nowUS ? nowUS : 1;
        if (nowUS - sinceUS >= (condition ? kRtgShareEnterUS : kRtgShareLeaveUS)) {
            want = condition;
            sinceUS = 0;
        }
        return want;
    }
    void reset()
    {
        want = false;
        sinceUS = 0;
    }
};

inline bool rtgShareGapOk(uint64_t lastUS, uint64_t nowUS)
{
    return !lastUS || nowUS - lastUS >= kRtgShareGapUS;
}

// The station's width in MHz as the listener's state keeps it (20 or 80), or 0 when the listener can't share it.
// chw is net80211's IEEE80211_CHAN_WIDTH_* value: 0 20 MHz no HT, 1 20 MHz, 2 40, 3 80, 4 80+80, 5 160.
inline int rtgShareWidthMHz(unsigned chw)
{
    return chw <= 1 ? 20 : chw == 3 ? 80 : 0;
}
}
