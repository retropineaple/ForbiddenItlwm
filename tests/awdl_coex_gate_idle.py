#!/usr/bin/env python3
"""Regression test for Issue #217: AWDL send gate must stay idle when nothing is queued.

Extracts the production send-gate decision and post-loop reset from awdlCoexDataPump, the
gateHeld check from awdlAirtimeSample, and the timer cadence selection from awdlCoexTxTask
in itlwm/hal_iwx/ItlIwx.cpp, then runs them against ItlAWDL::PeerSchedule under ASan/UBSan.
"""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
src = (root / "itlwm/hal_iwx/ItlIwx.cpp").read_text()


def extract_function(sig: str) -> str:
    start = src.index(sig)
    brace = src.index("{", start)
    depth = 0
    for i in range(brace, len(src)):
        if src[i] == "{":
            depth += 1
        elif src[i] == "}":
            depth -= 1
            if depth == 0:
                return src[start : i + 1]
    raise AssertionError(f"unmatched braces in {sig}")


pump = extract_function("void ItlIwx::\nawdlCoexDataPump(struct iwx_softc *sc, unsigned budget)")
tx_task = extract_function("void ItlIwx::\nawdlCoexTxTask(void *arg)")
airtime = extract_function("void ItlIwx::\nawdlAirtimeSample(struct iwx_softc *sc)")

gate_start = pump.index("    bool gateClosed = false;")
gate_end = pump.index("    if (!awdlCoexGate && awdlCoexAwHold", gate_start)
gate_block = pump[gate_start:gate_end]

post_start = pump.index("    if (!away && awdlCoexGateSinceUS && awdlCoexGateLimitUS && !itlAWDLTransmitQueued(getController())) {")
post_end = pump.index("    }", post_start) + len("    }")
post_block = pump[post_start:post_end]

timer_start = tx_task.index("        const uint64_t timerNowUS = awdlUptimeUS();")
timer_end = tx_task.index("        if (awdlCoexRtGate && running", timer_start)
timer_block = tx_task[timer_start:timer_end]

airtime_start = airtime.index("    const bool gateHeld = m == &awdlPeer ?")
airtime_end = airtime.index(";", airtime_start) + 1
airtime_gate_line = airtime[airtime_start:airtime_end]

harness = f'''
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <AWDLPeerSchedule.hpp>

struct IOEthernetController {{}};
struct PeerPauseMock {{ bool paused = false; }};
struct PeerBulkMock {{ bool active = false; }};
struct PeerSlotMock {{
    PeerPauseMock pause;
    PeerBulkMock bulk;
    uint64_t gateSinceUS = 0;
    uint64_t gateLimitUS = 0;
}};
struct iwx_softc {{
    int sc_generation = 1;
}};

struct HarnessThis {{
    IOEthernetController *controller = nullptr;
    IOEthernetController *getController() const {{ return controller; }}
}};

static constexpr uint64_t kAwdlGateAwWindowUS = 4000;
static constexpr uint64_t kAwdlGateAwakeUS = 100000;
static constexpr unsigned kAwdlCoexTxPeriodMS = 50;

static uint64_t mockNowUS = 0;
static unsigned mockQueued = 0;
static bool mockScheduleCurrent = true;
static bool mockLlwActive = false;
static bool mockRealTime = false;

static bool awdlCoexData = true;
static uint64_t awdlCoexLastDataUS = 0;
static bool awdlCoexBaPeerPauseEnabled = true;
static int awdlCoexGeneration = 1;
static bool awdlCoexGate = true;
static uint64_t awdlCoexGateSinceUS = 0;
static uint64_t awdlCoexGateLimitUS = 0;
static uint8_t awdlCoexGateKind = 0;
static uint32_t awdlCoexGateHolds = 0;
static uint32_t awdlCoexGateAwayTicks = 0;
static uint32_t awdlCoexGateDozeTicks = 0;
static uint32_t awdlCoexGateForced = 0;
static uint32_t awdlCoexRtGateBypass = 0;
static uint32_t awdlRealTimeGateOpen = 0;
static bool awdlCoexRtGate = false;
static uint64_t awdlCoexSchedPeerRxUS = 0;
static uint8_t awdlCoexSchedPeer[6] = {{0x02, 0x11, 0x22, 0x33, 0x44, 0x55}};
static ItlAWDL::PeerSchedule awdlCoexPeerSchedule;
static PeerSlotMock awdlPeer;

static uint64_t awdlUptimeUS() {{ return mockNowUS; }}
static unsigned itlAWDLTransmitQueued(IOEthernetController *) {{ return mockQueued; }}
static bool awdlCoexScheduleCurrent() {{ return mockScheduleCurrent; }}
static bool awdlCoexLlwTrafficActive(uint64_t) {{ return mockLlwActive; }}
static bool awdlRealTimePeer(const uint8_t *) {{ return mockRealTime; }}

static IOEthernetController gController;
static HarnessThis gSelf{{&gController}};
static IOEthernetController *getController() {{ return gSelf.getController(); }}

static bool runPumpGate(bool aggregate, bool away, bool schedPeerOwnSlot, unsigned queuedAfterLoop) {{
{gate_block}
    mockQueued = queuedAfterLoop;
{post_block}
    return gateClosed;
}}

static unsigned computeNextMS(iwx_softc *sc, bool running) {{
    HarnessThis *that = &gSelf;
{timer_block}
    return nextMS;
}}

static bool sampleGateHeld(uint64_t now) {{
    PeerSlotMock *m = &awdlPeer;
{airtime_gate_line}
    return gateHeld;
}}

static void resetSchedule(uint64_t anchorUS) {{
    awdlCoexPeerSchedule = ItlAWDL::PeerSchedule{{}};
    awdlCoexPeerSchedule.assumeZero = true;
    ItlAWDL::PeerSyncInfo info{{}};
    info.awPeriodTU = 16;
    info.awCounter = 0;
    info.downCounterTU = 64;  // 1 EAW = 65536 us
    // 4 entries present on ch 149 (<= kPeerDozeMaxEntries), 12 entries away on ch 6 (~786 ms > 450 ms ceiling).
    for (unsigned k = 0; k < ItlAWDL::kPeerSeqEntries; ++k)
        info.channels[k] = k < 4 ? 149 : 6;
    awdlCoexPeerSchedule.note(info, anchorUS, 149);
    assert(awdlCoexPeerSchedule.known());
    assert(awdlCoexPeerSchedule.presentEntries() == 4);
}}

static void resetState(uint64_t anchorUS) {{
    resetSchedule(anchorUS);
    mockNowUS = anchorUS;
    mockQueued = 0;
    mockScheduleCurrent = true;
    mockLlwActive = false;
    mockRealTime = false;
    awdlCoexData = true;
    awdlCoexLastDataUS = 0;
    awdlCoexBaPeerPauseEnabled = true;
    awdlCoexGeneration = 1;
    awdlCoexGate = true;
    awdlCoexGateSinceUS = 0;
    awdlCoexGateLimitUS = 0;
    awdlCoexGateKind = 0;
    awdlCoexGateHolds = 0;
    awdlCoexGateAwayTicks = 0;
    awdlCoexGateDozeTicks = 0;
    awdlCoexGateForced = 0;
    awdlCoexRtGateBypass = 0;
    awdlRealTimeGateOpen = 0;
    awdlCoexRtGate = false;
    awdlCoexSchedPeerRxUS = 0;
    awdlPeer = PeerSlotMock{{}};
}}

int main() {{
    using Gate = ItlAWDL::PeerSchedule::SendGate;
    iwx_softc sc{{1}};
    const uint64_t anchor = 10000000ULL;
    resetState(anchor);
    const uint64_t eaw = awdlCoexPeerSchedule.eawUS;
    assert(eaw == 65536ULL);

    // Locate concrete Open, Doze, and Away timestamps using the real PeerSchedule.
    uint64_t tOpen = 0, tDoze = 0, tAway = 0;
    for (uint64_t dt = 0; dt < 16 * eaw; dt += 1000) {{
        const uint64_t t = anchor + dt;
        const auto gDoze = awdlCoexPeerSchedule.sendGate(t, true, kAwdlGateAwWindowUS);
        const auto gAwake = awdlCoexPeerSchedule.sendGate(t, false, kAwdlGateAwWindowUS);
        if (!tOpen && gDoze == Gate::Open) tOpen = t;
        if (!tDoze && gDoze == Gate::Doze && gAwake == Gate::Open) tDoze = t;
        if (!tAway && gAwake == Gate::Away &&
            awdlCoexPeerSchedule.pauseLimitUS(t) == ItlAWDL::kPeerPauseCeilingUS &&
            awdlCoexPeerSchedule.sendGate(t + ItlAWDL::kPeerPauseCeilingUS + 20000ULL, false, kAwdlGateAwWindowUS) == Gate::Away)
            tAway = t;
    }}
    assert(tOpen && tDoze && tAway);

    // 1. Issue #217 core case: idle (queued == 0) while a nearby peer is Away -> no hold, no counters, 20 ms timer.
    resetState(anchor);
    for (unsigned tick = 0; tick < 50; ++tick) {{
        mockNowUS = tAway + tick * 2000ULL;
        mockQueued = 0;
        const bool closed = runPumpGate(false, false, false, 0);
        assert(!closed);
        assert(awdlCoexGateSinceUS == 0 && awdlCoexGateKind == 0 && awdlCoexGateLimitUS == 0);
        assert(awdlCoexGateHolds == 0 && awdlCoexGateAwayTicks == 0 && awdlCoexGateDozeTicks == 0);
        assert(awdlCoexGateForced == 0);
        assert(!sampleGateHeld(mockNowUS));
        assert(computeNextMS(&sc, true) == 20);
    }}

    // 2. Idle while a nearby quiet peer is Dozing -> no hold, no counters, 20 ms timer.
    resetState(anchor);
    mockNowUS = tDoze;
    mockQueued = 0;
    assert(!runPumpGate(false, false, false, 0));
    assert(awdlCoexGateSinceUS == 0 && awdlCoexGateLimitUS == 0 && awdlCoexGateHolds == 0);
    assert(awdlCoexGateDozeTicks == 0 && !sampleGateHeld(mockNowUS));
    assert(computeNextMS(&sc, true) == 20);

    // 3. Queued frames + peer Away -> gate closes, tracks hold, and arms the 1 ms timer while frames wait.
    resetState(anchor);
    mockNowUS = tAway;
    mockQueued = 2;
    assert(runPumpGate(false, false, false, 2));
    assert(awdlCoexGateSinceUS == tAway);
    assert(awdlCoexGateKind == uint8_t(Gate::Away));
    assert(awdlCoexGateLimitUS == ItlAWDL::kPeerPauseCeilingUS);
    assert(awdlCoexGateHolds == 1 && awdlCoexGateAwayTicks == 1);
    assert(sampleGateHeld(mockNowUS));
    assert(computeNextMS(&sc, true) == 1);

    mockNowUS = tAway + 10000ULL;
    assert(runPumpGate(false, false, false, 2));
    assert(awdlCoexGateHolds == 1 && awdlCoexGateAwayTicks == 2);
    assert(computeNextMS(&sc, true) == 1);

    // 4. Queued frames + quiet peer Dozing -> gate closes until next AW start and arms the 1 ms timer.
    resetState(anchor);
    mockNowUS = tDoze;
    mockQueued = 1;
    assert(runPumpGate(false, false, false, 1));
    assert(awdlCoexGateSinceUS == tDoze);
    assert(awdlCoexGateKind == uint8_t(Gate::Doze));
    assert(awdlCoexGateLimitUS == awdlCoexPeerSchedule.awUS() + 2000);
    assert(awdlCoexGateHolds == 1 && awdlCoexGateDozeTicks == 1);
    assert(sampleGateHeld(mockNowUS));
    assert(computeNextMS(&sc, true) == 1);

    // 5. Past the 450 ms ceiling while still Away and frames remain queued:
    //    gate forces open (awdlCoexGateLimitUS = 0), keeps awdlCoexGateSinceUS to prevent re-holding until Open,
    //    and MUST NOT keep the 1 ms timer running.
    resetState(anchor);
    mockNowUS = tAway;
    mockQueued = 3;
    assert(runPumpGate(false, false, false, 3));
    assert(computeNextMS(&sc, true) == 1);

    mockNowUS = tAway + awdlCoexGateLimitUS;
    assert(!runPumpGate(false, false, false, 1));
    assert(awdlCoexGateForced == 1);
    assert(awdlCoexGateLimitUS == 0);
    assert(awdlCoexGateSinceUS == tAway);
    assert(!sampleGateHeld(mockNowUS));
    assert(computeNextMS(&sc, true) == 20);  // dataActive == false
    awdlCoexLastDataUS = mockNowUS;
    assert(computeNextMS(&sc, true) == 2);   // dataActive == true -> 2 ms, not 1 ms

    // Next tick past ceiling while still Away: stays forced open without double-counting awdlCoexGateForced.
    mockNowUS += 2000ULL;
    assert(!runPumpGate(false, false, false, 1));
    assert(awdlCoexGateForced == 1 && awdlCoexGateLimitUS == 0);
    assert(computeNextMS(&sc, true) == 2);

    // 5b. After the forced open, an idle tick and the queue draining keep the marker (since set, limit 0): a frame
    //     arriving later in the same away run is sent, not held again. Idle must not spin the timer either.
    mockNowUS += 5000ULL;
    mockQueued = 0;
    assert(!runPumpGate(false, false, false, 0));
    assert(awdlCoexGateSinceUS == tAway && awdlCoexGateLimitUS == 0);
    assert(computeNextMS(&sc, true) == 2 || computeNextMS(&sc, true) == 20);
    mockNowUS += 10000ULL;
    mockQueued = 1;
    assert(!runPumpGate(false, false, false, 1));
    assert(awdlCoexGateForced == 1 && awdlCoexGateHolds == 1 && awdlCoexGateLimitUS == 0);

    // 6. Queued frame for another peer / multicast drains completely inside the pump loop:
    //    post-loop clears the gate immediately so airtime and timer do not see a stale hold.
    resetState(anchor);
    mockNowUS = tAway;
    mockQueued = 1;
    assert(runPumpGate(false, false, false, 0));  // gateClosed was true during loop, but loop drained to 0
    assert(awdlCoexGateSinceUS == 0 && awdlCoexGateKind == 0 && awdlCoexGateLimitUS == 0);
    assert(!sampleGateHeld(mockNowUS));
    assert(computeNextMS(&sc, true) == 20);

    // 7. Transition from actively held (queued > 0) to idle (queued == 0) while peer is still Away:
    //    gate clears and timer returns to 20 ms.
    resetState(anchor);
    mockNowUS = tAway;
    mockQueued = 1;
    assert(runPumpGate(false, false, false, 1));
    assert(computeNextMS(&sc, true) == 1);

    mockNowUS = tAway + 5000ULL;
    mockQueued = 0;
    assert(!runPumpGate(false, false, false, 0));
    assert(awdlCoexGateSinceUS == 0 && awdlCoexGateKind == 0 && awdlCoexGateLimitUS == 0);
    assert(!sampleGateHeld(mockNowUS));
    assert(computeNextMS(&sc, true) == 20);

    // 8. Peer returns (SendGate::Open) while frames are queued -> clears all gate fields and opens gate.
    resetState(anchor);
    mockNowUS = tAway;
    mockQueued = 2;
    assert(runPumpGate(false, false, false, 2));
    assert(awdlCoexGateSinceUS == tAway && awdlCoexGateLimitUS > 0);

    mockNowUS = tOpen + 16 * eaw;  // next cycle's Open window after tAway
    if (awdlCoexPeerSchedule.sendGate(mockNowUS, true, kAwdlGateAwWindowUS) != Gate::Open) {{
        for (uint64_t t = tAway; t < tAway + 16 * eaw; t += 1000) {{
            if (awdlCoexPeerSchedule.sendGate(t, true, kAwdlGateAwWindowUS) == Gate::Open) {{
                mockNowUS = t;
                break;
            }}
        }}
    }}
    assert(awdlCoexPeerSchedule.sendGate(mockNowUS, true, kAwdlGateAwWindowUS) == Gate::Open);
    assert(!runPumpGate(false, false, false, 2));
    assert(awdlCoexGateSinceUS == 0 && awdlCoexGateKind == 0 && awdlCoexGateLimitUS == 0);
    assert(!sampleGateHeld(mockNowUS));
    assert(computeNextMS(&sc, true) == 20);

    // 9. Second-channel visit (away == true) preserves home gate state, yet timer never spins at 1 ms when idle.
    resetState(anchor);
    mockNowUS = tAway;
    mockQueued = 1;
    assert(runPumpGate(false, false, false, 1));
    const uint64_t savedSince = awdlCoexGateSinceUS;
    const uint8_t savedKind = awdlCoexGateKind;
    const uint64_t savedLimit = awdlCoexGateLimitUS;
    assert(savedSince == tAway && savedLimit > 0);

    mockNowUS = tAway + 3000ULL;
    mockQueued = 1;
    assert(!runPumpGate(false, true, false, 1));
    assert(awdlCoexGateSinceUS == savedSince && awdlCoexGateKind == savedKind && awdlCoexGateLimitUS == savedLimit);
    assert(computeNextMS(&sc, true) == 1);  // still queued

    mockQueued = 0;
    assert(!runPumpGate(false, true, false, 0));
    assert(awdlCoexGateSinceUS == savedSince && awdlCoexGateKind == savedKind && awdlCoexGateLimitUS == savedLimit);
    assert(computeNextMS(&sc, true) == 20);  // idle during visit -> no 1 ms timer

    // 10. Early-return defense in awdlCoexTxTask: even if pump returned early leaving gate state set,
    //     queued == 0 keeps the timer at 20 ms.
    resetState(anchor);
    awdlCoexGateSinceUS = tAway;
    awdlCoexGateKind = uint8_t(Gate::Away);
    awdlCoexGateLimitUS = ItlAWDL::kPeerPauseCeilingUS;
    mockNowUS = tAway + 1000ULL;
    mockQueued = 0;
    assert(computeNextMS(&sc, true) == 20);

    // 11. -itlawdlcoexnogate and -itlawdlrtgate (no idle bypass count; queued bypass counts once).
    resetState(anchor);
    awdlCoexGate = false;
    mockNowUS = tAway;
    mockQueued = 2;
    assert(!runPumpGate(false, false, false, 2));
    assert(awdlCoexGateSinceUS == 0 && awdlCoexGateLimitUS == 0);
    assert(computeNextMS(&sc, true) == 20);

    resetState(anchor);
    awdlCoexRtGate = true;
    mockLlwActive = true;
    mockNowUS = tAway;
    mockQueued = 0;
    assert(!runPumpGate(false, false, false, 0));
    assert(awdlCoexRtGateBypass == 0);  // idle: no fake bypass
    mockQueued = 1;
    assert(!runPumpGate(false, false, false, 1));
    assert(awdlCoexRtGateBypass == 1);
    assert(awdlCoexGateSinceUS == 0 && awdlCoexGateLimitUS == 0);

    // 12. Real-time peer Doze bypass counter: untouched at idle, incremented when queued.
    resetState(anchor);
    mockRealTime = true;
    mockNowUS = tDoze;
    mockQueued = 0;
    assert(!runPumpGate(false, false, false, 0));
    assert(awdlRealTimeGateOpen == 0);
    mockQueued = 1;
    assert(!runPumpGate(false, false, false, 1));
    assert(awdlRealTimeGateOpen == 1);
    assert(awdlCoexGateSinceUS == 0 && awdlCoexGateLimitUS == 0);

    std::puts("awdl_coex_gate_idle: idle away/doze, queued holds, ceiling expiry, drain reset, visit, rtgate PASS");
    return 0;
}}
'''

with tempfile.TemporaryDirectory(prefix="forbidden-gate-idle-") as d:
    cpp = Path(d) / "test.cpp"
    exe = Path(d) / "test"
    cpp.write_text(harness)
    subprocess.run([
        "xcrun", "clang++", "-std=c++14", "-Wall", "-Wextra", "-Werror",
        "-fsanitize=address,undefined",
        "-I" + str(root / "include"), str(cpp), "-o", str(exe),
    ], check=True)
    subprocess.run([str(exe)], check=True)
