// Exercise ItlIwx::enable and ItlIwx::iwx_activate wakeup retry and rollback paths.
#include <cassert>
#include <cerrno>
#include <cstddef>
#include <cstdio>
#include <deque>
#include <vector>

#define XYLog(...) (void)0
#define DEVNAME(sc) "iwx0"

using IOReturn = int;
enum {
    kIOReturnSuccess = 0,
    kIOReturnNotReady = -536870184,
    IFF_UP = 1,
    IFF_RUNNING = 2,
    DVACT_QUIESCE = 1,
    DVACT_RESUME = 2,
    DVACT_WAKEUP = 3,
    IEEE80211_EVT_DRIVER_STOPPED = 7,
};

struct IONetworkInterface {};
struct task { int id = 0; };
struct taskq {};
static taskq g_systq;
static taskq *const systq = &g_systq;

static std::vector<unsigned> g_restarts;
static int g_tasks_added = 0;
static void itlFwNoteRestart(unsigned site) { g_restarts.push_back(site); }
static int task_add(taskq *tq, task *t) {
    assert(tq == systq && t != nullptr);
    ++g_tasks_added;
    return 1;
}

struct _ifnet {
    unsigned if_flags = 0;
};

struct ieee80211com {
    struct {
        _ifnet ac_if;
    } ic_ac;
    _ifnet &ic_if = ic_ac.ac_if;
    bool ic_wcl_mac_reconfig = false;
    void (*ic_event_handler)(ieee80211com *, int, void *) = nullptr;
};

struct iwx_softc {
    ieee80211com sc_ic;
    task init_task;
};

struct ItlIwx {
    iwx_softc com;
    std::deque<int> hw_ready_results;
    std::deque<int> prepare_results;
    std::deque<int> resume_results;
    int hw_ready_calls = 0;
    int prepare_calls = 0;
    int resume_calls = 0;
    int stop_calls = 0;

    int iwx_set_hw_ready(iwx_softc *) {
        ++hw_ready_calls;
        if (hw_ready_results.empty()) return 0;
        int v = hw_ready_results.front();
        hw_ready_results.pop_front();
        return v;
    }
    int iwx_prepare_card_hw(iwx_softc *) {
        ++prepare_calls;
        if (prepare_results.empty()) return ENXIO;
        int v = prepare_results.front();
        prepare_results.pop_front();
        return v;
    }
    int iwx_resume(iwx_softc *) {
        ++resume_calls;
        if (resume_results.empty()) return 0;
        int v = resume_results.front();
        resume_results.pop_front();
        return v;
    }
    void iwx_stop(_ifnet *ifp) {
        ++stop_calls;
        ifp->if_flags &= ~IFF_RUNNING;
    }

    IOReturn enable(IONetworkInterface *netif);
    int iwx_activate(iwx_softc *sc, int act);
};

#include "iwx_enable_wakeup.inc"

static int g_stopped_events = 0;
static void on_event(ieee80211com *, int evt, void *) {
    if (evt == IEEE80211_EVT_DRIVER_STOPPED)
        ++g_stopped_events;
}

static void reset_globals() {
    g_restarts.clear();
    g_tasks_added = 0;
    g_stopped_events = 0;
}

int main() {
    // 1. Fast path: DVACT_WAKEUP iwx_set_hw_ready succeeds immediately; prepare not retried.
    {
        reset_globals();
        ItlIwx dev;
        dev.com.sc_ic.ic_event_handler = on_event;
        dev.resume_results = {0};
        dev.hw_ready_results = {1};
        assert(dev.enable(nullptr) == kIOReturnSuccess);
        assert((dev.com.sc_ic.ic_if.if_flags & IFF_UP) != 0);
        assert(dev.resume_calls == 1 && dev.hw_ready_calls == 1 && dev.prepare_calls == 0);
        assert(g_tasks_added == 1 && g_restarts.size() == 1 && g_restarts[0] == 12);
        assert(g_stopped_events == 0);
    }

    // 2. Transient NIC_READY drop in DVACT_WAKEUP: iwx_set_hw_ready returns 0,
    //    fallback iwx_prepare_card_hw succeeds and schedules init_task.
    {
        reset_globals();
        ItlIwx dev;
        dev.com.sc_ic.ic_event_handler = on_event;
        dev.resume_results = {0};
        dev.hw_ready_results = {0};
        dev.prepare_results = {0};
        assert(dev.enable(nullptr) == kIOReturnSuccess);
        assert((dev.com.sc_ic.ic_if.if_flags & IFF_UP) != 0);
        assert(dev.hw_ready_calls == 1 && dev.prepare_calls == 1);
        assert(g_tasks_added == 1 && g_restarts.size() == 1 && g_restarts[0] == 12);
        assert(g_stopped_events == 0);
    }

    // 3. Persistent wakeup failure: both iwx_set_hw_ready and iwx_prepare_card_hw fail.
    //    enable() must roll back IFF_UP, return kIOReturnNotReady, notify WCL stopped,
    //    and allow a subsequent enable() to succeed instead of wedging in "already activating".
    {
        reset_globals();
        ItlIwx dev;
        dev.com.sc_ic.ic_event_handler = on_event;
        dev.com.sc_ic.ic_wcl_mac_reconfig = true;
        dev.resume_results = {ENXIO, 0};
        dev.hw_ready_results = {0, 1};
        dev.prepare_results = {ENXIO};
        assert(dev.enable(nullptr) == kIOReturnNotReady);
        assert((dev.com.sc_ic.ic_if.if_flags & IFF_UP) == 0);
        assert(g_tasks_added == 0 && g_restarts.empty());
#ifdef AIRPORT_WCL
        assert(!dev.com.sc_ic.ic_wcl_mac_reconfig);
        assert(g_stopped_events == 1);
#else
        assert(g_stopped_events == 0);
#endif
        // Retry succeeds once hardware responds.
        assert(dev.enable(nullptr) == kIOReturnSuccess);
        assert((dev.com.sc_ic.ic_if.if_flags & IFF_UP) != 0);
        assert(g_tasks_added == 1 && g_restarts.size() == 1);
    }

    // 4. DVACT_RESUME error propagates from iwx_activate().
    {
        reset_globals();
        ItlIwx dev;
        dev.resume_results = {ETIMEDOUT};
        assert(dev.iwx_activate(&dev.com, DVACT_RESUME) == ETIMEDOUT);
    }

    // 5. DVACT_QUIESCE calls iwx_stop and returns 0.
    {
        reset_globals();
        ItlIwx dev;
        dev.com.sc_ic.ic_if.if_flags = IFF_UP | IFF_RUNNING;
        assert(dev.iwx_activate(&dev.com, DVACT_QUIESCE) == 0);
        assert(dev.stop_calls == 1 && (dev.com.sc_ic.ic_if.if_flags & IFF_RUNNING) == 0);
    }

#ifdef AIRPORT_WCL
    std::puts("iwx enable/wakeup retry and rollback (wcl): passed");
#else
    std::puts("iwx enable/wakeup retry and rollback (non-wcl): passed");
#endif
    return 0;
}
