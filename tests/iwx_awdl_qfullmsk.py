#!/usr/bin/env python3
"""Regression test: AWDL TX queues must not set qfullmsk or drive station oactive.

Extracts the production high-water mark check from iwx_tx and the iwx_clear_oactive call
guards from iwx_rx_tx_ba_notif and iwx_rx_tx_cmd in itlwm/hal_iwx/ItlIwx.cpp, plus
iwx_clear_oactive itself, and verifies isolation under ASan/UBSan.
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


tx_fn = extract_function("int ItlIwx::\niwx_tx(struct iwx_softc *sc, mbuf_t m,")
ba_fn = extract_function("void ItlIwx::\niwx_rx_tx_ba_notif(struct iwx_softc *sc,")
cmd_fn = extract_function("void ItlIwx::\niwx_rx_tx_cmd(struct iwx_softc *sc,")
clear_fn = extract_function("void ItlIwx::\niwx_clear_oactive(struct iwx_softc *sc,")

# Extract the hi_mark / qfullmsk block from iwx_tx.
tx_start = tx_fn.index("    /* Mark TX ring as full")
tx_end = tx_fn.index("#ifdef AIRPORT_WCL", tx_start)
tx_mark_block = tx_fn[tx_start:tx_end]

# Extract the iwx_clear_oactive call guard from iwx_rx_tx_ba_notif.
ba_marker = "        if (!awdlBaQueue && !coexQueue)\n            iwx_clear_oactive(sc, ring);"
assert ba_marker in ba_fn, "missing AWDL guard before iwx_clear_oactive in iwx_rx_tx_ba_notif"

# Extract the iwx_clear_oactive call guard from iwx_rx_tx_cmd.
cmd_marker = "        if (!coexQueue && !monBaQueue && !monQueue && !peerAggQueue)\n            iwx_clear_oactive(sc, ring);"
assert cmd_marker in cmd_fn, "missing AWDL guard before iwx_clear_oactive in iwx_rx_tx_cmd"

# Extract iwx_clear_oactive body (strip class prefix).
clear_body = clear_fn.replace("void ItlIwx::\n", "static void\n", 1)

harness = f'''
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>

struct QFullMask {{
    uint64_t bits = 0;
    void set(int q) {{ bits |= (1ULL << q); }}
    void clear(int q) {{ bits &= ~(1ULL << q); }}
    bool test(int q) const {{ return (bits & (1ULL << q)) != 0; }}
    bool empty() const {{ return bits == 0; }}
    void reset() {{ bits = 0; }}
}};

struct iwx_tx_ring {{
    int qid = 0;
    unsigned queued = 0;
    unsigned hi_mark = 0;
    unsigned low_mark = 0;
}};

struct IfQueue {{
    bool oactive = false;
}};

struct _ifnet {{
    IfQueue if_snd;
    void (*if_start)(struct _ifnet *) = nullptr;
}};

struct ieee80211com {{
    _ifnet ic_if;
}};

struct iwx_softc {{
    ieee80211com sc_ic;
    QFullMask qfullmsk;
}};

struct StationTxMock {{
    uint32_t queueFull = 0;
}} stationTx;

static bool ifq_is_oactive(const IfQueue *q) {{ return q->oactive; }}
static void ifq_clr_oactive(IfQueue *q) {{ q->oactive = false; }}
static unsigned startCalls = 0;
static void mockStart(_ifnet *) {{ ++startCalls; }}

{clear_body}

static void runTxHighWater(iwx_softc *sc, iwx_tx_ring *ring, int monitorQueue) {{
{tx_mark_block}
}}

static void runBaClear(iwx_softc *sc, iwx_tx_ring *ring, bool awdlBaQueue, bool coexQueue) {{
{ba_marker}
}}

static void runCmdClear(iwx_softc *sc, iwx_tx_ring *ring, bool coexQueue, bool monBaQueue, bool monQueue,
                        bool peerAggQueue) {{
{cmd_marker}
}}

int main() {{
    iwx_softc sc{{}};
    sc.sc_ic.ic_if.if_start = mockStart;

    // 1. AWDL TX ring crossing hi_mark must NOT set qfullmsk or stationTx.queueFull.
    iwx_tx_ring awdlRing{{12, 224, 224, 192}};
    runTxHighWater(&sc, &awdlRing, 12);
    assert(awdlRing.queued == 225);
    assert(sc.qfullmsk.empty());
    assert(stationTx.queueFull == 0);

    // 2. Station TX ring (monitorQueue < 0) crossing hi_mark sets qfullmsk and stationTx.queueFull.
    iwx_tx_ring staRing{{4, 224, 224, 192}};
    runTxHighWater(&sc, &staRing, -1);
    assert(staRing.queued == 225);
    assert(sc.qfullmsk.test(4));
    assert(stationTx.queueFull == 1);

    // 3. AWDL BA/single completions must NOT clear station oactive (e.g. while MLD key is pending).
    sc.qfullmsk.reset();
    sc.sc_ic.ic_if.if_snd.oactive = true;
    awdlRing.queued = 0;
    startCalls = 0;
    runBaClear(&sc, &awdlRing, true, false);
    runBaClear(&sc, &awdlRing, false, true);
    runCmdClear(&sc, &awdlRing, true, false, false, false);
    runCmdClear(&sc, &awdlRing, false, true, false, false);
    runCmdClear(&sc, &awdlRing, false, false, true, false);
    runCmdClear(&sc, &awdlRing, false, false, false, true);
    assert(sc.sc_ic.ic_if.if_snd.oactive);
    assert(startCalls == 0);

    // 4. Station BA completion below low_mark clears qfullmsk, clears oactive, and restarts if_start.
    sc.qfullmsk.set(4);
    sc.sc_ic.ic_if.if_snd.oactive = true;
    staRing.queued = 191;
    startCalls = 0;
    runBaClear(&sc, &staRing, false, false);
    assert(sc.qfullmsk.empty());
    assert(!sc.sc_ic.ic_if.if_snd.oactive);
    assert(startCalls == 1);

    // 5. Station single-frame completion below low_mark does the same.
    sc.qfullmsk.set(4);
    sc.sc_ic.ic_if.if_snd.oactive = true;
    staRing.queued = 10;
    startCalls = 0;
    runCmdClear(&sc, &staRing, false, false, false, false);
    assert(sc.qfullmsk.empty());
    assert(!sc.sc_ic.ic_if.if_snd.oactive);
    assert(startCalls == 1);

    // 6. Station completion while another station queue is still full keeps oactive set.
    sc.qfullmsk.set(4);
    sc.qfullmsk.set(5);
    sc.sc_ic.ic_if.if_snd.oactive = true;
    staRing.queued = 10;
    startCalls = 0;
    runCmdClear(&sc, &staRing, false, false, false, false);
    assert(!sc.qfullmsk.test(4) && sc.qfullmsk.test(5));
    assert(sc.sc_ic.ic_if.if_snd.oactive);
    assert(startCalls == 0);

    std::puts("iwx_awdl_qfullmsk: AWDL/station qfullmsk and oactive isolation PASS");
    return 0;
}}
'''

with tempfile.TemporaryDirectory(prefix="forbidden-qfullmsk-") as d:
    cpp = Path(d) / "test.cpp"
    exe = Path(d) / "test"
    cpp.write_text(harness)
    subprocess.run([
        "xcrun", "clang++", "-std=c++14", "-Wall", "-Wextra", "-Werror",
        "-fsanitize=address,undefined", str(cpp), "-o", str(exe),
    ], check=True)
    subprocess.run([str(exe)], check=True)
