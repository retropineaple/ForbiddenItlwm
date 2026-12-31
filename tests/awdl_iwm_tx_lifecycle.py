"""Exercise production iwm teardown and completion with mocked firmware and ring state."""

from pathlib import Path
import subprocess
import tempfile


root = Path(__file__).resolve().parents[1]
source = (root / "itlwm/hal_iwm/mac80211.cpp").read_text()
itliwm_source = (root / "itlwm/hal_iwm/ItlIwm.cpp").read_text()


def body_from(text, name):
    start = text.index("{", text.index("\n" + name + "("))
    end = start + 1
    depth = 1
    while depth:
        depth += (text[end] == "{") - (text[end] == "}")
        end += 1
    return text[start:end]


def body(name):
    return body_from(source, name)


program = r'''
#include <cassert>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <vector>

enum { IWM_TX_RING_COUNT = 256, IWM_FIRST_AGG_TX_QUEUE = 10, kAwdlBaTid = 7,
       kIwmAwdlTxQueue = IWM_FIRST_AGG_TX_QUEUE + 6, kIwmAwdlAggQueue = IWM_FIRST_AGG_TX_QUEUE + kAwdlBaTid,
       kIwmAwdlPeerStaId = 3, IWM_MONITOR_STA_ID = 2,
       IWM_MAX_TID_COUNT = 8, IWM_SCD_CFG_DISABLE_QUEUE = 0, IWM_SCD_QUEUE_CFG = 29,
       IWM_REMOVE_STA = 25, IWM_ADD_STA = 0x18, IWM_STA_MODE_MODIFY = 1,
       IWM_STA_MODIFY_TID_DISABLE_TX = 2, IWM_STA_MODIFY_ADD_BA_TID = 8,
       IWM_STA_MODIFY_REMOVE_BA_TID = 16, IWM_ADD_STA_SUCCESS = 1,
       IWM_ADD_STA_STATUS_MASK = 0xf, IWM_ADD_STA_BAID_VALID_MASK = 0x80,
       IWM_ADD_STA_BAID_MASK = 0x70, IWM_ADD_STA_BAID_SHIFT = 4,
       IWM_STA_FLG_DISABLE_TX = 16, IWM_STA_LINK = 0, IWM_UCODE_TLV_API_STA_TYPE = 1,
       IWM_CMD_ASYNC = 1,
       IWM_TX_STATUS_SUCCESS = 1, IWM_TX_STATUS_DIRECT_DONE = 2,
       IWM_TX_STATUS_MSK = 0xff, Flush = 1, Reset = 3,
       ETHER_ADDR_LEN = 6, MBUF_DONTWAIT = 1, MBUF_WAITOK = 0 };
using mbuf_t = void *;
static void mbuf_freem(mbuf_t) {}
namespace ItlAWDL {
static constexpr uint8_t kIwmRxAwdlBssid[6] = {0x00, 0x25, 0x00, 0xff, 0x94, 0x73};
static constexpr size_t kAddbaResponseLength = 33;
struct AddbaRequest {
    uint8_t peer[6] = {};
    uint8_t tid = 0;
    uint16_t ssn = 0;
    uint16_t window = 64;
};
template <typename T>
struct RxReorderBuffer {
    bool active = false;
    uint8_t baid = 0xff;
    uint8_t tid = 0;
    uint16_t ssn = 0;
    uint16_t window = 0;
    unsigned startCalls = 0, resetCalls = 0;
    template <typename F>
    void start(uint8_t b, uint8_t t, uint16_t s, uint16_t w, F) {
        active = true; baid = b; tid = t; ssn = s; window = w; ++startCalls;
    }
    template <typename F>
    void reset(F) {
        active = false; baid = 0xff; tid = 0; ssn = 0; window = 0; ++resetCalls;
    }
};
static size_t buildAddbaRequest(uint8_t *buf, size_t len, const uint8_t *, const uint8_t *,
                                const uint8_t *, uint8_t, uint8_t, uint16_t, uint16_t,
                                uint16_t, bool) {
    if (len < 33) return 0;
    memset(buf, 0, 33);
    return 33;
}
static size_t buildAddbaResponse(uint8_t *buf, size_t len, const AddbaRequest &,
                                 const uint8_t *, uint16_t, uint16_t, bool) {
    if (len < kAddbaResponseLength) return 0;
    memset(buf, 0, kAddbaResponseLength);
    return kAddbaResponseLength;
}
}
static int mbuf_allocpacket(int, size_t, unsigned *, mbuf_t *out) {
    static int dummy = 0;
    *out = &dummy;
    return 0;
}
static void mbuf_copyback(mbuf_t, size_t, size_t, const void *, int) {}
static void mbuf_pkthdr_setlen(mbuf_t, size_t) {}
struct iwm_scd_txq_cfg_cmd { uint8_t scd_queue, enable, sta_id, tid; };
struct iwm_rm_sta_cmd { uint8_t sta_id; };
struct iwm_add_sta_cmd_v7 {
    uint8_t sta_id;
    uint32_t mac_id_n_color;
    uint8_t add_modify;
    uint8_t modify_mask;
    uint16_t tid_disable_tx;
    uint8_t add_immediate_ba_tid;
    uint16_t add_immediate_ba_ssn;
    uint16_t rx_ba_window;
    uint8_t remove_immediate_ba_tid;
    uint32_t station_flags_msk;
    uint32_t station_flags;
};
struct iwm_add_sta_cmd {
    uint8_t sta_id;
    uint32_t mac_id_n_color;
    uint8_t add_modify;
    uint8_t modify_mask;
    uint16_t tid_disable_tx;
    uint8_t add_immediate_ba_tid;
    uint16_t add_immediate_ba_ssn;
    uint16_t rx_ba_window;
    uint8_t remove_immediate_ba_tid;
    uint32_t station_flags_msk;
    uint32_t station_flags;
    uint8_t station_type;
};
struct iwm_tx_data { bool m = false; uint16_t fc = 0; };
struct iwm_tx_ring {
    int qid = kIwmAwdlTxQueue, cur = 0, tail = 0, queued = 0;
    iwm_tx_data data[IWM_TX_RING_COUNT];
};
struct iwm_softc {
    int sc_generation = 1;
    uint8_t sc_ucode_api[4] = {0xff, 0, 0, 0};
    uint32_t agg_queue_mask = 0;
    uint8_t sc_awdl_addr[6] = {0x02, 0xaa, 0xbb, 0xcc, 0xdd, 0xee};
    iwm_tx_ring txq[20];
};
static bool isset(const uint8_t *a, unsigned i) { return (a[i / 8] & (1U << (i % 8))) != 0; }
struct iwm_agg_tx_status { uint16_t status; };
struct iwm_tx_resp { unsigned ssn; iwm_agg_tx_status status; };
static bool ieee80211_is_data(uint16_t fc) { return (fc & 0x0c) == 0x08; }
static uint32_t iwm_get_scd_ssn(iwm_tx_resp *response) { return response->ssn; }
static unsigned IWM_AGG_SSN_TO_TXQ_IDX(unsigned ssn) { return ssn & 255; }
static iwm_agg_tx_status *iwl_mvm_get_agg_status(iwm_softc *, iwm_tx_resp *response) { return &response->status; }
static uint16_t le16toh(uint16_t value) { return value; }
static uint16_t htole16(uint16_t value) { return value; }
static uint32_t htole32(uint32_t value) { return value; }
static uint64_t g_fakeNowUS = 101;
static uint64_t iwmAwdlTxUptimeUS() { return g_fakeNowUS; }
static bool iwmAwdlHasAddr(const uint8_t *addr) {
    static constexpr uint8_t kZero[ETHER_ADDR_LEN] = {};
    return addr && memcmp(addr, kZero, sizeof(kZero)) != 0;
}

class ItlIwm {
public:
    bool awdlBlocked = false, dmaDetaching = false, awdlBaEnabled = false;
    unsigned awdlEpoch = 1;
    unsigned errorAt = 0, staleAt = 0, blockedAt = 0;
    unsigned freed = 0, resetSlots = 0, rxReorderResets = 0, rateResets = 0;
    std::vector<int> commands;
    struct {
        bool ready = true, halted = false;
        int generation = 1;
        uint64_t lastProgress = 0, lastSync = 0, lastData = 0;
        uint32_t lastStatus = 0, noStatus = 0, ok = 0, failed = 0, dataOK = 0, dataFailed = 0;
        uint32_t aggRuns = 0, aggFrames = 0, aggMax = 0;
        uint32_t txGapCount = 0, txGapOver1ms = 0, txGapOver3ms = 0, txGapOver5ms = 0, txGapMaxUS = 0;
        uint64_t txGapSumUS = 0, txLastSubmitUS = 0;
    } awdlTx;
    bool awdlVht80Active = false;
    bool awdlBaAccepted = false, awdlBaTried = false, awdlBaStaApplied = false;
    bool awdlBaTxDelbaPending = false;
    uint32_t awdlBaTxDelbaRecoveries = 0;
    uint32_t awdlBaAttempts = 0, awdlBaBlock = 0, awdlBaAnswers = 0, awdlBaStatus = 0;
    uint32_t awdlBaCalls = 0, awdlBaErrors = 0;
    uint8_t awdlBaToken = 0;
    int awdlBaLastErr = 0;
    uint64_t awdlBaNextTryUS = 0;
    bool awdlStandaloneBound = false;
    static constexpr unsigned kIwmAwdlRxBaMaxSlots = 4;
    struct AwdlRxBaSlot {
        bool applied = false;
        uint8_t tid = 0;
        uint8_t baid = 0xff;
        uint16_t ssn = 0;
        uint64_t lastUsedUS = 0;
        ItlAWDL::RxReorderBuffer<mbuf_t> reorder = {};
    };
    bool awdlPeerStaCreated = false, awdlAggQueueEnabled = false, awdlBaTidChosen = false;
    uint8_t awdlPeerStaAddr[6] = {};
    uint64_t awdlPeerStaLastDataUS = 0;
    uint64_t awdlPeerStaLastBigUS = 0;
    bool awdlPeerStaSwitchPending = false, awdlPeerStaSwitching = false;
    uint8_t awdlPeerStaSwitchAddr[6] = {};
    uint8_t awdlPinCandAddr[6] = {};
    uint32_t awdlPinCandCount = 0;
    uint32_t awdlPeerStaSwitches = 0;
    bool awdlPeerHwPauseEnabled = true;
    bool awdlPeerTxPaused = false;
    uint32_t awdlPeerTxHwPauses = 0, awdlPeerTxHwResumes = 0, awdlPeerTxHwPauseErrors = 0;
    uint16_t awdlBaPeerWindow = 0;
    std::vector<uint32_t> pauseFlagsHistory;
    uint32_t statusCmdOverride = IWM_ADD_STA_SUCCESS;
    uint8_t awdlAwSyncAddr[6] = {};
    unsigned baSubmits = 0;
    unsigned pinPeerCalls = 0;
    uint8_t lastPinnedPeer[6] = {};
    bool lastPinnedForce = false;
    bool awSyncWaitHold = false;
    bool lastAwSyncWaitAllowAway = true;
    bool awdlRxBaEnabled = true, awdlRxReorderEnabled = true;
    bool awdlRxBaPending = false, awdlRxBaApplied = false;
    ItlAWDL::AddbaRequest awdlRxBaReq = {};
    AwdlRxBaSlot awdlRxBaSlots[kIwmAwdlRxBaMaxSlots] = {};
    uint8_t awdlRxBaTid = 0, awdlRxBaBaid = 0xff;
    uint16_t awdlRxBaSeq = 0, awdlRxBaSsn = 0;
    uint32_t awdlRxBaAnswers = 0, awdlRxBaErrors = 0, awdlRxBaResult = 0;
    uint8_t nextBaid = 1;
    std::vector<uint8_t> addedBaTids, removedBaTids;
    uint8_t awdlBaTidActive = kAwdlBaTid;
    int awdlAggQueue = kIwmAwdlAggQueue;
    uint32_t awdlAggQueueResult = 0;
    unsigned awdlBaSeq = 0, awdlBaStartSeq = 0;
    bool awdlLqArmed = false, awdlLqApplied = false;
    bool awdlResyncOnSwitch = false;
    bool awdlTxNoPause = false;
    uint64_t awdlDataPeerPinnedUS = 0, awdlAwSyncHeardUS = 0, awdlBigTxUS = 0;
    struct {
        bool knownFlag = true;
        bool known() const { return knownFlag; }
        void reset() { knownFlag = false; }
    } awdlAwSyncSched;
    struct {
        unsigned resets = 0;
        void resetState() { ++resets; }
    } awdlAwSyncGate;
    struct {
        unsigned windowClears = 0;
        void clearWindow() { ++windowClears; }
    } awdlRateStepper;
    struct {
        unsigned clears = 0;
        void clear() { ++clears; }
    } awdlDataActivity;
    struct {
        unsigned resets = 0;
        void reset() { ++resets; }
    } awdlSyncSched;
    bool awdlUmiInFlight = false;
    int awdlUmiInFlightSlot = -1;
    uint8_t awdlUmiInFlightPeer[6] = {};
    unsigned umiDoneCalls = 0, umiDoneAcked = 0, umiDoneFailed = 0;
    unsigned electionResets = 0;
    uint32_t awdlMacIdColor = 0;
    uint64_t awdlLastCompleteUS = 0;
    int iwm_awdl_tx_teardown(iwm_softc *);
    int iwm_awdl_ba_tx_delba_recover(iwm_softc *);
    int iwm_awdl_peer_sta_switch(iwm_softc *);
    int iwm_awdl_ba_request(iwm_softc *);
    void iwm_awdl_peer_tx_pause_step(iwm_softc *, bool wantPause);
    int iwm_awdl_rxba_tick(iwm_softc *);
    void iwm_awdl_tx_reset();
    int iwm_awdl_ensure_peer_sta(iwm_softc *, const uint8_t *peer) {
        if (!awdlPeerStaCreated) {
            awdlPeerStaCreated = true;
            memcpy(awdlPeerStaAddr, peer, 6);
            awdlPeerStaLastDataUS = g_fakeNowUS;
            awdlPeerStaLastBigUS = 0;
        }
        return memcmp(awdlPeerStaAddr, peer, 6) == 0 ? 0 : EBUSY;
    }
    void iwm_awdl_umi_done(bool acked) {
        if (!awdlUmiInFlight) return;
        awdlUmiInFlight = false;
        awdlUmiInFlightSlot = -1;
        ++umiDoneCalls;
        ++(acked ? umiDoneAcked : umiDoneFailed);
    }
    void iwm_awdl_election_reset() { ++electionResets; }
    void iwm_aw_sync_pin_peer(const uint8_t *peer, uint64_t, bool force = false, bool = false) {
        ++pinPeerCalls;
        memcpy(lastPinnedPeer, peer, 6);
        lastPinnedForce = force;
        memcpy(awdlAwSyncAddr, peer, 6);
        awdlDataPeerPinnedUS = g_fakeNowUS;
    }
    void iwm_awdl_rx_reorder_reset() { ++rxReorderResets; }
    void iwm_awdl_rate_reset() { ++rateResets; }
    void iwm_awdl_tx_complete(iwm_softc *, iwm_tx_resp *, uint8_t, int, uint8_t);
    bool iwm_aw_sync_wait(uint64_t, uint64_t *, bool = true, bool allowAwayPause = false) {
        lastAwSyncWaitAllowAway = allowAwayPause;
        return awSyncWaitHold;
    }
    int iwm_awdl_tx_submit(iwm_softc *, mbuf_t, const uint8_t *) {
        ++baSubmits;
        return 0;
    }
    int command(iwm_softc *sc, int kind) {
        commands.push_back(kind);
        if (staleAt == commands.size()) {
            ++awdlEpoch;
            ++sc->sc_generation;
        }
        if (blockedAt == commands.size())
            awdlBlocked = true;
        return errorAt == commands.size() ? EIO : 0;
    }
    int iwm_flush_tx_path(iwm_softc *sc, unsigned mask) {
        assert(mask == (1U << kIwmAwdlTxQueue) || mask == (1U << kIwmAwdlAggQueue) ||
               mask == ((1U << kIwmAwdlTxQueue) | (1U << kIwmAwdlAggQueue)));
        return command(sc, Flush);
    }
    int iwm_send_cmd_pdu(iwm_softc *sc, int kind, int, unsigned length, void *data) {
        if (kind == IWM_SCD_QUEUE_CFG) {
            auto *cfg = static_cast<iwm_scd_txq_cfg_cmd *>(data);
            assert(length == sizeof(*cfg) && cfg->enable == IWM_SCD_CFG_DISABLE_QUEUE);
            assert((cfg->scd_queue == kIwmAwdlTxQueue && cfg->sta_id == IWM_MONITOR_STA_ID) ||
                   (cfg->scd_queue == kIwmAwdlAggQueue && cfg->sta_id == kIwmAwdlPeerStaId));
        } else if (kind == IWM_ADD_STA) {
            assert(length == sizeof(iwm_add_sta_cmd));
            auto *sta = static_cast<iwm_add_sta_cmd *>(data);
            if (sta->modify_mask == IWM_STA_MODIFY_REMOVE_BA_TID)
                removedBaTids.push_back(sta->remove_immediate_ba_tid);
            if (sta->modify_mask == 0 && sta->station_flags_msk == IWM_STA_FLG_DISABLE_TX)
                pauseFlagsHistory.push_back(sta->station_flags);
        } else {
            auto *sta = static_cast<iwm_rm_sta_cmd *>(data);
            assert(kind == IWM_REMOVE_STA && length == sizeof(*sta) &&
                   (sta->sta_id == IWM_MONITOR_STA_ID || sta->sta_id == kIwmAwdlPeerStaId));
        }
        return command(sc, kind);
    }
    int iwm_send_cmd_pdu_status(iwm_softc *sc, int kind, unsigned length, void *data, uint32_t *status) {
        assert(kind == IWM_ADD_STA && length == sizeof(iwm_add_sta_cmd));
        auto *sta = static_cast<iwm_add_sta_cmd *>(data);
        if (sta->modify_mask == IWM_STA_MODIFY_REMOVE_BA_TID) {
            removedBaTids.push_back(sta->remove_immediate_ba_tid);
            *status = IWM_ADD_STA_SUCCESS;
        } else if (sta->modify_mask == IWM_STA_MODIFY_ADD_BA_TID) {
            addedBaTids.push_back(sta->add_immediate_ba_tid);
            *status = IWM_ADD_STA_SUCCESS | IWM_ADD_STA_BAID_VALID_MASK | uint32_t((nextBaid++ & 7U) << IWM_ADD_STA_BAID_SHIFT);
        } else {
            if (sta->modify_mask == 0 && sta->station_flags_msk == IWM_STA_FLG_DISABLE_TX)
                pauseFlagsHistory.push_back(sta->station_flags);
            *status = statusCmdOverride;
        }
        return command(sc, kind);
    }
    void iwm_reset_tx_ring(iwm_softc *sc, iwm_tx_ring *ring) {
        assert(ring == &sc->txq[kIwmAwdlTxQueue] || ring == &sc->txq[kIwmAwdlAggQueue]);
        assert(command(sc, Reset) == 0);
    }
    void iwm_reset_sched(iwm_softc *, int qid, int, uint8_t sta) {
        assert((qid == kIwmAwdlTxQueue && sta == IWM_MONITOR_STA_ID) ||
               (qid == kIwmAwdlAggQueue && sta == kIwmAwdlPeerStaId));
        ++resetSlots;
    }
    void iwm_txd_done(iwm_softc *, iwm_tx_data *entry) {
        assert(entry->m);
        entry->m = false;
        ++freed;
    }
};
'''
program += "static bool iwm_txq_advance_valid(const iwm_tx_ring *ring, int idx)\n" + body("iwm_txq_advance_valid")
program += "\nint ItlIwm::iwm_awdl_tx_teardown(iwm_softc *sc)\n" + body("iwm_awdl_tx_teardown")
program += "\nint ItlIwm::iwm_awdl_ba_tx_delba_recover(iwm_softc *sc)\n" + body("iwm_awdl_ba_tx_delba_recover")
program += "\nint ItlIwm::iwm_awdl_peer_sta_switch(iwm_softc *sc)\n" + body("iwm_awdl_peer_sta_switch")
program += "\nint ItlIwm::iwm_awdl_ba_request(iwm_softc *sc)\n" + body("iwm_awdl_ba_request")
program += "\nvoid ItlIwm::iwm_awdl_peer_tx_pause_step(iwm_softc *sc, bool wantPause)\n" + body("iwm_awdl_peer_tx_pause_step")
program += "\nint ItlIwm::iwm_awdl_rxba_tick(iwm_softc *sc)\n" + body("iwm_awdl_rxba_tick")
program += "\nvoid ItlIwm::iwm_awdl_tx_reset()\n" + body("iwm_awdl_tx_reset")
program += ("\nvoid ItlIwm::iwm_awdl_tx_complete(iwm_softc *sc, iwm_tx_resp *response, uint8_t index,\n"
            "    int qid, uint8_t staId)\n"
            + body("iwm_awdl_tx_complete"))
program += r'''

int main() {
    {
        ItlIwm driver;
        iwm_softc sc;
        assert(driver.iwm_awdl_tx_teardown(&sc) == 0);
        assert((driver.commands == std::vector<int>{Flush, IWM_SCD_QUEUE_CFG, IWM_REMOVE_STA, Reset}));
        assert(!driver.awdlTx.ready && driver.awdlTx.generation == -1);
        assert(driver.iwm_awdl_tx_teardown(&sc) == 0 && driver.commands.size() == 4);
    }
    for (unsigned step = 1; step <= 3; ++step) {
        for (unsigned mode = 0; mode < 3; ++mode) {
            ItlIwm driver;
            iwm_softc sc;
            if (mode == 0) driver.errorAt = step;
            if (mode == 1) driver.staleAt = step;
            if (mode == 2) driver.blockedAt = step;
            assert(driver.iwm_awdl_tx_teardown(&sc) == (mode == 0 ? EIO : ECANCELED));
            assert(driver.commands.size() == step && !driver.awdlTx.ready);
        }
    }
    {
        ItlIwm driver;
        iwm_softc sc;
        auto &ring = sc.txq[kIwmAwdlTxQueue];
        ring.tail = 254;
        ring.cur = 2;
        ring.queued = 4;
        for (unsigned slot : {254, 255, 0, 1})
            ring.data[slot] = {true, 0x08};
        iwm_tx_resp response{3, {IWM_TX_STATUS_SUCCESS}};
        driver.iwm_awdl_tx_complete(&sc, &response, 0, kIwmAwdlTxQueue, IWM_MONITOR_STA_ID);
        assert(ring.queued == 4 && driver.freed == 0);
        response.ssn = 257;
        driver.iwm_awdl_tx_complete(&sc, &response, 0, kIwmAwdlTxQueue, IWM_MONITOR_STA_ID);
        assert(ring.tail == 1 && ring.queued == 1 && driver.freed == 3 && driver.resetSlots == 3);
        assert(driver.awdlTx.dataOK == 1 && driver.awdlTx.noStatus == 2 && driver.awdlTx.lastProgress == 101);
        driver.iwm_awdl_tx_complete(&sc, &response, 0, kIwmAwdlTxQueue, IWM_MONITOR_STA_ID);
        assert(driver.freed == 3);
        response = {258, {0x86}};
        driver.iwm_awdl_tx_complete(&sc, &response, 1, kIwmAwdlTxQueue, IWM_MONITOR_STA_ID);
        assert(ring.queued == 0 && driver.freed == 4 && driver.awdlTx.dataFailed == 1 && !driver.awdlTx.lastProgress);
    }
    {
        ItlIwm driver;
        iwm_softc sc;
        driver.awdlPeerStaCreated = true;
        driver.awdlRxBaApplied = true;
        driver.awdlRxBaTid = 0;
        driver.awdlRxBaBaid = 2;
        driver.awdlRxBaSlots[0].applied = true;
        driver.awdlRxBaSlots[0].tid = 0;
        driver.awdlRxBaSlots[0].baid = 2;
        assert(driver.iwm_awdl_tx_teardown(&sc) == 0);
        assert((driver.commands == std::vector<int>{
            Flush, IWM_ADD_STA, IWM_REMOVE_STA, Reset, IWM_SCD_QUEUE_CFG, IWM_REMOVE_STA, Reset}));
        assert(!driver.awdlPeerStaCreated && !driver.awdlRxBaApplied && driver.awdlRxBaBaid == 0xff);
        assert(!driver.awdlRxBaSlots[0].applied && driver.awdlRxBaSlots[0].baid == 0xff);
    }
    {
        // TX DELBA safe recovery: Flush agg queue -> TID_DISABLE_TX -> SCD_CFG_DISABLE_QUEUE -> Reset ring.
        // Peer station (sta_id 3) and inbound RX BA session MUST remain intact.
        ItlIwm driver;
        iwm_softc sc;
        driver.awdlBaEnabled = true;
        driver.awdlBaAccepted = true;
        driver.awdlBaStaApplied = true;
        driver.awdlBaTried = true;
        driver.awdlBaAttempts = 3;
        driver.awdlBaNextTryUS = 999999;
        driver.awdlBaSeq = 42;
        driver.awdlPeerStaCreated = true;
        driver.awdlAggQueueEnabled = true;
        driver.awdlRxBaApplied = true;
        driver.awdlRxBaTid = 0;
        driver.awdlRxBaBaid = 2;
        driver.awdlBaTxDelbaPending = true;
        assert(driver.iwm_awdl_ba_tx_delba_recover(&sc) == 0);
        assert((driver.commands == std::vector<int>{Flush, IWM_ADD_STA, IWM_SCD_QUEUE_CFG, Reset}));
        assert(!driver.awdlBaAccepted && !driver.awdlBaStaApplied && !driver.awdlAggQueueEnabled);
        assert(!driver.awdlBaTried && driver.awdlBaAttempts == 0 && driver.awdlBaNextTryUS == g_fakeNowUS + 500000ULL);
        assert(driver.awdlBaSeq == 0 && !driver.awdlBaTxDelbaPending && driver.awdlBaTxDelbaRecoveries == 1);
        assert(driver.awdlRateStepper.windowClears == 1);
        assert(driver.awdlPeerStaCreated && driver.awdlRxBaApplied && driver.awdlRxBaBaid == 2);
    }
    for (unsigned step = 1; step <= 3; ++step) {
        for (unsigned mode = 0; mode < 3; ++mode) {
            ItlIwm driver;
            iwm_softc sc;
            driver.awdlBaEnabled = true;
            driver.awdlBaAccepted = true;
            driver.awdlBaStaApplied = true;
            driver.awdlPeerStaCreated = true;
            driver.awdlAggQueueEnabled = true;
            driver.awdlBaTxDelbaPending = true;
            if (mode == 0) driver.errorAt = step;
            if (mode == 1) driver.staleAt = step;
            if (mode == 2) driver.blockedAt = step;
            assert(driver.iwm_awdl_ba_tx_delba_recover(&sc) == (mode == 0 ? EIO : ECANCELED));
            assert(driver.commands.size() == step && !driver.awdlBaAccepted && !driver.awdlBaStaApplied);
        }
    }
    {
        // TX DELBA before agg queue was enabled: resets negotiation without issuing firmware commands.
        ItlIwm driver;
        iwm_softc sc;
        driver.awdlBaEnabled = true;
        driver.awdlBaAccepted = true;
        driver.awdlBaTxDelbaPending = true;
        assert(driver.iwm_awdl_ba_tx_delba_recover(&sc) == 0);
        assert(driver.commands.empty());
        assert(!driver.awdlBaAccepted && !driver.awdlBaTxDelbaPending && driver.awdlBaTxDelbaRecoveries == 1);
    }
    {
        // Idle passing neighbour (sync known, but no unicast data / inbound ADDBA
        // pinned) must NOT be probed with ADDBA when -itlawdlresync is enabled,
        // preventing bystanders from seizing sta_id=3.
        ItlIwm driver;
        iwm_softc sc;
        g_fakeNowUS = 50000000ULL;
        driver.awdlBaEnabled = true;
        driver.awdlResyncOnSwitch = true;
        driver.awdlAwSyncSched.knownFlag = true;
        const uint8_t neighbour[6] = {0xee, 0x0d, 0xf7, 0x20, 0x46, 0xed};
        memcpy(driver.awdlAwSyncAddr, neighbour, sizeof(neighbour));
        assert(driver.iwm_awdl_ba_request(&sc) == 0);
        assert(driver.baSubmits == 0 && !driver.awdlBaTried && driver.awdlBaBlock == 4);

        // Stale pin (>10 s old) also does not probe idle neighbours.
        driver.awdlDataPeerPinnedUS = g_fakeNowUS - 15000000ULL;
        assert(driver.iwm_awdl_ba_request(&sc) == 0);
        assert(driver.baSubmits == 0 && !driver.awdlBaTried && driver.awdlBaBlock == 4);

        // Fresh small-packet pin WITHOUT recent big TX must NOT send ADDBA.
        driver.awdlDataPeerPinnedUS = g_fakeNowUS - 100000ULL;
        driver.awdlBigTxUS = 0;
        assert(driver.iwm_awdl_ba_request(&sc) == 0);
        assert(driver.baSubmits == 0 && !driver.awdlBaTried && driver.awdlBaBlock == 4);

        // Once a recent big TX (>=500B) is recorded, ADDBA request is sent.
        driver.awdlBigTxUS = g_fakeNowUS - 100000ULL;
        assert(driver.iwm_awdl_ba_request(&sc) == 0);
        assert(driver.baSubmits == 1 && driver.awdlBaTried && driver.awdlBaBlock == 0);

        // Retry after 300 ms passes allowAwayPause=!awdlTxNoPause (true) to iwm_aw_sync_wait.
        g_fakeNowUS += 400000ULL;
        assert(driver.iwm_awdl_ba_request(&sc) == 0);
        assert(driver.baSubmits == 2 && driver.lastAwSyncWaitAllowAway);

        // When awdlTxNoPause is true, allowAwayPause is false.
        driver.awdlTxNoPause = true;
        g_fakeNowUS += 400000ULL;
        assert(driver.iwm_awdl_ba_request(&sc) == 0);
        assert(driver.baSubmits == 3 && !driver.lastAwSyncWaitAllowAway);
        driver.awdlTxNoPause = false;

        // After idle TX DELBA recovery on a live peer station (pin aged out),
        // awdlPeerStaCreated alone must NOT spam ADDBA requests in an idle loop;
        // ADDBA resumes only once unicast data re-pins the peer.
        driver.awdlDataPeerPinnedUS = 0;
        driver.awdlPeerStaCreated = true;
        g_fakeNowUS += 400000ULL;
        assert(driver.iwm_awdl_ba_request(&sc) == 0);
        assert(driver.baSubmits == 3 && driver.awdlBaBlock == 4);

        // Pending or active peer-STA switch also blocks ADDBA requests.
        driver.awdlDataPeerPinnedUS = g_fakeNowUS - 100000ULL;
        driver.awdlBigTxUS = g_fakeNowUS - 100000ULL;
        driver.awdlPeerStaSwitchPending = true;
        assert(driver.iwm_awdl_ba_request(&sc) == 0);
        assert(driver.baSubmits == 3 && driver.awdlBaBlock == 4);
        driver.awdlPeerStaSwitchPending = false;
        assert(driver.iwm_awdl_ba_request(&sc) == 0);
        assert(driver.baSubmits == 4);
        g_fakeNowUS = 101;
    }
    {
        // Safe peer-STA migration: Flush -> REMOVE_BA_TID -> TID_DISABLE_TX ->
        // SCD_CFG_DISABLE_QUEUE -> Reset -> REMOVE_STA, then force-pin new peer.
        ItlIwm driver;
        iwm_softc sc;
        const uint8_t oldPeer[6] = {0xee, 0x0d, 0xf7, 0x20, 0x46, 0xed};
        const uint8_t newPeer[6] = {0x72, 0x6d, 0x85, 0xbd, 0x68, 0xce};
        driver.awdlPeerStaCreated = true;
        memcpy(driver.awdlPeerStaAddr, oldPeer, 6);
        memcpy(driver.awdlAwSyncAddr, oldPeer, 6);
        driver.awdlAggQueueEnabled = true;
        driver.awdlBaAccepted = true;
        driver.awdlBaStaApplied = true;
        driver.awdlLqApplied = true;
        driver.awdlRxBaApplied = true;
        driver.awdlRxBaTid = 0;
        driver.awdlRxBaBaid = 2;
        driver.awdlRxBaSlots[0].applied = true;
        driver.awdlRxBaSlots[0].tid = 0;
        driver.awdlRxBaSlots[0].baid = 2;
        // Pending inbound ADDBA Request from newPeer must be preserved across switch.
        driver.awdlRxBaPending = true;
        memcpy(driver.awdlRxBaReq.peer, newPeer, 6);
        driver.awdlPeerStaSwitchPending = true;
        memcpy(driver.awdlPeerStaSwitchAddr, newPeer, 6);
        assert(driver.iwm_awdl_peer_sta_switch(&sc) == 0);
        assert((driver.commands == std::vector<int>{
            Flush, IWM_ADD_STA, IWM_ADD_STA, IWM_SCD_QUEUE_CFG, Reset, IWM_REMOVE_STA}));
        assert(!driver.awdlPeerStaCreated && !driver.awdlAggQueueEnabled && !driver.awdlRxBaApplied);
        assert(!driver.awdlRxBaSlots[0].applied && driver.awdlRxBaSlots[0].baid == 0xff);
        assert(!driver.awdlPeerStaSwitchPending && !driver.awdlPeerStaSwitching);
        assert(!driver.awdlBaAccepted && !driver.awdlBaStaApplied && !driver.awdlLqApplied);
        assert(driver.awdlRxBaPending && memcmp(driver.awdlRxBaReq.peer, newPeer, 6) == 0);
        assert(driver.awdlPeerStaSwitches == 1 && driver.pinPeerCalls == 1 && driver.lastPinnedForce);
        assert(memcmp(driver.lastPinnedPeer, newPeer, 6) == 0);
        assert(driver.awdlRxBaSlots[0].reorder.resetCalls == 1 && driver.rateResets == 1);
        assert((driver.removedBaTids == std::vector<uint8_t>{0}));
    }
    {
        // Multi-TID RX BA in iwm_awdl_rxba_tick: TID 0 + TID 7 coexist without
        // tearing each other down; identical TID+SSN retry only sends response;
        // 5th TID evicts the oldest slot with REMOVE_BA_TID; peer_sta_switch
        // removes all active TID slots.
        ItlIwm driver;
        iwm_softc sc;
        const uint8_t peer[6] = {0x72, 0x6d, 0x85, 0xbd, 0x68, 0xce};
        const uint8_t nextPeer[6] = {0xee, 0x0d, 0xf7, 0x20, 0x46, 0xed};
        auto sendReq = [&](uint8_t tid, uint16_t ssn, uint64_t nowUS) {
            g_fakeNowUS = nowUS;
            driver.awdlRxBaPending = true;
            memcpy(driver.awdlRxBaReq.peer, peer, 6);
            driver.awdlRxBaReq.tid = tid;
            driver.awdlRxBaReq.ssn = ssn;
            driver.awdlRxBaReq.window = 64;
            assert(driver.iwm_awdl_rxba_tick(&sc) == 0);
            assert(!driver.awdlRxBaPending);
        };
        sendReq(0, 10, 1000);
        sendReq(7, 20, 2000);
        assert(driver.awdlRxBaApplied && driver.awdlRxBaAnswers == 2);
        assert(driver.awdlRxBaSlots[0].applied && driver.awdlRxBaSlots[0].tid == 0 && driver.awdlRxBaSlots[0].ssn == 10);
        assert(driver.awdlRxBaSlots[1].applied && driver.awdlRxBaSlots[1].tid == 7 && driver.awdlRxBaSlots[1].ssn == 20);
        assert((driver.addedBaTids == std::vector<uint8_t>{0, 7}));
        assert(driver.removedBaTids.empty());

        // Retry with same TID+SSN: only sends response, no REMOVE or ADD.
        sendReq(0, 10, 3000);
        assert(driver.awdlRxBaAnswers == 3);
        assert((driver.addedBaTids == std::vector<uint8_t>{0, 7}));
        assert(driver.removedBaTids.empty());

        // Fill remaining 2 slots (TID 1, TID 2). Oldest is now TID 7 (2000).
        sendReq(1, 30, 4000);
        sendReq(2, 40, 5000);
        assert((driver.addedBaTids == std::vector<uint8_t>{0, 7, 1, 2}));
        assert(driver.removedBaTids.empty());

        // 5th TID (TID 3) evicts oldest slot (TID 7, lastUsedUS=2000).
        sendReq(3, 50, 6000);
        assert((driver.removedBaTids == std::vector<uint8_t>{7}));
        assert((driver.addedBaTids == std::vector<uint8_t>{0, 7, 1, 2, 3}));
        assert(driver.awdlRxBaSlots[1].applied && driver.awdlRxBaSlots[1].tid == 3 && driver.awdlRxBaSlots[1].ssn == 50);

        // Switching peer removes all 4 active RX BA TID slots.
        driver.removedBaTids.clear();
        driver.awdlPeerStaSwitchPending = true;
        memcpy(driver.awdlPeerStaSwitchAddr, nextPeer, 6);
        assert(driver.iwm_awdl_peer_sta_switch(&sc) == 0);
        assert((driver.removedBaTids == std::vector<uint8_t>{0, 3, 1, 2}));
        assert(!driver.awdlRxBaApplied && driver.awdlRxBaBaid == 0xff);
        for (unsigned i = 0; i < ItlIwm::kIwmAwdlRxBaMaxSlots; ++i)
            assert(!driver.awdlRxBaSlots[i].applied && driver.awdlRxBaSlots[i].baid == 0xff);
    }
    for (unsigned step : {1U, 2U, 3U, 4U, 6U}) {
        for (unsigned mode = 0; mode < 3; ++mode) {
            ItlIwm driver;
            iwm_softc sc;
            const uint8_t oldPeer[6] = {0xee, 0x0d, 0xf7, 0x20, 0x46, 0xed};
            const uint8_t newPeer[6] = {0x72, 0x6d, 0x85, 0xbd, 0x68, 0xce};
            driver.awdlPeerStaCreated = true;
            memcpy(driver.awdlPeerStaAddr, oldPeer, 6);
            driver.awdlAggQueueEnabled = true;
            driver.awdlRxBaApplied = true;
            driver.awdlRxBaBaid = 2;
            driver.awdlRxBaSlots[0].applied = true;
            driver.awdlRxBaSlots[0].tid = 0;
            driver.awdlRxBaSlots[0].baid = 2;
            driver.awdlRxBaPending = true;
            memcpy(driver.awdlRxBaReq.peer, oldPeer, 6);
            driver.awdlPeerStaSwitchPending = true;
            memcpy(driver.awdlPeerStaSwitchAddr, newPeer, 6);
            if (mode == 0) driver.errorAt = step;
            if (mode == 1) driver.staleAt = step;
            if (mode == 2) driver.blockedAt = step;
            assert(driver.iwm_awdl_peer_sta_switch(&sc) == (mode == 0 ? EIO : ECANCELED));
            assert(driver.commands.size() == step && !driver.awdlPeerStaSwitching && !driver.awdlRxBaPending);
        }
    }
    {
        // UMI slot completing with slot == index && ok reports acked=true.
        ItlIwm driver;
        iwm_softc sc;
        auto &ring = sc.txq[kIwmAwdlTxQueue];
        ring.tail = 5;
        ring.cur = 6;
        ring.queued = 1;
        ring.data[5] = {true, 0xd0};
        driver.awdlUmiInFlight = true;
        driver.awdlUmiInFlightSlot = 5;
        memset(driver.awdlUmiInFlightPeer, 0x42, 6);
        iwm_tx_resp response{6, {IWM_TX_STATUS_SUCCESS}};
        driver.iwm_awdl_tx_complete(&sc, &response, 5, kIwmAwdlTxQueue, IWM_MONITOR_STA_ID);
        assert(!driver.awdlUmiInFlight && driver.umiDoneCalls == 1 && driver.umiDoneAcked == 1 && driver.umiDoneFailed == 0);
    }
    {
        // UMI slot completing with !ok reports acked=false.
        ItlIwm driver;
        iwm_softc sc;
        auto &ring = sc.txq[kIwmAwdlTxQueue];
        ring.tail = 7;
        ring.cur = 8;
        ring.queued = 1;
        ring.data[7] = {true, 0xd0};
        driver.awdlUmiInFlight = true;
        driver.awdlUmiInFlightSlot = 7;
        iwm_tx_resp response{8, {0x86}};
        driver.iwm_awdl_tx_complete(&sc, &response, 7, kIwmAwdlTxQueue, IWM_MONITOR_STA_ID);
        assert(!driver.awdlUmiInFlight && driver.umiDoneCalls == 1 && driver.umiDoneAcked == 0 && driver.umiDoneFailed == 1);
    }
    {
        // UMI slot reclaimed without its own status (slot != index) reports acked=false.
        ItlIwm driver;
        iwm_softc sc;
        auto &ring = sc.txq[kIwmAwdlTxQueue];
        ring.tail = 10;
        ring.cur = 12;
        ring.queued = 2;
        ring.data[10] = {true, 0xd0};
        ring.data[11] = {true, 0x08};
        driver.awdlUmiInFlight = true;
        driver.awdlUmiInFlightSlot = 10;
        iwm_tx_resp response{12, {IWM_TX_STATUS_SUCCESS}};
        driver.iwm_awdl_tx_complete(&sc, &response, 11, kIwmAwdlTxQueue, IWM_MONITOR_STA_ID);
        assert(!driver.awdlUmiInFlight && driver.umiDoneCalls == 1 && driver.umiDoneAcked == 0 && driver.umiDoneFailed == 1);
    }
    {
        // iwm_awdl_tx_reset / iwm_awdl_tx_teardown while UMI is in flight calls umi_done(false)
        // and resets awdlSyncSched and awdlElection.
        ItlIwm driver;
        iwm_softc sc;
        driver.awdlUmiInFlight = true;
        driver.awdlUmiInFlightSlot = 3;
        assert(driver.iwm_awdl_tx_teardown(&sc) == 0);
        assert(!driver.awdlUmiInFlight && driver.umiDoneCalls == 1 && driver.umiDoneFailed == 1);
        assert(driver.awdlSyncSched.resets == 1 && driver.electionResets == 1);
    }
    {
        // Hardware peer TX pause/resume via IWM_STA_FLG_DISABLE_TX:
        // async pause, idempotent repeat, failed sync resume retries cleanly,
        // successful resume refreshes awdlTx.lastProgress, and DELBA clears pause/window.
        ItlIwm driver;
        iwm_softc sc;
        driver.awdlPeerStaCreated = true;
        driver.awdlBaAccepted = true;
        driver.awdlBaStaApplied = true;
        driver.awdlAggQueueEnabled = true;
        driver.awdlBaPeerWindow = 64;
        sc.txq[kIwmAwdlAggQueue].queued = 12;
        driver.awdlTx.lastProgress = 100;
        g_fakeNowUS = 5000000ULL;

        driver.iwm_awdl_peer_tx_pause_step(&sc, true);
        assert(driver.awdlPeerTxPaused && driver.awdlPeerTxHwPauses == 1 && driver.awdlPeerTxHwResumes == 0);
        assert((driver.pauseFlagsHistory == std::vector<uint32_t>{IWM_STA_FLG_DISABLE_TX}));

        // Idempotent while already paused: no extra ADD_STA command.
        driver.iwm_awdl_peer_tx_pause_step(&sc, true);
        assert(driver.pauseFlagsHistory.size() == 1);

        // Firmware rejects resume status -> stay paused and count error.
        driver.statusCmdOverride = 0;
        driver.iwm_awdl_peer_tx_pause_step(&sc, false);
        assert(driver.awdlPeerTxPaused && driver.awdlPeerTxHwPauseErrors == 1 && driver.awdlPeerTxHwResumes == 0);

        // Next tick resume succeeds -> clears paused and refreshes lastProgress.
        driver.statusCmdOverride = IWM_ADD_STA_SUCCESS;
        g_fakeNowUS = 5065000ULL;
        driver.iwm_awdl_peer_tx_pause_step(&sc, false);
        assert(!driver.awdlPeerTxPaused && driver.awdlPeerTxHwResumes == 1);
        assert(driver.awdlTx.lastProgress == 5065000ULL);
        assert((driver.pauseFlagsHistory == std::vector<uint32_t>{IWM_STA_FLG_DISABLE_TX, 0, 0}));

        // TX DELBA recovery while paused clears awdlPeerTxPaused and awdlBaPeerWindow.
        driver.awdlBaEnabled = true;
        driver.iwm_awdl_peer_tx_pause_step(&sc, true);
        assert(driver.awdlPeerTxPaused);
        driver.awdlBaTxDelbaPending = true;
        assert(driver.iwm_awdl_ba_tx_delba_recover(&sc) == 0);
        assert(!driver.awdlPeerTxPaused && driver.awdlBaPeerWindow == 0 && driver.awdlBaTxDelbaRecoveries == 1);
    }
    puts("iwm AWDL TX queue teardown, generation changes, and ring reclamation: passed (mocked firmware)");
}
'''


submit_program = r'''
#include <AWDLIwmDataActivity.hpp>
#include <AWDLIwmTx.hpp>
#include <cassert>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>

enum {
    ETHER_ADDR_LEN = 6,
    MCLBYTES = 2048,
    IWM_FIRST_AGG_TX_QUEUE = 10,
    kIwmAwdlTxQueue = 16,
    kIwmAwdlAggQueue = 17,
    kIwmAwdlTxWindow = 192,
    kIwmAwdlAggTxWindow = 128,
    IEEE80211_CHAN_MAX = 200,
    IEEE80211_SEQ_SEQ_SHIFT = 4,
    IWM_ANT_A = 1,
    IWM_ANT_B = 2,
    IWM_ANT_AB = 3,
    IWL_RATE_6M_INDEX = 4,
    IWL_RATE_24M_INDEX = 8,
    IWL_RATE_54M_INDEX = 11,
    EDCA_AC_BE = 0,
    EDCA_AC_VO = 3,
};
static const uint8_t etheranyaddr[6] = {};
static bool g_iwmAwStartHaveLast = false;
struct ieee80211_channel { bool is2g = false; };
static ieee80211_channel kAnyChan{};
#define IEEE80211_CHAN_ANYC (&kAnyChan)
static bool IEEE80211_IS_CHAN_2GHZ(const ieee80211_channel *c) { return c && c->is2g; }
struct ieee80211_node { ieee80211_channel *ni_chan = nullptr; int refs = 1; };
struct ieee80211com {
    ieee80211_node *ic_bss = nullptr;
    ieee80211_channel ic_channels[IEEE80211_CHAN_MAX]{};
};
struct iwm_tx_ring { int queued = 0; };
struct iwm_softc {
    ieee80211com sc_ic{};
    iwm_tx_ring txq[20]{};
    unsigned sc_awdl_channel = 149;
    uint8_t non_shared_ant = IWM_ANT_A;
    uint8_t sc_awdl_addr[6] = {0x9a, 0xdb, 0xa1, 0xcd, 0x46, 0x12};
};
struct fake_mbuf {
    uint8_t buf[MCLBYTES]{};
    size_t len = 0;
    size_t pktlen = 0;
    bool freed = false;
};
using mbuf_t = fake_mbuf *;
static mbuf_t mbuf_next(mbuf_t) { return nullptr; }
static size_t mbuf_len(mbuf_t m) { return m->len; }
static size_t mbuf_pkthdr_len(mbuf_t m) { return m->pktlen; }
static void *mbuf_data(mbuf_t m) { return m->buf; }
static void mbuf_setlen(mbuf_t m, size_t n) { m->len = n; }
static void mbuf_pkthdr_setlen(mbuf_t m, size_t n) { m->pktlen = n; }
static void mbuf_freem(mbuf_t m) { m->freed = true; }
static ieee80211_node *ieee80211_ref_node(ieee80211_node *ni) { ++ni->refs; return ni; }
static void ieee80211_release_node(ieee80211com *, ieee80211_node *ni) { --ni->refs; }
static uint64_t g_submitNowUS = 10000000ULL;
static uint64_t iwmAwdlTxUptimeUS() { return g_submitNowUS; }

class ItlIwm {
public:
    iwm_softc com{};
    bool dmaDetaching = false;
    bool awdlStandaloneBound = true;
    bool awdlResyncOnSwitch = true;
    bool awdlBaEnabled = true, awdlBaAccepted = false, awdlBaStaApplied = false;
    uint16_t awdlBaPeerWindow = 0;
    bool awdlBaTxDelbaPending = false;
    bool awdlPeerStaCreated = false, awdlPeerStaSwitchPending = false, awdlPeerStaSwitching = false;
    uint8_t awdlPeerStaAddr[6] = {};
    uint64_t awdlPeerStaLastDataUS = 0;
    uint64_t awdlPeerStaLastBigUS = 0;
    uint8_t awdlPeerStaSwitchAddr[6] = {};
    uint8_t awdlPinCandAddr[6] = {};
    uint32_t awdlPinCandCount = 0;
    bool awdlLqEnabled = true, awdlLqArmed = false, awdlLqApplied = false;
    bool awdlMimo2x2 = true, awdlHtEnabled = true, awdlRate54 = false, awdlTxVo = true;
    uint8_t awdlBaTidActive = 0;
    int awdlAggQueue = 10;
    unsigned awdlBaSeq = 0, awdlDataSeq = 0;
    uint64_t awdlBigTxUS = 0;
    uint8_t awdlAwSyncAddr[6] = {};
    uint32_t awdlAwSyncPendingCount = 0, awdlAwSyncReset = 0;
    uint64_t awdlAwSyncHeardUS = 0, awdlDataPeerPinnedUS = 0;
    bool awdlAwSyncLastDataValid = false;
    uint8_t awdlAwSyncLastDataAddr[6] = {};
    uint8_t awdlAwSyncLastDataSeq[16] = {};
    uint8_t awdlAwSyncLastDataPresent = 0;
    bool awdlBaTried = false;
    uint32_t awdlBaAttempts = 0;
    uint64_t awdlBaNextTryUS = 0;
    struct {
        bool valid = false;
        uint8_t channels[16] = {};
        void reset() { valid = false; }
        unsigned presentEntries() const { return 0; }
    } awdlAwSyncSched;
    struct {
        void resetState() {}
    } awdlAwSyncGate;
    ItlAWDL::IwmDataActivity awdlDataActivity{};
    struct {
        uint8_t antenna = 0;
        unsigned rate = 0;
        uint64_t lastProgress = 0, lastData = 0, txLastSubmitUS = 0, txGapSumUS = 0;
        uint32_t submitted = 0, data = 0, bigData = 0;
        uint32_t txGapCount = 0, txGapMaxUS = 0, txGapOver1ms = 0, txGapOver3ms = 0, txGapOver5ms = 0;
    } awdlTx{};

    // Captured last iwm_tx() arguments.
    int lastRateIndex = -1;
    uint8_t lastAntenna = 0;
    bool lastAmpdu = false, lastHt = false;
    size_t lastLen = 0;
    uint8_t lastFc0 = 0;

    bool iwm_coex_is_shared_ant_avail(iwm_softc *) { return true; }
    uint8_t iwm_fw_valid_tx_ant(iwm_softc *) { return IWM_ANT_AB; }
    int iwm_tx(iwm_softc *, mbuf_t m, ieee80211_node *, int, int rateIndex,
               uint8_t antenna, uint32_t, bool ampdu, bool ht) {
        lastRateIndex = rateIndex;
        lastAntenna = antenna;
        lastAmpdu = ampdu;
        lastHt = ht;
        lastLen = m->len;
        lastFc0 = m->buf[0];
        return 0;
    }
    void iwm_aw_sync_pin_peer(const uint8_t *peer, uint64_t nowUS, bool force = false, bool bigData = false);
    int iwm_awdl_tx_submit(iwm_softc *sc, mbuf_t packet, const uint8_t *address);
};
'''
submit_program += "\nvoid ItlIwm::iwm_aw_sync_pin_peer(const uint8_t *peer, uint64_t nowUS, bool force, bool bigData)\n" + body_from(itliwm_source, "void ItlIwm::iwm_aw_sync_pin_peer")
submit_program += "\nint ItlIwm::iwm_awdl_tx_submit(struct iwm_softc *sc, mbuf_t packet, const uint8_t *address)\n" + body("iwm_awdl_tx_submit")
submit_program += r'''

static fake_mbuf makeUnicastData(const uint8_t *dst, const uint8_t *src, size_t totalLen) {
    fake_mbuf m{};
    m.len = totalLen;
    m.pktlen = totalLen;
    m.buf[0] = 0x08; // Data
    m.buf[1] = 0x00;
    memcpy(m.buf + 4, dst, 6);
    memcpy(m.buf + 10, src, 6);
    static constexpr uint8_t kAwdlBssid[6] = {0x00, 0x25, 0x00, 0xff, 0x94, 0x73};
    memcpy(m.buf + 16, kAwdlBssid, 6);
    // Minimal AWDL LLC/SNAP header (0xaa 0xaa 0x03 0x00 0x17 0xf2 0x08 0x00)
    m.buf[24] = 0xaa; m.buf[25] = 0xaa; m.buf[26] = 0x03;
    m.buf[27] = 0x00; m.buf[28] = 0x17; m.buf[29] = 0xf2;
    m.buf[30] = 0x08; m.buf[31] = 0x00;
    // Minimal AWDL data header (version 0x03, type 0x04) + EtherType IPv6
    m.buf[32] = 0x03; m.buf[33] = 0x04;
    m.buf[38] = 0x86; m.buf[39] = 0xdd;
    // Valid IPv6 header starting at offset 40 (totalLen >= 80)
    const size_t ipv6Payload = totalLen - 80;
    m.buf[40] = 0x60;
    m.buf[44] = static_cast<uint8_t>((ipv6Payload >> 8) & 0xff);
    m.buf[45] = static_cast<uint8_t>(ipv6Payload & 0xff);
    return m;
}

int main() {
    const uint8_t self[6] = {0x9a, 0xdb, 0xa1, 0xcd, 0x46, 0x12};
    const uint8_t iphone[6] = {0x72, 0x6d, 0x85, 0xbd, 0x68, 0xce};
    const uint8_t neighbor[6] = {0x7e, 0x1f, 0x35, 0xbc, 0x10, 0x9b};
    ieee80211_node bss{};
    ieee80211_channel ch149{};
    bss.ni_chan = &ch149;

    {
        // 1) BA+LQ enabled, pre-BA (!useAggQueue): non-agg unicast MUST fall back
        // to reliable 24 Mbps legacy OFDM (ht=false, single antenna) instead of
        // fixed VHT80 2SS MCS9 with zero hardware rate fallback.
        ItlIwm drv{};
        drv.com.sc_ic.ic_bss = &bss;
        memcpy(drv.awdlAwSyncAddr, iphone, 6);
        drv.awdlDataPeerPinnedUS = g_submitNowUS - 100000ULL;

        // Unanswered 116-byte DISCOVER SYN to neighbor: must NOT thrash
        // awdlAwSyncAddr and must NOT record noteTx in awdlDataActivity.
        fake_mbuf syn = makeUnicastData(neighbor, self, 116);
        assert(drv.iwm_awdl_tx_submit(&drv.com, &syn, self) == 0);
        assert(drv.lastRateIndex == IWL_RATE_24M_INDEX && !drv.lastHt && !drv.lastAmpdu);
        assert(drv.lastAntenna == IWM_ANT_A);
        assert(drv.awdlAwSyncReset == 0 && memcmp(drv.awdlAwSyncAddr, iphone, 6) == 0);
        ItlAWDL::DataPeer peers[4]{};
        assert(drv.awdlDataActivity.snapshot(peers, 4, g_submitNowUS, 2000000ULL) == 0);

        // Once iPhone sends unicast RX (e.g. SYN-ACK), subsequent 116-byte TX
        // frames to iPhone DO record noteTx and keep iPhone pinned, still at
        // 24 Mbps OFDM until BA+STA is applied.
        drv.awdlDataActivity.noteRx(iphone, g_submitNowUS);
        g_submitNowUS += 5000ULL;
        fake_mbuf m1 = makeUnicastData(iphone, self, 116);
        assert(drv.iwm_awdl_tx_submit(&drv.com, &m1, self) == 0);
        assert(drv.lastRateIndex == IWL_RATE_24M_INDEX && !drv.lastHt && !drv.lastAmpdu);
        assert(drv.awdlDataActivity.snapshot(peers, 4, g_submitNowUS, 2000000ULL) == 1);
        assert(memcmp(peers[0].addr, iphone, 6) == 0 && peers[0].txUS == g_submitNowUS);

        // Once BA + peer STA are active for iPhone, a small control frame
        // (e.g. 300B oneapi.resolve) with no recent big TX and an empty agg
        // ring MUST stay on kIwmAwdlTxQueue at 24 Mbps legacy OFDM.
        drv.awdlBaAccepted = true;
        drv.awdlBaStaApplied = true;
        drv.awdlPeerStaCreated = true;
        drv.awdlBigTxUS = 0;
        drv.com.txq[drv.awdlAggQueue].queued = 0;
        memcpy(drv.awdlPeerStaAddr, iphone, 6);
        fake_mbuf ctrlIdle = makeUnicastData(iphone, self, 300);
        assert(drv.iwm_awdl_tx_submit(&drv.com, &ctrlIdle, self) == 0);
        assert(!drv.lastHt && !drv.lastAmpdu && drv.lastAntenna == IWM_ANT_A);
        assert(drv.lastRateIndex == IWL_RATE_24M_INDEX && drv.lastFc0 == 0x08 && drv.lastLen == 300);

        // If agg ring is non-empty, even a small frame without recent big TX
        // stays on awdlAggQueue to preserve strict frame ordering.
        drv.com.txq[drv.awdlAggQueue].queued = 1;
        fake_mbuf ctrlOrdered = makeUnicastData(iphone, self, 300);
        assert(drv.iwm_awdl_tx_submit(&drv.com, &ctrlOrdered, self) == 0);
        assert(drv.lastHt && drv.lastAmpdu && drv.lastAntenna == IWM_ANT_AB);
        assert(drv.lastFc0 == 0x88 && drv.lastLen == 302);
        drv.com.txq[drv.awdlAggQueue].queued = 0;

        // Sending a >=500B bulk frame immediately uses agg queue + QoS header
        // + fast HT/VHT + 2x2 MIMO antenna and records awdlBigTxUS.
        fake_mbuf bulk = makeUnicastData(iphone, self, 1200);
        assert(drv.iwm_awdl_tx_submit(&drv.com, &bulk, self) == 0);
        assert(drv.lastHt && drv.lastAmpdu && drv.lastAntenna == IWM_ANT_AB);
        assert(drv.lastFc0 == 0x88 && drv.lastLen == 1202);
        assert(drv.awdlBigTxUS == g_submitNowUS);

        // With recent big TX (<2 s), a subsequent small frame also uses agg queue.
        fake_mbuf ctrlActive = makeUnicastData(iphone, self, 300);
        assert(drv.iwm_awdl_tx_submit(&drv.com, &ctrlActive, self) == 0);
        assert(drv.lastHt && drv.lastAmpdu && drv.lastAntenna == IWM_ANT_AB);
        assert(drv.lastFc0 == 0x88 && drv.lastLen == 302);

        fake_mbuf other = makeUnicastData(neighbor, self, 116);
        assert(drv.iwm_awdl_tx_submit(&drv.com, &other, self) == 0);
        assert(!drv.lastHt && !drv.lastAmpdu && drv.lastAntenna == IWM_ANT_A);
        assert(drv.lastRateIndex == IWL_RATE_24M_INDEX && drv.lastFc0 == 0x08);

        // Non-BA/non-LQ mode keeps direct HT/MIMO fast path on kIwmAwdlTxQueue.
        drv.awdlLqEnabled = false;
        fake_mbuf noLq = makeUnicastData(neighbor, self, 116);
        assert(drv.iwm_awdl_tx_submit(&drv.com, &noLq, self) == 0);
        assert(drv.lastHt && !drv.lastAmpdu && drv.lastAntenna == IWM_ANT_AB);

        // Peer ADDBA window < 64 caps awdlAggQueue backlog at awdlBaPeerWindow;
        // 64-frame peer window allows up to kIwmAwdlAggTxWindow (128).
        drv.awdlLqEnabled = true;
        drv.awdlBaPeerWindow = 32;
        drv.com.txq[drv.awdlAggQueue].queued = 32;
        fake_mbuf capHit = makeUnicastData(iphone, self, 1200);
        assert(drv.iwm_awdl_tx_submit(&drv.com, &capHit, self) == ENOBUFS && capHit.freed);
        drv.awdlBaPeerWindow = 64;
        drv.com.txq[drv.awdlAggQueue].queued = 127;
        fake_mbuf capOk = makeUnicastData(iphone, self, 1200);
        assert(drv.iwm_awdl_tx_submit(&drv.com, &capOk, self) == 0);
        drv.com.txq[drv.awdlAggQueue].queued = 128;
        fake_mbuf capMax = makeUnicastData(iphone, self, 1200);
        assert(drv.iwm_awdl_tx_submit(&drv.com, &capMax, self) == ENOBUFS && capMax.freed);
    }
    {
        // 2) iwm_aw_sync_pin_peer stickiness and safe sta_id=3 migration trigger.
        ItlIwm drv{};
        memcpy(drv.awdlAwSyncAddr, neighbor, 6);
        drv.awdlDataPeerPinnedUS = 10000000ULL;

        // Within 3 s of pinning neighbor, require 4 consecutive non-forced frames to flip.
        for (int i = 0; i < 3; ++i)
            drv.iwm_aw_sync_pin_peer(iphone, 10500000ULL + i * 1000ULL, false);
        assert(memcmp(drv.awdlAwSyncAddr, neighbor, 6) == 0 && drv.awdlAwSyncReset == 0);
        drv.iwm_aw_sync_pin_peer(iphone, 10503000ULL, false);
        assert(memcmp(drv.awdlAwSyncAddr, iphone, 6) == 0 && drv.awdlAwSyncReset == 1);

        // Force pin (inbound ADDBA Request) flips immediately.
        drv.iwm_aw_sync_pin_peer(neighbor, 10600000ULL, true);
        assert(memcmp(drv.awdlAwSyncAddr, neighbor, 6) == 0 && drv.awdlAwSyncReset == 2);

        // With sta_id=3 created for neighbor and active <2 s ago, refuse migration even if forced.
        drv.awdlPeerStaCreated = true;
        memcpy(drv.awdlPeerStaAddr, neighbor, 6);
        drv.awdlPeerStaLastDataUS = 10600000ULL;
        drv.iwm_aw_sync_pin_peer(iphone, 12000000ULL, true);
        assert(!drv.awdlPeerStaSwitchPending);

        // Once neighbor is quiet >=2 s, 7 non-forced frames do not trigger; 8th queues switch.
        for (int i = 0; i < 7; ++i)
            drv.iwm_aw_sync_pin_peer(iphone, 13000000ULL + i * 1000ULL, false);
        assert(!drv.awdlPeerStaSwitchPending);
        drv.iwm_aw_sync_pin_peer(iphone, 13007000ULL, false);
        assert(drv.awdlPeerStaSwitchPending && memcmp(drv.awdlPeerStaSwitchAddr, iphone, 6) == 0);

        // If neighbor becomes active before tick executes switch, pending switch is cancelled.
        drv.iwm_aw_sync_pin_peer(neighbor, 13008000ULL, false);
        assert(!drv.awdlPeerStaSwitchPending && drv.awdlPeerStaLastDataUS == 13008000ULL);

        // Force pin after neighbor goes quiet >=2 s queues switch immediately.
        drv.iwm_aw_sync_pin_peer(iphone, 15500000ULL, true);
        assert(drv.awdlPeerStaSwitchPending && memcmp(drv.awdlPeerStaSwitchAddr, iphone, 6) == 0);

        // While a switch is actively in progress, pin requests are ignored.
        drv.awdlPeerStaSwitching = true;
        drv.iwm_aw_sync_pin_peer(neighbor, 15501000ULL, true);
        assert(drv.awdlPeerStaSwitchPending);
    }
    {
        // 3) Bulk-data protection, bulk takeover of small-packet peer, and awdlAwSyncAddr self-heal.
        ItlIwm drv{};
        drv.awdlPeerStaCreated = true;
        memcpy(drv.awdlPeerStaAddr, neighbor, 6);
        memcpy(drv.awdlAwSyncAddr, neighbor, 6);
        drv.awdlPeerStaLastDataUS = 20000000ULL;
        drv.awdlPeerStaLastBigUS = 20000000ULL;

        // While old peer sent bulk data <2 s ago, neither force nor 4 bigData frames may preempt.
        drv.iwm_aw_sync_pin_peer(iphone, 21000000ULL, true, false);
        assert(!drv.awdlPeerStaSwitchPending);
        for (int i = 0; i < 4; ++i)
            drv.iwm_aw_sync_pin_peer(iphone, 21001000ULL + i * 1000ULL, false, true);
        assert(!drv.awdlPeerStaSwitchPending);

        // If old peer only sent small frames within 2 s (awdlPeerStaLastBigUS == 0),
        // 3 bigData frames do not trigger switch; the 4th takes over sta_id=3.
        drv.awdlPeerStaLastBigUS = 0;
        drv.awdlPeerStaLastDataUS = 20000000ULL;
        drv.awdlPinCandCount = 0;
        for (int i = 0; i < 3; ++i)
            drv.iwm_aw_sync_pin_peer(iphone, 21005000ULL + i * 1000ULL, false, true);
        assert(!drv.awdlPeerStaSwitchPending);
        drv.iwm_aw_sync_pin_peer(iphone, 21008000ULL, false, true);
        assert(drv.awdlPeerStaSwitchPending && memcmp(drv.awdlPeerStaSwitchAddr, iphone, 6) == 0);

        // Defensive self-heal: frame from active PeerSta restores drifted awdlAwSyncAddr
        // and updates awdlPeerStaLastBigUS when bigData=true.
        memcpy(drv.awdlAwSyncAddr, iphone, 6);
        drv.awdlAwSyncReset = 0;
        drv.awdlAwSyncPendingCount = 3;
        drv.iwm_aw_sync_pin_peer(neighbor, 21009000ULL, false, true);
        assert(!drv.awdlPeerStaSwitchPending);
        assert(memcmp(drv.awdlAwSyncAddr, neighbor, 6) == 0);
        assert(drv.awdlAwSyncReset == 1 && drv.awdlAwSyncPendingCount == 0);
        assert(drv.awdlPeerStaLastBigUS == 21009000ULL);
    }
    puts("iwm AWDL TX submit non-agg rate fallback and peer pinning: passed");
    return 0;
}
'''


ba_refill_program = r'''
#include <AWDLIwmTx.hpp>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>

enum {
    IWM_TX_RING_COUNT = 256,
    IWM_FIRST_AGG_TX_QUEUE = 10,
    kIwmAwdlTxQueue = 16,
    kIwmAwdlAggQueue = 17,
    kIwmAwdlTxWindow = 192,
    kIwmAwdlAggTxWindow = 128,
    kIwmAwdlPeerStaId = 3,
    kIOReturnSuccess = 0,
    kIOReturnNotFound = -1,
};

struct fake_mbuf {
    uint8_t bytes[128]{};
    size_t len = 64;
};
using mbuf_t = fake_mbuf *;
static void *mbuf_data(mbuf_t m) { return m->bytes; }
static size_t mbuf_len(mbuf_t m) { return m->len; }
static void mbuf_freem(mbuf_t) {}
static uint16_t le16toh(uint16_t v) { return v; }
static uint64_t le64toh(uint64_t v) { return v; }
static unsigned IWM_AGG_SSN_TO_TXQ_IDX(unsigned ssn) { return ssn & 255; }
static bool ieee80211_is_data(uint16_t fc) { return (fc & 0x0c) == 0x08; }
static uint64_t g_nowUS = 500000;
static uint64_t iwmAwdlTxUptimeUS() { return g_nowUS; }

struct iwm_ba_notif {
    uint8_t tid, txed, txed_2_done;
    uint16_t seq_ctl, scd_ssn, scd_flow;
    uint64_t bitmap;
};
struct iwm_tx_data { bool m = false; uint16_t fc = 0x0088; };
struct iwm_tx_ring {
    int qid = 0, cur = 0, tail = 0, queued = 0;
    iwm_tx_data data[IWM_TX_RING_COUNT]{};
};
struct iwm_softc {
    int sc_generation = 1;
    uint8_t sc_awdl_addr[6] = {0x02, 0x11, 0x22, 0x33, 0x44, 0x55};
    iwm_tx_ring txq[20]{};
};

struct FakeWorkLoop {
    bool inGateFlag = true;
    bool inGate() const { return inGateFlag; }
};
struct FakeController {
    unsigned readyFrames = 0;
    unsigned serviceCalls = 0;
    fake_mbuf pool[256]{};
    unsigned poolIdx = 0;
};
static unsigned itlAWDLTransmitQueued(FakeController *c) { return c->readyFrames; }
static int itlAWDLBuildTransmit(FakeController *c, mbuf_t *out) {
    if (!c->readyFrames) return kIOReturnNotFound;
    --c->readyFrames;
    auto &m = c->pool[c->poolIdx++ & 255];
    memset(m.bytes, 0, sizeof(m.bytes));
    m.bytes[0] = 0x08; // unicast data
    m.bytes[4] = 0x72; // non-multicast dst (addr1)
    static constexpr uint8_t kSrc[6] = {0x02, 0x11, 0x22, 0x33, 0x44, 0x55};
    static constexpr uint8_t kBssid[6] = {0x00, 0x25, 0x00, 0xff, 0x94, 0x73};
    static constexpr uint8_t kLlcAwdl[16] = {
        0xaa, 0xaa, 0x03, 0x00, 0x17, 0xf2, 0x08, 0x00,
        0x03, 0x04, 0x00, 0x00, 0x00, 0x00, 0x86, 0xdd,
    };
    memcpy(m.bytes + 10, kSrc, 6);        // addr2 = sc_awdl_addr
    memcpy(m.bytes + 16, kBssid, 6);      // addr3 = AWDL BSSID
    memcpy(m.bytes + 24, kLlcAwdl, 16);   // LLC/SNAP + AWDL outer data header
    m.bytes[40] = 0x60;                   // IPv6 version 6 (0 payload bytes)
    m.len = 80;
    *out = &m;
    return kIOReturnSuccess;
}
static bool itlAWDLServiceTransmit(FakeController *c) {
    ++c->serviceCalls;
    return c->readyFrames > 0;
}

class ItlIwm {
public:
    FakeWorkLoop wl{};
    FakeController ctrl{};
    FakeWorkLoop *getMainWorkLoop() { return &wl; }
    FakeController *getController() { return &ctrl; }

    bool dmaDetaching = false;
    bool awdlBaEnabled = true, awdlBaAccepted = true, awdlBaStaApplied = true;
    bool awdlPeerStaCreated = true, awdlBaTxDelbaPending = false;
    bool awdlPeerStaSwitchPending = false, awdlPeerStaSwitching = false;
    bool awdlPeerTxPaused = false;
    bool awdlBaRefillEnabled = true;
    bool awdlTxBurst64 = true;
    bool awdlLqEnabled = true, awdlLqApplied = true, awdlLqStepEnabled = false, awdlLqUpdatePending = false;
    bool awdlAwSyncEnabled = true;
    int awdlAggQueue = kIwmAwdlAggQueue;
    uint16_t awdlBaPeerWindow = 64;
    uint32_t awdlBaNotifTid = 0, awdlBaNotifSeqCtl = 0, awdlBaNotifScdSsn = 0;
    uint32_t awdlBaNotifFlow = 0, awdlBaNotifTxed = 0, awdlBaNotifAcked = 0;
    uint32_t awdlBaNotifBmLo = 0, awdlBaNotifBmHi = 0;
    uint32_t awdlLqBaSkippedAway = 0;
    uint32_t awdlBaRefillKicks = 0, awdlBaRefillFrames = 0, awdlBaEmptyWithReady = 0;
    uint32_t awdlAwSyncSent = 0, awdlAwSyncUnknown = 0;
    uint64_t awdlLastCompleteUS = 0;
    unsigned lqApplyCalls = 0;

    struct {
        bool ready = true, halted = false;
        int generation = 1;
        uint64_t lastProgress = 0;
        uint32_t ok = 0, dataOK = 0, submitErrors = 0;
        uint32_t aggBaRuns = 0, aggBaTxed = 0, aggBaAcked = 0, aggBaMax = 0;
    } awdlTx;

    struct {
        bool known() const { return true; }
    } awdlAwSyncSched;

    struct {
        bool awayActive = false;
        bool foreignAway = false;
        bool foreignDrain = false;
        bool inForeignAway(const decltype(awdlAwSyncSched) &, uint64_t) const { return foreignAway; }
        bool inForeignDrain(const decltype(awdlAwSyncSched) &, uint64_t) const { return foreignAway || foreignDrain; }
        bool shouldSkipBaForAway(const decltype(awdlAwSyncSched) &, uint64_t) const { return foreignAway || awayActive; }
    } awdlAwSyncGate;

    struct {
        bool noteBa(uint8_t, uint8_t) { return false; }
    } awdlRateStepper;

    void iwm_reset_sched(iwm_softc *, int, int, uint8_t) {}
    void iwm_txd_done(iwm_softc *, iwm_tx_data *e) { e->m = false; }
    void iwm_awdl_lq_apply(iwm_softc *) { ++lqApplyCalls; awdlLqApplied = true; }
    int iwm_awdl_tx_submit(iwm_softc *sc, mbuf_t, const uint8_t *) {
        auto &r = sc->txq[awdlAggQueue];
        r.data[r.cur].m = true;
        r.data[r.cur].fc = 0x0088;
        r.cur = (r.cur + 1) % IWM_TX_RING_COUNT;
        ++r.queued;
        return 0;
    }
    unsigned iwm_awdl_tx_pump(struct iwm_softc *sc, const uint8_t *address, unsigned budget, bool allowLqInit);
    void iwm_awdl_ba_notif(struct iwm_softc *sc, struct iwm_ba_notif *ba);
};
'''
ba_refill_program += "static bool iwm_txq_advance_valid(const iwm_tx_ring *ring, int idx)\n" + body("iwm_txq_advance_valid")
ba_refill_program += "\nunsigned ItlIwm::iwm_awdl_tx_pump(struct iwm_softc *sc, const uint8_t *address, unsigned budget, bool allowLqInit)\n" + body("iwm_awdl_tx_pump")
ba_refill_program += "\nvoid ItlIwm::iwm_awdl_ba_notif(struct iwm_softc *sc, struct iwm_ba_notif *ba)\n" + body("iwm_awdl_ba_notif")
ba_refill_program += r'''
int main() {
    auto seedRing = [](iwm_softc &sc, int q, int count) {
        auto &r = sc.txq[q];
        r.qid = q;
        r.tail = 0;
        r.cur = count;
        r.queued = count;
        for (int i = 0; i < count; ++i) {
            r.data[i].m = true;
            r.data[i].fc = 0x0088;
        }
    };
    {
        // 1) BA completion drains 63->0 with ready frames: counts EmptyWithReady,
        // refills 64 frames immediately, calls serviceTransmit twice (>32 frames),
        // and never calls iwm_awdl_lq_apply from interrupt context.
        ItlIwm d;
        iwm_softc sc;
        seedRing(sc, d.awdlAggQueue, 63);
        d.ctrl.readyFrames = 100;
        d.awdlLqApplied = false; // verify allowLqInit=false skips synchronous LQ cmd
        iwm_ba_notif ba{0, 63, 60, 0, 63, uint16_t(d.awdlAggQueue), 0};
        d.iwm_awdl_ba_notif(&sc, &ba);
        assert(d.awdlBaEmptyWithReady == 1);
        assert(d.awdlBaRefillKicks == 1);
        assert(d.awdlBaRefillFrames == 64);
        assert(sc.txq[d.awdlAggQueue].queued == 64);
        assert(d.ctrl.serviceCalls == 2);
        assert(d.lqApplyCalls == 0);
    }
    {
        // 2) No refill while hardware-paused or in foreign-channel Away window.
        ItlIwm d;
        iwm_softc sc;
        seedRing(sc, d.awdlAggQueue, 40);
        d.ctrl.readyFrames = 80;
        d.awdlPeerTxPaused = true;
        iwm_ba_notif ba{0, 40, 40, 0, 40, uint16_t(d.awdlAggQueue), 0};
        d.iwm_awdl_ba_notif(&sc, &ba);
        assert(d.awdlBaEmptyWithReady == 1);
        assert(d.awdlBaRefillKicks == 0 && sc.txq[d.awdlAggQueue].queued == 0);

        seedRing(sc, d.awdlAggQueue, 40);
        d.awdlPeerTxPaused = false;
        d.awdlAwSyncGate.foreignAway = true;
        d.iwm_awdl_ba_notif(&sc, &ba);
        assert(d.awdlBaRefillKicks == 0 && sc.txq[d.awdlAggQueue].queued == 0);
    }
    {
        // 3a) For aggCap=128 (watermark 80), draining 120->70 triggers refill to 128.
        ItlIwm d;
        iwm_softc sc;
        seedRing(sc, d.awdlAggQueue, 120);
        d.ctrl.readyFrames = 80;
        iwm_ba_notif ba{0, 50, 50, 0, 50, uint16_t(d.awdlAggQueue), 0};
        d.iwm_awdl_ba_notif(&sc, &ba);
        assert(d.awdlBaEmptyWithReady == 0);
        assert(d.awdlBaRefillKicks == 1);
        assert(d.awdlBaRefillFrames == 58);
        assert(sc.txq[d.awdlAggQueue].queued == 128);
    }
    {
        // 3b) For aggCap=128 (watermark 80), draining 120->90 does NOT trigger refill.
        ItlIwm d;
        iwm_softc sc;
        seedRing(sc, d.awdlAggQueue, 120);
        d.ctrl.readyFrames = 80;
        iwm_ba_notif ba{0, 30, 30, 0, 30, uint16_t(d.awdlAggQueue), 0};
        d.iwm_awdl_ba_notif(&sc, &ba);
        assert(d.awdlBaEmptyWithReady == 0);
        assert(d.awdlBaRefillKicks == 0 && sc.txq[d.awdlAggQueue].queued == 90);
    }
    {
        // 3b2) Within 10 ms foreign-channel drain window, draining 120->70 does NOT refill.
        ItlIwm d;
        iwm_softc sc;
        seedRing(sc, d.awdlAggQueue, 120);
        d.ctrl.readyFrames = 80;
        d.awdlAwSyncGate.foreignDrain = true;
        iwm_ba_notif ba{0, 50, 50, 0, 50, uint16_t(d.awdlAggQueue), 0};
        d.iwm_awdl_ba_notif(&sc, &ba);
        assert(d.awdlBaEmptyWithReady == 0);
        assert(d.awdlBaRefillKicks == 0 && sc.txq[d.awdlAggQueue].queued == 70);
    }
    {
        // 3c) Small peer window (aggCap=32) still uses half-window watermark (16).
        ItlIwm d;
        iwm_softc sc;
        d.awdlBaPeerWindow = 32;
        seedRing(sc, d.awdlAggQueue, 30);
        d.ctrl.readyFrames = 80;
        iwm_ba_notif baNoRefill{0, 10, 10, 0, 10, uint16_t(d.awdlAggQueue), 0};
        d.iwm_awdl_ba_notif(&sc, &baNoRefill);
        assert(d.awdlBaEmptyWithReady == 0);
        assert(d.awdlBaRefillKicks == 0 && sc.txq[d.awdlAggQueue].queued == 20);

        seedRing(sc, d.awdlAggQueue, 30);
        d.ctrl.readyFrames = 80;
        iwm_ba_notif baRefill{0, 20, 20, 0, 20, uint16_t(d.awdlAggQueue), 0};
        d.iwm_awdl_ba_notif(&sc, &baRefill);
        assert(d.awdlBaEmptyWithReady == 0);
        assert(d.awdlBaRefillKicks == 1);
        assert(d.awdlBaRefillFrames == 22);
        assert(sc.txq[d.awdlAggQueue].queued == 32);
    }
    {
        // 4) Tick-path pump (allowLqInit=true) with <=32 frames calls serviceTransmit once
        // and initializes LQ on first unicast frame.
        ItlIwm d;
        iwm_softc sc;
        d.awdlLqApplied = false;
        d.ctrl.readyFrames = 20;
        const unsigned pushed = d.iwm_awdl_tx_pump(&sc, sc.sc_awdl_addr, 64, true);
        assert(pushed == 20 && d.ctrl.serviceCalls == 1 && d.lqApplyCalls == 1);
    }
    puts("iwm AWDL BA completion-driven refill and Skywalk service pump: passed");
    return 0;
}
'''


with tempfile.TemporaryDirectory(prefix="forbiddenitlwm-iwm-tx-") as directory:
    cpp = Path(directory) / "iwm_tx_lifecycle.cpp"
    exe = Path(directory) / "iwm_tx_lifecycle"
    cpp.write_text(program)
    subprocess.run(["xcrun", "clang++", "-std=c++14", "-fsanitize=address,undefined", str(cpp), "-o", str(exe)],
                   check=True)
    subprocess.run([str(exe)], check=True)
    cpp2 = Path(directory) / "iwm_tx_submit.cpp"
    exe2 = Path(directory) / "iwm_tx_submit"
    cpp2.write_text(submit_program)
    subprocess.run(["xcrun", "clang++", "-std=c++14", "-I" + str(root / "include"),
                    "-fsanitize=address,undefined", str(cpp2), "-o", str(exe2)],
                   check=True)
    subprocess.run([str(exe2)], check=True)
    cpp3 = Path(directory) / "iwm_ba_refill.cpp"
    exe3 = Path(directory) / "iwm_ba_refill"
    cpp3.write_text(ba_refill_program)
    subprocess.run(["xcrun", "clang++", "-std=c++14", "-I" + str(root / "include"),
                    "-fsanitize=address,undefined", str(cpp3), "-o", str(exe3)],
                   check=True)
    subprocess.run([str(exe3)], check=True)
