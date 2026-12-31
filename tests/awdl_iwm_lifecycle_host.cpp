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
static volatile uint32_t itlAWDLSyncOn = 1;
enum : unsigned { IEEE80211_CHAN_WIDTH_20 = 1, IEEE80211_CHAN_WIDTH_80 = 5, IEEE80211_CHAN_WIDTH_160 = 6 };
enum : uint8_t { IWM_PHY_VHT_CHANNEL_MODE20 = 0, IWM_PHY_VHT_CHANNEL_MODE80 = 2 };
#ifndef nitems
#define nitems(_a) (sizeof((_a)) / sizeof((_a)[0]))
#endif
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
    int sc_generation = 0;
    uint8_t sc_awdl_addr[IEEE80211_ADDR_LEN] {};
    iwm_phy_ctxt sc_phyctxt[2] {};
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
        com.sc_phyctxt[0].id = 0;
        com.sc_phyctxt[0].color = 3;
        com.sc_phyctxt[1].id = 1;
        com.sc_phyctxt[1].color = 5;
        com.sc_nswq = &workQueue;
        fakeTime = 100;
        verified = true;
        systemQueue.count = 0;
    }

    bool iwm_awdl_multi_phy_setup(unsigned channel, uint8_t wantWidth);
    void iwm_awdl_tick();
    bool iwm_awdl_active(iwm_softc *);
    int iwm_awdl_leave();
    int iwm_awdl_remove();
    void iwm_awdl_reset();
    void iwm_awdl_fault(int, bool = false, const char * = nullptr);

    unsigned iwm_awdl_multi_channel(unsigned associated, uint8_t *wantWidth)
    {
        if (wantWidth)
            *wantWidth = IWM_PHY_VHT_CHANNEL_MODE20;
        if (!awdlMultiEnabled || awdlRocEnabled || !associated)
            return 0;
        if (awdlMultiPhyUncertainGen == com.sc_generation) {
            awdlMultiState = "phy-uncertain";
            return 0;
        }
        if (awdlMultiBindFailedGen == com.sc_generation) {
            awdlMultiState = "bind-failed";
            return 0;
        }
        if (!multiTargetChannel || multiTargetChannel == associated) {
            awdlMultiState = multiTargetChannel == associated ? "same-as-station" : "fallback-same";
            return 0;
        }
        if (wantWidth) {
            const bool use80 = ItlIwmAWDL::multiPickWidth80(
                multiTargetChannel, associated,
                com.sc_ic.ic_bss && com.sc_ic.ic_bss->ni_chw == IEEE80211_CHAN_WIDTH_160,
                awdlVht80 && awdlMimo2x2, awdlMultiForce20,
                awdlMultiWide80FailedGen == com.sc_generation);
            *wantWidth = use80 ? IWM_PHY_VHT_CHANNEL_MODE80 : IWM_PHY_VHT_CHANNEL_MODE20;
        }
        return multiTargetChannel;
    }
    unsigned iwm_awdl_station_channel()
    {
        if (homeChannel && awdlMultiEnabled && !awdlRocEnabled) {
            const unsigned multi = iwm_awdl_multi_channel(homeChannel, nullptr);
            if (multi)
                return multi;
        }
        return stationChannel;
    }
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
    static constexpr int kIwmAwdlMultiPhyId = 1;
    bool awdlMultiEnabled = false, awdlMultiForce20 = false, awdlMultiActive = false;
    uint8_t awdlMultiWidth = 0;
    int awdlMultiPhyWidth = -1, awdlPhyBuildingId = -1, awdlMultiPhyResult = 0;
    int awdlMultiPhyUncertainGen = -1, awdlMultiWide80FailedGen = -1, awdlMultiBindFailedGen = -1;
    const char *awdlMultiState = "off";
    uint32_t awdlMultiAdds = 0, awdlMultiFallbacks = 0;
    bool awdlHonorOff = true;
    bool awdlMultiOffParked = false;
    bool awdlMultiLinkSettled = false;
    unsigned awdlMultiLinkChan = 0;
    int awdlMultiLinkGen = -1;
    uint64_t awdlMultiLinkSeenUS = 0;
    uint64_t awdlMultiOffSinceUS = 0;
    uint32_t awdlMultiOffRemoves = 0, awdlMultiOffWakes = 0, awdlOffSyncSkips = 0;
    unsigned multiTargetChannel = 0;
    int failMultiPhyWidth = -2; // -2=none, -1=all widths, >=0=specific mode
    int lastMultiPhyWidthSeen = -1;
    unsigned multiPhyUpdateCalls = 0;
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

    int iwm_phy_ctxt_update(iwm_softc *, iwm_phy_ctxt *ctxt,
                            ieee80211_channel *chan, uint8_t, uint8_t, uint32_t)
    {
        if (ctxt->id == kIwmAwdlMultiPhyId) {
            ++multiPhyUpdateCalls;
            lastMultiPhyWidthSeen = awdlMultiPhyWidth;
            if (failMultiPhyWidth == -1 || failMultiPhyWidth == awdlMultiPhyWidth)
                return EIO;
        }
        ctxt->channel = chan;
        return 0;
    }
};

static bool itlAWDLIwmAddress(ItlIwm *owner, uint8_t *address)
{
    IEEE80211_ADDR_COPY(address, owner->nativeAddress);
    return owner->addressKnown;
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
    {
        // Dual-PHY policy helpers: width/overlap/ctrl_pos decisions.
        assert(ItlIwmAWDL::isSocialChannel(6));
        assert(ItlIwmAWDL::isSocialChannel(44));
        assert(ItlIwmAWDL::isSocialChannel(149));
        assert(!ItlIwmAWDL::isSocialChannel(48));
        // AP ch 48 (160 MHz, 36-64) + AWDL ch 149 -> no overlap -> 80 MHz allowed.
        assert(!ItlIwmAWDL::multiChannelOverlapsStation(149, 48, true));
        assert(ItlIwmAWDL::multiPickWidth80(149, 48, true, true, false, false));
        assert(!ItlIwmAWDL::multiPickWidth80(149, 48, true, true, true, false));   // force20
        assert(!ItlIwmAWDL::multiPickWidth80(149, 48, true, true, false, true));   // wide80Failed
        // AP ch 157 (same 80 MHz block as 149) -> overlap -> drop to 20 MHz.
        assert(ItlIwmAWDL::multiChannelOverlapsStation(149, 157, false));
        assert(!ItlIwmAWDL::multiPickWidth80(149, 157, false, true, false, false));
        // AP ch 48 at 160 MHz + AWDL ch 44 -> overlap -> drop to 20 MHz.
        assert(ItlIwmAWDL::multiChannelOverlapsStation(44, 48, true));
        assert(!ItlIwmAWDL::multiPickWidth80(44, 48, true, true, false, false));
        // Channel 6 is always 20 MHz.
        assert(!ItlIwmAWDL::multiPickWidth80(6, 48, true, true, false, false));
        // Control channel positions match hal_iwx.
        assert(ItlIwmAWDL::multiCtrlPos(149, true) == 1);  // 2_BELOW
        assert(ItlIwmAWDL::multiCtrlPos(44, true) == 4);   // 1_ABOVE
        assert(ItlIwmAWDL::multiCtrlPos(149, false) == 0); // 1_BELOW (20 MHz)
    }
    {
        // Dual-PHY (-itlawdliwmmulti): associated on ch 48 (160 MHz), AWDL on
        // sc_phyctxt[1] ch 149 @ 80 MHz, clean teardown on leave().
        ItlIwm radio(true);
        radio.awdlMultiEnabled = true;
        radio.awdlVht80 = true;
        radio.awdlMimo2x2 = true;
        radio.homeChannel = 48;
        radio.stationChannel = 48;
        radio.bss.ni_chw = IEEE80211_CHAN_WIDTH_160;
        radio.multiTargetChannel = 149;
        radio.com.sc_ic.ic_channels[149].ic_freq = 5745;
        radio.com.sc_ic.ic_channels[149].number = 149;
        radio.settle();
        radio.expect({MacAdd, Bind, TxSetup, TxTick});
        assert(radio.awdlBound && radio.awdlMultiActive && !radio.awdlStandaloneBound);
        assert(radio.awdlMultiWidth == 80 && radio.awdlMultiAdds == 1 && !radio.awdlMultiFallbacks);
        assert(radio.com.sc_awdl_channel == 149);
        assert(radio.awdlPhy == IWM_FW_CMD_ID_AND_COLOR(1, 5));
        assert(radio.awdlStationMac == IWM_FW_CMD_ID_AND_COLOR(0, 1));
        assert(radio.stage("multi-phy-tx-rx") && !strcmp(radio.awdlMultiState, "own-channel"));
        assert(radio.multiPhyUpdateCalls == 1 && radio.lastMultiPhyWidthSeen == IWM_PHY_VHT_CHANNEL_MODE80);
        assert(radio.awdlMultiPhyWidth == -1);
        radio.events.clear();
        assert(radio.iwm_awdl_leave() == 0);
        radio.expect({TxTeardown, Unbind, MacRemove, TxReset});
        assert(!radio.awdlBound && !radio.awdlMultiActive && radio.awdlMultiWidth == 0);
        assert(!radio.awdlFaults);
    }
    {
        // Dual-PHY 80 MHz PHY error -> falls back to 20 MHz cleanly in same tick.
        ItlIwm radio(true);
        radio.awdlMultiEnabled = true;
        radio.awdlVht80 = true;
        radio.awdlMimo2x2 = true;
        radio.homeChannel = 48;
        radio.stationChannel = 48;
        radio.multiTargetChannel = 149;
        radio.com.sc_ic.ic_channels[149].ic_freq = 5745;
        radio.com.sc_ic.ic_channels[149].number = 149;
        radio.failMultiPhyWidth = IWM_PHY_VHT_CHANNEL_MODE80;
        radio.settle();
        radio.expect({MacAdd, Bind, TxSetup, TxTick});
        assert(radio.awdlBound && radio.awdlMultiActive && radio.awdlMultiWidth == 20);
        assert(radio.awdlMultiWide80FailedGen == radio.com.sc_generation);
        assert(radio.multiPhyUpdateCalls == 2 && radio.lastMultiPhyWidthSeen == IWM_PHY_VHT_CHANNEL_MODE20);
        assert(!radio.awdlFaults);
    }
    {
        // Dual-PHY total PHY error -> latches phy-uncertain and falls back to
        // shared-PHY on ch 48 without faulting Wi-Fi or AWDL.
        ItlIwm radio(true);
        radio.awdlMultiEnabled = true;
        radio.awdlVht80 = true;
        radio.awdlMimo2x2 = true;
        radio.homeChannel = 48;
        radio.stationChannel = 48;
        radio.multiTargetChannel = 149;
        radio.com.sc_ic.ic_channels[149].ic_freq = 5745;
        radio.com.sc_ic.ic_channels[149].number = 149;
        radio.failMultiPhyWidth = -1;
        radio.settle();
        radio.expect({});
        assert(!radio.awdlBound && !radio.awdlMultiActive && !radio.awdlFaults);
        assert(radio.awdlMultiPhyUncertainGen == radio.com.sc_generation);
        assert(radio.awdlMultiFallbacks == 1 && !strcmp(radio.awdlMultiState, "phy-uncertain"));
        // Next settle binds shared-PHY on station ch 48 cleanly.
        radio.settle();
        radio.expect({MacAdd, Bind, TxSetup, TxTick});
        assert(radio.awdlBound && !radio.awdlMultiActive && radio.com.sc_awdl_channel == 48);
        assert(radio.stage("shared-phy-tx-rx") && !radio.awdlFaults);
    }
    {
        // Dual-PHY binding error -> rolls back listener MAC and falls back to
        // shared-PHY on ch 48 without faulting Wi-Fi.
        ItlIwm radio(true);
        radio.awdlMultiEnabled = true;
        radio.homeChannel = 48;
        radio.stationChannel = 48;
        radio.multiTargetChannel = 149;
        radio.com.sc_ic.ic_channels[149].ic_freq = 5745;
        radio.com.sc_ic.ic_channels[149].number = 149;
        radio.failAt = Bind;
        radio.settle();
        radio.expect({MacAdd, Bind, MacRemove});
        assert(!radio.awdlBound && !radio.awdlMacAdded && !radio.awdlMultiActive && !radio.awdlFaults);
        assert(radio.awdlMultiBindFailedGen == radio.com.sc_generation);
        assert(radio.awdlMultiFallbacks == 1 && !strcmp(radio.awdlMultiState, "bind-failed"));
        radio.failAt = NoEvent;
        radio.events.clear();
        radio.settle();
        radio.expect({MacAdd, Bind, TxSetup, TxTick});
        assert(radio.awdlBound && !radio.awdlMultiActive && radio.com.sc_awdl_channel == 48);
        assert(radio.stage("shared-phy-tx-rx") && !radio.awdlFaults);
    }
    {
        // Dual-PHY when AP is ALREADY on ch 149 -> uses shared-PHY directly.
        ItlIwm radio(true);
        radio.awdlMultiEnabled = true;
        radio.homeChannel = 149;
        radio.stationChannel = 149;
        radio.multiTargetChannel = 149;
        radio.settle();
        radio.expect({MacAdd, Bind, TxSetup, TxTick});
        assert(radio.awdlBound && !radio.awdlMultiActive && radio.com.sc_awdl_channel == 149);
        assert(radio.awdlPhy == IWM_FW_CMD_ID_AND_COLOR(0, 3));
        assert(radio.stage("shared-phy-tx-rx") && !strcmp(radio.awdlMultiState, "same-as-station"));
        assert(radio.multiPhyUpdateCalls == 0);
    }
    {
        // Policy helper unit tests for dual-PHY AWDL-off grace & park decisions.
        using ItlIwmAWDL::MultiOffAction;
        using ItlIwmAWDL::multiOffDecision;
        using ItlIwmAWDL::multiOffGraceUS;
        assert(multiOffDecision(false, true, false, true, false, 9000000, 1000000) == MultiOffAction::Keep);
        assert(multiOffDecision(true, false, false, true, false, 9000000, 1000000) == MultiOffAction::Keep);
        assert(multiOffDecision(true, true, true, true, false, 9000000, 1000000) == MultiOffAction::Keep);
        assert(multiOffDecision(true, true, false, false, false, 100, 0) == MultiOffAction::Park);
        assert(multiOffDecision(true, true, false, true, true, 9000000, 1000000) == MultiOffAction::WaitGrace);
        assert(multiOffDecision(true, true, false, true, false, 1000000 + multiOffGraceUS - 1, 1000000) ==
               MultiOffAction::WaitGrace);
        assert(multiOffDecision(true, true, false, true, false, 1000000 + multiOffGraceUS, 1000000) ==
               MultiOffAction::Park);
    }
    {
        // Dual-PHY AWDL-off: boot with AWDL off parks immediately without binding
        // phyctxt[1]; after the link has settled (>= 5 s), flipping AWDL on binds
        // immediately with 0 ms extra settle.
        itlAWDLSyncOn = 0;
        ItlIwm radio(true);
        radio.awdlMultiEnabled = true;
        radio.awdlVht80 = true;
        radio.awdlMimo2x2 = true;
        radio.homeChannel = 48;
        radio.stationChannel = 48;
        radio.bss.ni_chw = IEEE80211_CHAN_WIDTH_160;
        radio.multiTargetChannel = 149;
        radio.com.sc_ic.ic_channels[149].ic_freq = 5745;
        radio.com.sc_ic.ic_channels[149].number = 149;
        radio.iwm_awdl_tick();
        radio.expect({});
        assert(!radio.awdlBound && !radio.awdlMultiActive && radio.awdlMultiOffParked);
        assert(radio.stage("awdl-off") && !strcmp(radio.awdlMultiState, "awdl-off"));
        assert(radio.awdlTimer == 250 && radio.awdlMultiOffRemoves == 0);
        // Stay parked past settleUS, then macOS turns AWDL on -> instant bind.
        fakeTime += ItlIwmAWDL::settleUS;
        itlAWDLSyncOn = 1;
        radio.iwm_awdl_tick();
        radio.expect({MacAdd, Bind, TxSetup, TxTick});
        assert(radio.awdlBound && radio.awdlMultiActive && !radio.awdlMultiOffParked);
        assert(radio.awdlMultiOffWakes == 1 && radio.awdlMultiAdds == 1 && radio.awdlMultiWidth == 80);
        assert(radio.stage("multi-phy-tx-rx") && !strcmp(radio.awdlMultiState, "own-channel"));

        // Brief 0 -> 1 glitch (< 2 s grace) must NOT tear down binding[1].
        radio.events.clear();
        itlAWDLSyncOn = 0;
        radio.iwm_awdl_tick();
        assert(radio.awdlBound && radio.awdlMultiActive && !radio.awdlMultiOffParked);
        fakeTime += ItlIwmAWDL::multiOffGraceUS - 1;
        radio.iwm_awdl_tick();
        assert(radio.awdlBound && radio.awdlMultiActive && !radio.awdlMultiOffParked);
        itlAWDLSyncOn = 1;
        radio.iwm_awdl_tick();
        assert(radio.awdlBound && radio.awdlMultiActive && radio.awdlMultiOffRemoves == 0);

        // Recent data holds off teardown even past grace; once quiet for 2 s,
        // binding[1] is cleanly removed and parked in awdl-off.
        radio.events.clear();
        itlAWDLSyncOn = 0;
        radio.awdlTx.lastData = fakeTime;
        radio.iwm_awdl_tick();
        fakeTime += ItlIwmAWDL::multiOffGraceUS;
        radio.awdlBigRxUS = fakeTime - 1000; // still active RX
        radio.iwm_awdl_tick();
        assert(radio.awdlBound && radio.awdlMultiActive && !radio.awdlMultiOffParked);
        // Now go quiet: 1 us before grace expires it is still bound, then at
        // full grace (2 s after last active RX tick) it tears down and parks.
        fakeTime += ItlIwmAWDL::multiOffGraceUS - 1;
        radio.iwm_awdl_tick();
        assert(radio.awdlBound && radio.awdlMultiActive && !radio.awdlMultiOffParked);
        fakeTime += 1;
        radio.events.clear();
        radio.iwm_awdl_tick();
        radio.expect({TxTeardown, Unbind, MacRemove, TxReset});
        assert(!radio.awdlBound && !radio.awdlMultiActive && radio.awdlMultiOffParked);
        assert(radio.stage("awdl-off") && !strcmp(radio.awdlMultiState, "awdl-off"));
        assert(radio.awdlMultiOffRemoves == 1 && radio.awdlTimer == 250);

        // Wake back up from awdl-off -> 0 ms settle immediate rebuild!
        radio.events.clear();
        itlAWDLSyncOn = 1;
        radio.iwm_awdl_tick();
        radio.expect({MacAdd, Bind, TxSetup, TxTick});
        assert(radio.awdlBound && radio.awdlMultiActive && !radio.awdlMultiOffParked);
        assert(radio.awdlMultiOffWakes == 2 && radio.awdlMultiAdds == 2);
        assert(radio.stage("multi-phy-tx-rx") && !strcmp(radio.awdlMultiState, "own-channel"));
        assert(!radio.awdlFaults);
    }
    {
        // Dual-PHY AWDL-off: waking BEFORE initial association settleUS still
        // respects the remaining association settle time.
        itlAWDLSyncOn = 0;
        ItlIwm radio(true);
        radio.awdlMultiEnabled = true;
        radio.homeChannel = 48;
        radio.stationChannel = 48;
        radio.multiTargetChannel = 149;
        radio.com.sc_ic.ic_channels[149].ic_freq = 5745;
        radio.com.sc_ic.ic_channels[149].number = 149;
        radio.iwm_awdl_tick();
        assert(radio.awdlMultiOffParked && radio.stage("awdl-off"));
        fakeTime += 1000000; // only 1 s since association (< 5 s)
        itlAWDLSyncOn = 1;
        radio.iwm_awdl_tick();
        radio.expect({});
        assert(!radio.awdlBound && !radio.awdlMultiOffParked && radio.stage("settling"));
        fakeTime += ItlIwmAWDL::settleUS - 1000000;
        radio.iwm_awdl_tick();
        radio.expect({MacAdd, Bind, TxSetup, TxTick});
        assert(radio.awdlBound && radio.awdlMultiActive);
    }
    {
        // -itlawdliwmnooff (awdlHonorOff = false) keeps binding[1] active even
        // when itlAWDLSyncOn == 0, and shared-PHY does not park when off.
        itlAWDLSyncOn = 0;
        ItlIwm radio(true);
        radio.awdlMultiEnabled = true;
        radio.awdlHonorOff = false;
        radio.homeChannel = 48;
        radio.stationChannel = 48;
        radio.multiTargetChannel = 149;
        radio.com.sc_ic.ic_channels[149].ic_freq = 5745;
        radio.com.sc_ic.ic_channels[149].number = 149;
        radio.settle();
        radio.expect({MacAdd, Bind, TxSetup, TxTick});
        assert(radio.awdlBound && radio.awdlMultiActive && !radio.awdlMultiOffParked);
        itlAWDLSyncOn = 1;
    }
    std::puts("iwm AWDL settle, RX/TX ordering, rebinding and firmware fault latch passed (host mocks)");
}
