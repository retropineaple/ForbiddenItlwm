// SPDX-License-Identifier: GPL-2.0-or-later
// Host stubs for extracted ItlIwm methods. The firmware commands only record order.
#include "IwmAWDLPolicy.hpp"
#include "IwmAWDLRoc.hpp"
#include <cassert>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <vector>

enum : uint32_t {
    IWM_FLAG_SHUTDOWN = 1,
    IWM_FLAG_SCANNING = 2,
    IWM_FLAG_BGSCAN = 4,
    IWM_FLAG_HW_ERR = 8,
    IWM_FLAG_RFKILL = 16,
    IWM_FLAG_TE_ACTIVE = 32,
    IWM_FW_CTXT_ACTION_ADD = 1,
    IWM_FW_CTXT_ACTION_REMOVE = 3,
};

constexpr unsigned IEEE80211_ADDR_LEN = 6;
constexpr uint32_t IWM_FW_CMD_ID_AND_COLOR(unsigned id, unsigned color) { return id | color << 8; }
constexpr uint32_t IWM_FW_CTXT_INVALID = 0xffffffff;
enum : unsigned { IEEE80211_S_INIT = 0, IEEE80211_S_SCAN = 1 };
#define IEEE80211_ADDR_COPY(destination, source) memcpy(destination, source, IEEE80211_ADDR_LEN)
#define IEEE80211_IS_MULTICAST(address) ((address)[0] & 1)
static const uint8_t etheranyaddr[IEEE80211_ADDR_LEN] {};

using IOReturn = int;
using OSObject = void;

struct Gate {
    IOReturn runAction(IOReturn (*action)(OSObject *, void *, void *, void *, void *), void *owner)
    {
        return action(nullptr, owner, nullptr, nullptr, nullptr);
    }
    void commandWakeup(void *) {}
};
struct ieee80211_channel { uint16_t ic_freq = 0; uint32_t ic_flags = 0; uint32_t ic_center_freq1 = 0; unsigned number = 0; };
struct iwm_phy_ctxt { uint16_t id = 0; uint16_t color = 0; uint32_t ref = 0; ieee80211_channel *channel = nullptr; };
struct Phy { unsigned id = 0, color = 3; };
struct iwm_node { Phy *in_phyctxt = nullptr; unsigned in_id = 0, in_color = 1; ieee80211_channel *ni_chan = nullptr; unsigned ni_chw = 0; };
struct task {};
struct taskq { unsigned count = 0; };
static taskq systemQueue;
static taskq *systq = &systemQueue;
static void task_add(taskq *queue, task *) { ++queue->count; }
static void task_del(taskq *queue, task *) { queue->count = 0; }
static void timeout_del(unsigned *timer) { *timer = 0; }
static uint64_t fakeTime;
static bool verified;
enum : unsigned { IEEE80211_CHAN_WIDTH_20 = 1, IEEE80211_CHAN_WIDTH_80 = 5 };
template <typename IC> static unsigned ieee80211_chan2ieee(IC *, ieee80211_channel *c) { return c ? c->number : 0; }
static uint64_t iwm_awdl_now_us() { return fakeTime; }
static bool itlAWDLBuildVerified() { return verified; }
// Matches the constant in ItlIwm.cpp (iwx's kAwdlUnassocIdleSettleUS).
static constexpr uint64_t kAwdlUnassocIdleSettleUS = 500000ULL;

struct iwm_softc {
    struct {
        iwm_node *ic_bss = nullptr;
        uint8_t ic_myaddr[IEEE80211_ADDR_LEN] {0x02, 0, 0, 0, 0, 9};
        ieee80211_channel ic_channels[200] {};
        unsigned ic_state = 0;
        bool ic_wcl_scan_requested = false;
        bool ic_wcl_join_requested = false;
        bool ic_wcl_scan_in_progress = false;
        bool ic_awdl_data_busy = false;
    } sc_ic;
    struct {
        unsigned peers = 0;
    } sc_awdl_rx;
    unsigned sc_awdl_channel = 0, sc_flags = 0;
    uint8_t sc_awdl_addr[IEEE80211_ADDR_LEN] {};
    iwm_phy_ctxt sc_phyctxt[1] {};
    taskq *sc_nswq = nullptr;
    task init_task;
};

enum Event { MacAdd, Bind, TxSetup, TxTick, TxTeardown, Unbind, MacRemove, TxReset, NoEvent };

class ItlIwm {
public:
    explicit ItlIwm(bool transmit = false) : awdlTxEnabled(transmit)
    {
        bss.in_phyctxt = &phy;
        com.sc_ic.ic_bss = &bss;
        com.sc_nswq = &workQueue;
        fakeTime = 100;
        verified = true;
        systemQueue.count = 0;
    }

    void iwm_awdl_tick();
    bool iwm_awdl_active(iwm_softc *);
    int iwm_awdl_leave();
    int iwm_awdl_remove();
    void iwm_awdl_reset();
    void iwm_awdl_fault(int, bool = false, const char * = nullptr);

    unsigned iwm_awdl_station_channel() const { return stationChannel; }
    unsigned iwm_awdl_associated_channel() const { return homeChannel; }
    void iwm_awdl_roc_tx_stop()
    {
        awdlRocTx.epoch = 0;
        awdlRocTx.planInitialized = false;
        awdlRocTxFirst = awdlRocTxSecond = 0;
    }
    int iwm_awdl_roc_drain() { return 0; }
    void iwm_awdl_roc_tick(unsigned home, const uint8_t *address, uint64_t)
    {
        if (home && address && !awdlRocNext) {
            rocRequestedHome = home;
            awdlRoc.phase = ItlIwmAWDL::RocWindow::Waiting;
        }
    }
    Gate *getMainCommandGate() { return &gate; }
    ItlIwm *getController() { return this; }
    void iwm_awdl_arm(unsigned delay) { awdlTimer = delay; }
    void iwm_awdl_publish() {}

    int iwm_awdl_mac(uint32_t command)
    {
        return issue(command == IWM_FW_CTXT_ACTION_ADD ? MacAdd : MacRemove);
    }
    int iwm_awdl_binding(bool add) { return issue(add ? Bind : Unbind); }
    int iwm_awdl_tx_setup(iwm_softc *, uint32_t id)
    {
        assert(id == listenerMac);
        return issue(TxSetup);
    }
    int iwm_awdl_tx_tick(iwm_softc *, unsigned, const uint8_t *) { return issue(TxTick); }
    int iwm_awdl_tx_teardown(iwm_softc *) { return issue(TxTeardown); }
    void iwm_awdl_tx_reset() { events.push_back(TxReset); }
    int iwm_awdl_ba_request(iwm_softc *) { return 0; }
    void iwm_awdl_ba_apply(iwm_softc *) {}
    int iwm_awdl_ba_tx_delba_recover(iwm_softc *) { awdlBaTxDelbaPending = false; return 0; }
    int iwm_awdl_peer_sta_switch(iwm_softc *)
    {
        ++peerStaSwitchCalls;
        awdlPeerStaSwitchPending = false;
        awdlPeerStaCreated = false;
        return 0;
    }

    int issue(Event event)
    {
        events.push_back(event);
        if (event == interruptAt)
            iwm_awdl_fault(EIO, true);
        if (event == resetAt)
            iwm_awdl_reset();
        return event == failAt ? ETIMEDOUT : 0;
    }

    void expect(std::initializer_list<Event> expected) const
    {
        assert(events == std::vector<Event>(expected));
    }

    bool stage(const char *expected) const { return !strcmp(awdlStage, expected); }
    void settle()
    {
        iwm_awdl_tick();
        fakeTime += ItlIwmAWDL::settleUS;
        iwm_awdl_tick();
    }

    iwm_softc com;
    Phy phy;
    iwm_node bss;
    Gate gate;
    taskq workQueue;
    task awdlTask;
    unsigned stationChannel = 44, awdlTimer = 0;
    unsigned homeChannel = 40, rocRequestedHome = 0;
    bool addressKnown = true;
    uint8_t nativeAddress[IEEE80211_ADDR_LEN] {0x02, 0, 0, 0, 0, 1};
    std::vector<Event> events;
    Event failAt = NoEvent, interruptAt = NoEvent, resetAt = NoEvent;

    static constexpr uint32_t listenerMac = 1;
    bool dmaDetaching = false, awdlEnabled = true, awdlTxEnabled, awdlBlocked = false, awdlBusy = false;
    bool awdlMacAdded = false, awdlBound = false;
    bool awdlStallRecoverEnabled = false;
    bool awdlBaEnabled = false, awdlBaAccepted = false, awdlBaStaApplied = false;
    bool awdlBaTxDelbaPending = false;
    bool awdlPeerStaCreated = false, awdlPeerStaSwitchPending = false, awdlPeerStaSwitching = false;
    bool awdlPeerHwPauseEnabled = false, awdlPeerTxPaused = false;
    struct {
        struct { bool active = false; } bulk;
    } awdlAwSyncGate;
    struct {
        bool knownFlag = false;
        bool known() const { return knownFlag; }
    } awdlAwSyncSched;
    unsigned peerStaSwitchCalls = 0;
    unsigned awdlRecovers = 0;
    struct {
        uint64_t lastData = 0;
    } awdlTx;
    uint64_t awdlLastCompleteUS = 0;
    bool awdlRocEnabled = false, awdlRocBlocked = false;
    bool awdlRocPlanEnabled = false, awdlRocPlanReady = false;
    bool awdlRocTxEnabled = false;
    struct {
        uint64_t epoch = 0, stopAt = 0;
        bool planInitialized = false;
        bool owned = false, draining = false;
        int generation = -1;
        unsigned scans = 0;
        uint32_t gateMask = 0;
    } awdlRocTx;
    ItlIwmAWDL::RocWindow awdlRoc;
    unsigned awdlRocStarts = 0, awdlRocEnds = 0, awdlRocMask = 0, awdlRocChannel = 0, awdlRocHome = 0;
    unsigned awdlRocHostMask = 0, awdlRocHostListenMask = 0, awdlRocListenMask = 0;
    unsigned awdlRocPlanRequestedMask = 0, awdlRocPlanFirst = 0, awdlRocPlanSecond = 0;
    unsigned awdlRocTxFirst = 0, awdlRocTxSecond = 0, awdlRocPlanVersion = 0;
    uint8_t awdlRocTxPlan[16] {};
    uint16_t awdlRocTxPlanSlots = 0;
    unsigned awdlRocRevision = 0, awdlRocVisits = 0;
    int awdlRocResult = 0;
    uint64_t awdlRocNext = 0, awdlRocReadyAt = 0;
    const char *awdlRocStage = "uninitialized";
    unsigned awdlEpoch = 0, awdlAdds = 0, awdlRemoves = 0, awdlFaults = 0;
    uint32_t awdlPhy = 0, awdlStationMac = 0;
    unsigned awdlCandidateChannel = 0;
    bool awdlStandaloneEnabled = false, awdlStandaloneBound = false, awdlStandalonePhyDirty = false;
    bool awdlVht80 = false, awdlMimo2x2 = false;
    unsigned awdlStandaloneChannel = 0;
    int awdlStandalonePhyResult = 0;
    unsigned awdlStaleScanClears = 0;
    uint64_t awdlScanBlockedSince = 0;
    uint64_t awdlScanHeldUS = 0;
    uint64_t awdlBigTxUS = 0, awdlBigRxUS = 0;
    uint64_t awdlAwSyncHeardUS = 0;
    uint8_t awdlCandidateAddr[IEEE80211_ADDR_LEN] {};
    uint64_t awdlReadyAt = 0, awdlPublishAt = 0;
    int awdlMacResult = 0, awdlBindResult = 0, awdlTxResult = 0, awdlLastError = 0;
    const char *awdlStage = "waiting-for-link";
    const char *awdlFaultReason = "none";
};

static bool itlAWDLIwmAddress(ItlIwm *owner, uint8_t *address)
{
    IEEE80211_ADDR_COPY(address, owner->nativeAddress);
    return owner->addressKnown;
}

static int iwm_phy_ctxt_update(iwm_softc *, iwm_phy_ctxt *ctxt,
                               ieee80211_channel *chan, uint8_t, uint8_t, uint32_t)
{
    ctxt->channel = chan;
    return 0;
}

// DRIVER_IMPLEMENTATIONS

int main()
{
    using ItlIwmAWDL::channelPermitted;
    using ItlIwmAWDL::sharedChannel;
    using ItlIwmAWDL::promiscuousDataRx;
    assert(channelPermitted(40, 40, true, false, false, true, true, false));
    assert(!channelPermitted(40, 0, true, false, false, true, true, false));
    assert(channelPermitted(6, 40, true, true, false, true, false, false));
    assert(!channelPermitted(44, 40, true, false, false, true, true, false));
    assert(!channelPermitted(40, 40, false, false, false, true, true, false));
    assert(!channelPermitted(40, 40, true, false, true, true, true, false));
    assert(!channelPermitted(40, 40, true, false, false, true, true, true));
    assert(sharedChannel(40, 40, true));
    assert(!sharedChannel(0, 0, true));
    assert(!sharedChannel(40, 40, false));
    assert(!promiscuousDataRx(true, false));
    assert(promiscuousDataRx(true, true));
    assert(!promiscuousDataRx(false, true));
    {
        ItlIwm radio(true);
        radio.stationChannel = 0;
        radio.iwm_awdl_tick();
        assert(!radio.rocRequestedHome);
        radio.awdlRocEnabled = true;
        radio.iwm_awdl_tick();
        assert(radio.rocRequestedHome == 40 && radio.awdlTimer == 75);
        radio.expect({}); // No station binding or TX command for the away channel.
        radio.awdlRocHome = 40;
        radio.awdlRocPlanEnabled = radio.awdlRocPlanReady = true;
        radio.awdlRocHostListenMask = radio.awdlRocListenMask = 7;
        radio.awdlRocPlanRequestedMask = 7;
        radio.awdlRocPlanFirst = 149;
        radio.awdlRocPlanSecond = 44;
        radio.awdlRocTxFirst = 6;
        radio.awdlRocTxSecond = 44;
        radio.awdlRocTx.stopAt = 1234;
        assert(radio.iwm_awdl_leave() == 0 && !radio.awdlRocHome && !radio.awdlRocTx.stopAt);
        radio.awdlRocTx.stopAt = 5678;
        radio.iwm_awdl_reset();
        assert(radio.awdlRoc.phase == ItlIwmAWDL::RocWindow::Idle && !radio.awdlRocTx.stopAt);
        assert(radio.awdlRocPlanEnabled && !radio.awdlRocPlanReady);
        assert(!radio.awdlRocHostListenMask && !radio.awdlRocListenMask && !radio.awdlRocPlanRequestedMask);
        assert(!radio.awdlRocPlanFirst && !radio.awdlRocPlanSecond &&
               !radio.awdlRocTxFirst && !radio.awdlRocTxSecond);
    }
    {
        ItlIwm radio;
        radio.awdlRocEnabled = true;
        radio.awdlRocPlanEnabled = true;
        // A receive-only plan test must use ROC even when the AP channel is
        // otherwise eligible for the shared listener.
        radio.stationChannel = 44;
        radio.settle();
        radio.iwm_awdl_tick();
        assert(radio.rocRequestedHome == 40 && radio.awdlTimer == 250);
        assert(radio.awdlBound && radio.stage("roc-plan-rx-only-shared-listener"));
        radio.expect({MacAdd, Bind});
    }
    {
        ItlIwm radio;
        radio.awdlRocEnabled = true;
        radio.awdlRocPlanEnabled = true;
        radio.awdlRocTxEnabled = true;
        // TX/RX plan mode must also visit the native plan when the AP channel
        // is eligible for the shared listener.
        radio.stationChannel = 44;
        radio.settle();
        radio.iwm_awdl_tick();
        assert(radio.rocRequestedHome == 40 && radio.awdlTimer == 3);
        assert(radio.awdlBound && radio.stage("roc-plan-tx-rx-shared-listener"));
        radio.expect({MacAdd, Bind});
    }
    {
        ItlIwm radio;
        radio.stationChannel = 0;
        radio.awdlRocEnabled = true;
        radio.awdlRocNext = fakeTime + 25000;
        radio.iwm_awdl_tick();
        assert(radio.awdlTimer == 25 && !radio.rocRequestedHome);
        radio.awdlRocVisits = ItlIwmAWDL::rocMaxVisits;
        radio.iwm_awdl_tick();
        assert(radio.awdlTimer == 250);
    }
    {
        ItlIwm radio;
        radio.stationChannel = 0;
        radio.iwm_awdl_tick();
        assert(radio.stage("waiting-for-eligible-link"));
        radio.stationChannel = 44;
        radio.addressKnown = false;
        radio.iwm_awdl_tick();
        assert(radio.stage("waiting-for-awdl-address"));
        radio.addressKnown = true;
        verified = false;
        radio.iwm_awdl_tick();
        assert(radio.stage("unverified-build"));
        verified = true;
        radio.iwm_awdl_tick();
        assert(radio.stage("settling"));
        fakeTime += ItlIwmAWDL::settleUS - 1;
        radio.iwm_awdl_tick();
        radio.expect({});
        ++fakeTime;
        radio.com.sc_flags = IWM_FLAG_BGSCAN;
        radio.iwm_awdl_tick();
        radio.expect({});
        radio.com.sc_flags = 0;
        radio.iwm_awdl_tick();
        radio.expect({MacAdd, Bind});
        assert(radio.stage("shared-phy-rx") && radio.iwm_awdl_active(&radio.com));
        assert(radio.com.sc_awdl_channel == 44 && radio.awdlAdds == 1);
        assert(!memcmp(radio.nativeAddress, radio.com.sc_awdl_addr, IEEE80211_ADDR_LEN));
    }
    {
        ItlIwm radio;
        radio.iwm_awdl_tick();
        fakeTime += ItlIwmAWDL::settleUS / 2;
        radio.stationChannel = 149;
        radio.iwm_awdl_tick();
        fakeTime += ItlIwmAWDL::settleUS / 2;
        radio.iwm_awdl_tick();
        radio.expect({});
        radio.nativeAddress[5] = 2;
        radio.iwm_awdl_tick();
        fakeTime += ItlIwmAWDL::settleUS / 2;
        radio.iwm_awdl_tick();
        radio.expect({});
        fakeTime += ItlIwmAWDL::settleUS / 2;
        radio.iwm_awdl_tick();
        radio.expect({MacAdd, Bind});
        assert(radio.com.sc_awdl_channel == 149 && radio.com.sc_awdl_addr[5] == 2);
    }
    {
        ItlIwm radio(true);
        radio.settle();
        radio.expect({MacAdd, Bind, TxSetup, TxTick});
        radio.events.clear();
        radio.nativeAddress[5] = 2;
        radio.com.sc_awdl_rx.peers = 17;
        radio.iwm_awdl_tick();
        radio.expect({TxTeardown, Unbind, MacRemove, TxReset});
        assert(!radio.com.sc_awdl_rx.peers && !radio.iwm_awdl_active(&radio.com));
        fakeTime += ItlIwmAWDL::settleUS;
        radio.iwm_awdl_tick();
        assert(radio.stage("shared-phy-tx-rx") && radio.awdlAdds == 2 && radio.awdlRemoves == 1);
        assert(radio.com.sc_awdl_addr[5] == 2);
        radio.events.clear();
        radio.stationChannel = 149;
        radio.iwm_awdl_tick();
        radio.expect({TxTeardown, Unbind, MacRemove, TxReset});
        fakeTime += ItlIwmAWDL::settleUS;
        radio.iwm_awdl_tick();
        assert(radio.com.sc_awdl_channel == 149 && radio.awdlAdds == 3);
        radio.events.clear();
        assert(radio.iwm_awdl_leave() == 0);
        radio.expect({TxTeardown, Unbind, MacRemove, TxReset});
        assert(!radio.awdlTimer && radio.stage("waiting-for-link"));
    }
    {
        ItlIwm radio(true);
        radio.settle();
        radio.events.clear();
        radio.awdlPeerStaCreated = true;
        radio.awdlPeerStaSwitchPending = true;
        radio.iwm_awdl_tick();
        assert(radio.peerStaSwitchCalls == 1 && !radio.awdlPeerStaSwitchPending && !radio.awdlPeerStaCreated);
        radio.expect({TxTick});
    }
    {
        ItlIwm radio(true);
        radio.failAt = Bind;
        radio.settle();
        radio.expect({MacAdd, Bind});
        assert(radio.awdlBlocked && radio.awdlFaults == 1 && radio.awdlLastError == ETIMEDOUT);
        assert(radio.stage("command-fault-disabled") && systemQueue.count == 1);
        assert(!strcmp(radio.awdlFaultReason, "command-error"));
        radio.iwm_awdl_fault(EIO);
        radio.iwm_awdl_reset();
        fakeTime += ItlIwmAWDL::settleUS;
        radio.iwm_awdl_tick();
        radio.expect({MacAdd, Bind, TxReset});
        assert(radio.stage("command-fault-disabled") && radio.awdlFaults == 1 && systemQueue.count == 1);
    }
    {
        ItlIwm radio(true);
        radio.settle();
        radio.events.clear();
        radio.failAt = TxTeardown;
        assert(radio.iwm_awdl_leave() == ETIMEDOUT);
        radio.expect({TxTeardown});
        assert(radio.stage("command-fault-disabled") && systemQueue.count == 1);
    }
    {
        ItlIwm radio(true);
        radio.iwm_awdl_fault(EIO, true);
        assert(!radio.awdlBlocked);
        radio.interruptAt = Bind;
        radio.settle();
        radio.expect({MacAdd, Bind});
        assert(radio.stage("firmware-fault-disabled") && radio.awdlFaults == 1 && systemQueue.count == 0);
        assert(!strcmp(radio.awdlFaultReason, "firmware-error"));
        radio.iwm_awdl_reset();
        radio.iwm_awdl_tick();
        radio.expect({MacAdd, Bind, TxReset});
        assert(!radio.iwm_awdl_active(&radio.com) && radio.awdlFaults == 1);
    }
    {
        ItlIwm radio(true);
        radio.resetAt = MacAdd;
        radio.settle();
        radio.expect({MacAdd, TxReset});
        assert(radio.awdlEpoch == 1 && !radio.awdlBusy && !radio.awdlBound && !radio.awdlFaults);
        radio.events.clear();
        for (const auto flags : {IWM_FLAG_SHUTDOWN, IWM_FLAG_RFKILL, IWM_FLAG_HW_ERR}) {
            radio.com.sc_flags = flags;
            radio.settle();
            radio.expect({});
        }
        radio.com.sc_flags = 0;
        radio.awdlEnabled = false;
        radio.settle();
        radio.expect({});
        radio.awdlEnabled = true;
        radio.dmaDetaching = true;
        radio.settle();
        radio.expect({});
    }
#if defined(ITL_AWDL_NATIVE) && defined(AIRPORT_VTD)
    {
        // -itlawdlunassoc, idle: no network joined, standalone listener on 149.
        // The tick waits the short 500 ms settle and binds the listener, and it
        // never starts a scan on its own (the old 20 s cycle is gone; the S_SCAN
        // loop is paused by ic_awdl_unassoc_idle_scan).
        ItlIwm radio;
        radio.awdlStandaloneEnabled = true;
        radio.homeChannel = 0;
        radio.stationChannel = 149;
        radio.com.sc_ic.ic_channels[149].ic_freq = 5180;
        radio.com.sc_ic.ic_state = IEEE80211_S_SCAN;   // parked in S_SCAN while unassociated
        radio.iwm_awdl_tick();
        assert(radio.stage("settling") && !radio.awdlBound);
        fakeTime += kAwdlUnassocIdleSettleUS - 1;
        radio.iwm_awdl_tick();
        radio.expect({});
        fakeTime += 1;
        radio.iwm_awdl_tick();
        radio.expect({MacAdd, Bind});
        assert(radio.awdlBound && radio.awdlStandaloneBound && radio.stage("standalone-rx"));
        assert(radio.com.sc_awdl_channel == 149 && radio.com.sc_ic.ic_state == IEEE80211_S_SCAN);
        assert(!radio.com.sc_ic.ic_awdl_data_busy);
        // Recent AirDrop traffic marks the interface busy for WCL (undirected
        // background scans are deferred), and clears after 3 s of quiet.
        radio.awdlBigTxUS = fakeTime;
        radio.iwm_awdl_tick();
        assert(radio.com.sc_ic.ic_awdl_data_busy);
        fakeTime += 3000000;
        radio.iwm_awdl_tick();
        assert(!radio.com.sc_ic.ic_awdl_data_busy);
    }
    {
        // -itlawdlunassoc, WCL scan pending: the listener must not be rebuilt
        // under a scan that is waiting for its real firmware scan; once the
        // scan is done and still no network is joined, the tick rebuilds it.
        ItlIwm radio;
        radio.awdlStandaloneEnabled = true;
        radio.homeChannel = 0;
        radio.stationChannel = 149;
        radio.com.sc_ic.ic_channels[149].ic_freq = 5180;
        radio.com.sc_ic.ic_state = IEEE80211_S_SCAN;
        radio.com.sc_ic.ic_wcl_scan_requested = true;
        radio.iwm_awdl_tick();
        fakeTime += kAwdlUnassocIdleSettleUS;
        radio.iwm_awdl_tick();
        radio.expect({});
        assert(!radio.awdlBound && radio.stage("settling"));
        radio.com.sc_ic.ic_wcl_scan_requested = false;
        radio.iwm_awdl_tick();
        radio.expect({MacAdd, Bind});
        assert(radio.awdlBound && radio.stage("standalone-rx"));
    }
    {
        // -itlawdlunassoc: the same for a pending join request.
        ItlIwm radio;
        radio.awdlStandaloneEnabled = true;
        radio.homeChannel = 0;
        radio.stationChannel = 149;
        radio.com.sc_ic.ic_channels[149].ic_freq = 5180;
        radio.com.sc_ic.ic_state = IEEE80211_S_SCAN;
        radio.com.sc_ic.ic_wcl_join_requested = true;
        radio.iwm_awdl_tick();
        fakeTime += kAwdlUnassocIdleSettleUS;
        radio.iwm_awdl_tick();
        radio.expect({});
        assert(!radio.awdlBound);
    }
#endif
    std::puts("iwm AWDL settle, RX/TX ordering, rebinding and firmware fault latch passed (host mocks)");
}
