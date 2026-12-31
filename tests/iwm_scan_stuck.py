#!/usr/bin/env python3
"""Run iwm's own scan functions against a firmware that never reports the end of a scan (#170)."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
scan = (root / "itlwm/hal_iwm/scan.cpp").read_text()
mac = (root / "itlwm/hal_iwm/mac80211.cpp").read_text()


def extract(source, marker):
    start = source.index(marker)
    depth = 0
    for i in range(source.index("{", start), len(source)):
        depth += {"{": 1, "}": -1}.get(source[i], 0)
        if source[i] == "}" and depth == 0:
            return source[start:i + 1]
    raise RuntimeError(f"unclosed function {marker}")


functions = [extract(scan, f"int ItlIwm::\n{name}(") for name in
             ("iwm_scan", "iwm_bgscan", "iwm_umac_scan_abort", "iwm_lmac_scan_abort", "iwm_scan_abort")]
functions += [extract(mac, f"void ItlIwm::\n{name}(") for name in
              ("iwm_endscan", "iwm_scan_task", "iwm_scan_publish", "iwm_watchdog")]
stop = extract(mac, "void ItlIwm::\niwm_stop(")
assert "iwm_del_task(sc, sc->sc_nswq, &sc->scan_task);" in stop and "sc->sc_scan_watch.reset();" in stop

harness = r"""
#include <ScanWatch.hpp>
#include <assert.h>
#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string>
#define XYLog(...) do {} while (0)
#define DEVNAME(sc) "iwm0"
#define container_of(p, type, member) ((type *)((char *)(p) - offsetof(type, member)))
#define nitems(a) (sizeof(a) / sizeof((a)[0]))
#define isset(a, bit) ((a) & (1U << (bit)))
#define IWM_UCODE_TLV_CAPA_UMAC_SCAN 0
#define IWM_FLAG_SCANNING 0x04
#define IWM_FLAG_SHUTDOWN 0x100
#define IWM_FLAG_BGSCAN 0x200
#define IWM_CAN_ABORT_STATUS 1
#define IWM_LONG_GROUP 1
#define IWM_SCAN_ABORT_UMAC 0xe
#define IWM_SCAN_OFFLOAD_ABORT_CMD 0x52
#define IWM_WIDE_ID(g, c) (((g) << 8) | (c))
#define IEEE80211_F_BGSCAN 1
#define IEEE80211_F_ASCAN 2
#define IEEE80211_F_DISABLE_BG_AUTO_CONNECT 4
#define IEEE80211_MODE_AUTO 0
#define IFM_AUTO 0
#define IFM_MODE(x) 0
#define IFF_DEBUG 1
#define LINK_STATE_DOWN 0
enum ieee80211_state { IEEE80211_S_INIT, IEEE80211_S_SCAN, IEEE80211_S_AUTH, IEEE80211_S_ASSOC, IEEE80211_S_RUN };
static const char *ieee80211_state_name[] = {"", "", "", "", ""};
static int splnet() { return 0; }
static void splx(int) {}
struct task { int queued = 0; };
static int systqValue;
static int *systq = &systqValue;
static void task_add(int *, task *t) { ++t->queued; }
struct NetStat { int outputErrors; };
struct _ifnet { void *if_softc; int if_timer, if_flags; const char *if_xname; NetStat *netStat; };
struct ieee80211_node {};
struct ifmedia_entry { int ifm_media; };
struct ieee80211com {
    _ifnet ic_if;
    int ic_flags; ieee80211_state ic_state;
    ieee80211_node *ic_bss;
    struct { ifmedia_entry *ifm_cur; } ic_media;
    int (*ic_newstate)(ieee80211com *, ieee80211_state, int);
    bool ic_wcl_scan_in_progress;
    bool ic_awdl_data_busy;
};
#define IC2IFP(ic) (&(ic)->ic_if)
struct iwm_umac_scan_abort { int unused; };
struct iwm_host_cmd { unsigned id; };
struct iwm_softc {
    ieee80211com sc_ic;
    int sc_generation, sc_flags;
    ieee80211_state ns_nstate;
    unsigned sc_enabled_capa;
    int sc_tx_timer[4];
    int *sc_nswq;
    task init_task, scan_task, newstate_task;
    ItlScanWatch::Watch sc_scan_watch;
};
static void ieee80211_setmode(ieee80211com *, int) {}
static void ieee80211_set_link_state(ieee80211com *, int) {}
static void ieee80211_node_cleanup(ieee80211com *, ieee80211_node *) {}
static void ieee80211_watchdog(_ifnet *) {}
static void wakeupOn(void *) {}
static int ended;
static void ieee80211_end_scan(_ifnet *) { ++ended; }

struct Controller { std::string text; void setProperty(const char *, const char *v) { text = v; } };
struct ItlIwm {
    iwm_softc com;
    Controller controller;
    // The firmware
    bool scanning = false, stopReported = false;
    int stopError = 0, scans = 0, stops = 0;
    unsigned lmacStatus = IWM_CAN_ABORT_STATUS;
    bool resetWhileStopping = false;

    Controller *getController() { return &controller; }
    int start() { assert(!scanning); scanning = true; ++scans; return 0; }
    int iwm_umac_scan(iwm_softc *, int) { return start(); }
    int iwm_lmac_scan(iwm_softc *, int) { return start(); }
    int stop() {
        ++stops;
        if (resetWhileStopping) { ++com.sc_generation; com.sc_flags = 0; }
        if (!stopError) { stopReported = scanning; scanning = false; }
        return stopError;
    }
    int iwm_send_cmd_pdu(iwm_softc *, unsigned, int, int, const void *) { return stop(); }
    int iwm_send_cmd_status(iwm_softc *, iwm_host_cmd *, uint32_t *status) { *status = lmacStatus; return stop(); }
    void iwm_led_blink_start(iwm_softc *) {}
    void iwm_add_task(iwm_softc *sc, int *, task *t) { if (!(sc->sc_flags & IWM_FLAG_SHUTDOWN)) task_add(nullptr, t); }
    int iwm_scan(iwm_softc *);
    static int iwm_bgscan(ieee80211com *);
    int iwm_umac_scan_abort(iwm_softc *);
    int iwm_lmac_scan_abort(iwm_softc *);
    int iwm_scan_abort(iwm_softc *);
    void iwm_endscan(iwm_softc *);
    static void iwm_scan_task(void *);
    void iwm_scan_publish(iwm_softc *);
    static void iwm_watchdog(_ifnet *);
};
@FUNCTIONS@

static ItlIwm *driver;
static ifmedia_entry media;
static NetStat stat;
static int newstate(ieee80211com *, ieee80211_state state, int) {
    driver->com.ns_nstate = state;
    ++driver->com.newstate_task.queued;
    return 0;
}
static void fresh(ItlIwm &d, bool umac, ieee80211_state state) {
    driver = &d;
    ended = 0;
    d.com.sc_ic.ic_if.if_softc = &d.com;
    d.com.sc_ic.ic_if.netStat = &stat;
    d.com.sc_ic.ic_media.ifm_cur = &media;
    d.com.sc_ic.ic_newstate = newstate;
    d.com.sc_ic.ic_state = d.com.ns_nstate = state;
    d.com.sc_enabled_capa = umac ? 1 : 0;
}
// The driver's scan queue: the scan task, then a scan if one was asked for and none is running.
static void work(ItlIwm &d) {
    if (d.com.scan_task.queued) { d.com.scan_task.queued = 0; ItlIwm::iwm_scan_task(&d.com); }
    if (d.com.newstate_task.queued) {
        d.com.newstate_task.queued = 0;
        if (!(d.com.sc_flags & IWM_FLAG_SCANNING)) assert(!d.iwm_scan(&d.com));
    }
}
static void second(ItlIwm &d) {
    // The firmware reports a stopped scan late, within a second.
    if (d.stopReported) { d.stopReported = false; d.iwm_endscan(&d.com); }
    ItlIwm::iwm_watchdog(&d.com.sc_ic.ic_if);
    work(d);
}
static void seconds(ItlIwm &d, int n) { while (n--) second(d); }
static void done(ItlIwm &d) { assert(d.scanning); d.scanning = false; d.iwm_endscan(&d.com); }

int main() {
    for (int umac = 0; umac < 2; ++umac) {
        // Normal scans: nothing is stopped, nothing is published.
        ItlIwm a{};
        fresh(a, umac, IEEE80211_S_SCAN);
        for (int i = 0; i < 5; ++i) { newstate(nullptr, IEEE80211_S_SCAN, -1); work(a); seconds(a, 5); done(a); }
        seconds(a, 60);
        assert(a.scans == 5 && !a.stops && ended == 5 && a.controller.text.empty());

        // #170: the first scan ends, the second never does. It is stopped after 20 s and the next one starts and ends.
        ItlIwm b{};
        fresh(b, umac, IEEE80211_S_SCAN);
        newstate(nullptr, IEEE80211_S_SCAN, -1); work(b); seconds(b, 4); done(b);
        newstate(nullptr, IEEE80211_S_SCAN, -1); work(b);
        seconds(b, 19);
        assert(b.scans == 2 && !b.stops);
        second(b);
        assert(b.stops == 1 && b.scans == 2 && !(b.com.sc_flags & IWM_FLAG_SCANNING));
        second(b);
        assert(b.scans == 2 && ended == 1);     // the late report of the stopped scan ends nothing
        second(b);
        assert(b.scans == 3 && (b.com.sc_flags & IWM_FLAG_SCANNING));
        assert(b.controller.text == "stopped=1 background=0 errors=0 restarted=0 finished=0");
        done(b);
        assert(ended == 2 && b.controller.text == "stopped=1 background=0 errors=0 restarted=1 finished=1");
        // It hangs again: the same again, for as long as it takes.
        newstate(nullptr, IEEE80211_S_SCAN, -1); work(b);
        seconds(b, 22 * 3);
        assert(b.stops == 4 && b.scans == 7 && b.com.init_task.queued == 0);

        // While associated: 30 s, and macOS's next request is no longer refused.
        ItlIwm c{};
        fresh(c, umac, IEEE80211_S_RUN);
        assert(!ItlIwm::iwm_bgscan(&c.com.sc_ic));
        c.com.sc_ic.ic_flags = IEEE80211_F_BGSCAN | IEEE80211_F_DISABLE_BG_AUTO_CONNECT;
        seconds(c, 29);
        assert(!c.stops);
        second(c);
        assert(c.stops == 1 && !c.com.sc_ic.ic_flags && !(c.com.sc_flags & IWM_FLAG_BGSCAN));
        seconds(c, 60);
        assert(c.scans == 1 && c.stops == 1);   // the next one is macOS's to ask for
        assert(!ItlIwm::iwm_bgscan(&c.com.sc_ic) && c.scans == 2);

        // The card doesn't take the command: restart the firmware, as for other failed commands.
        ItlIwm e{};
        fresh(e, umac, IEEE80211_S_SCAN);
        newstate(nullptr, IEEE80211_S_SCAN, -1); work(e);
        e.stopError = umac ? EBUSY : ETIMEDOUT;   // EBUSY: the card could not be reached
        seconds(e, 40);
        assert(e.stops == 1 && e.com.init_task.queued == 1 && e.scans == 1);

        // The firmware restarted while the driver was stopping the scan: hands off.
        ItlIwm f{};
        fresh(f, umac, IEEE80211_S_SCAN);
        newstate(nullptr, IEEE80211_S_SCAN, -1); work(f);
        f.resetWhileStopping = true;
        seconds(f, 25);
        assert(f.stops == 1 && f.scans == 1 && !f.com.init_task.queued && f.controller.text.empty());

        // A join started before the next scan was due: no scan gets in its way.
        ItlIwm g{};
        fresh(g, umac, IEEE80211_S_SCAN);
        newstate(nullptr, IEEE80211_S_SCAN, -1); work(g);
        seconds(g, 20);
        g.com.sc_ic.ic_state = g.com.ns_nstate = IEEE80211_S_AUTH;
        seconds(g, 30);
        assert(g.stops == 1 && g.scans == 1 && !g.com.sc_scan_watch.startDue);

        // The scan ended, and the next one began, between the watchdog and the task.
        ItlIwm h{};
        fresh(h, umac, IEEE80211_S_SCAN);
        newstate(nullptr, IEEE80211_S_SCAN, -1); work(h);
        seconds(h, 19);
        ItlIwm::iwm_watchdog(&h.com.sc_ic.ic_if);
        assert(h.com.scan_task.queued);
        done(h);
        assert(!h.iwm_scan(&h.com));
        work(h);
        assert(!h.stops && h.scanning);
    }
    // Older firmware says it has no scan to stop: the driver's own state was wrong, start the next one.
    ItlIwm k{};
    fresh(k, false, IEEE80211_S_SCAN);
    newstate(nullptr, IEEE80211_S_SCAN, -1); work(k);
    k.lmacStatus = 2;
    seconds(k, 22);
    assert(k.stops == 1 && k.scans == 2 && !k.com.init_task.queued);
    puts("iwm_scan_stuck: 8 cases passed");
}
"""

with tempfile.TemporaryDirectory(prefix="forbiddenitlwm-scan-") as directory:
    path = Path(directory) / "test.cpp"
    path.write_text(harness.replace("@FUNCTIONS@", "\n\n".join(functions)))
    program = Path(directory) / "test"
    subprocess.run(["xcrun", "clang++", "-std=c++17", "-Wall", "-Wno-invalid-offsetof", "-Wno-unused",
                    "-Wno-missing-braces", "-fsanitize=address,undefined", f"-I{root / 'include'}", str(path),
                    "-o", str(program)], check=True)
    subprocess.run([str(program)], check=True)
