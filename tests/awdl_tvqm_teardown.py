"""Exercise production iwx_tvqm_enable_txq fail-path disable and awdlCh6TxSetup flush-before-REMOVE_STA (#148).

Host mocks only; does not exercise DMA, interrupts, or firmware.
"""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / "itlwm/hal_iwx/ItlIwx.cpp").read_text()

def extract_fn(signature: str) -> str:
    start = source.index(signature)
    end = source.index("\n}\n", start) + 3
    return source[start:end]

tvqm_fn = extract_fn("int ItlIwx::\niwx_tvqm_enable_txq(")
ch6_fn = extract_fn("int ItlIwx::\nawdlCh6TxSetup(")
mld_remove_fn = extract_fn("int ItlIwx::\niwx_mld_txq_remove_fw(")
owner_start = source.index("#define IWX_MLD_QUEUE_OWNER_FREE")
owners = "\n".join(line for line in source[owner_start:owner_start + 600].splitlines()
                   if line.startswith("#define IWX_MLD_QUEUE_OWNER_"))
assert owners.count("#define") == 5

program = r"""
#define AIRPORT_VTD 1
#include <algorithm>
#include <cassert>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "iwx_mld_data.h"

// MLD_OWNERS
#define IWX_WIDE_ID(grp, opcode) (((grp) << 8) | (opcode))
#define htole16(x) static_cast<uint16_t>(x)
#define htole32(x) static_cast<uint32_t>(x)
#define htole64(x) static_cast<uint64_t>(x)
#define le16toh(x) static_cast<uint16_t>(x)
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define nitems(a) ARRAY_SIZE(a)
#define XYLog(...) ((void)0)
#define awdlLog(...) ((void)0)
#define DEVNAME(sc) "host"
#define IEEE80211_ADDR_COPY(dst, src) memcpy(dst, src, 6)
#define IWX_FW_CMD_ID_AND_COLOR(id, color) ((id) | ((color) << 8))
#define IWX_TFD_QUEUE_CB_SIZE(x) (x)

enum {
    IWX_TX_QUEUE_CFG_ENABLE_QUEUE = 1 << 0,
    IWX_SCD_QUEUE_CFG = 0x1d,
    IWX_CMD_WANT_RESP = 1 << 0,
    IWX_CMD_FAILED_MSK = 1 << 7,
    IWX_INVALID_QUEUE = -1,
    IWX_DEVICE_FAMILY_AX210 = 3,
    IWX_FIRST_TB_SIZE_ALIGN = 64,
    MCLBYTES = 2048,
    IWX_TFH_NUM_TBS = 25,
    BUS_DMA_NOWAIT = 0,
    IWX_DQA_CMD_QUEUE = 0,
    IWX_DQA_AUX_QUEUE = 1,
    IWX_QID_MGMT = 1,
    IWX_STATION_ID = 0,
    IWX_AUX_STA_ID = 1,
    IWX_MONITOR_STA_ID = 12,
    IWX_MIN_256_BA_QUEUE_SIZE_GEN3 = 1024,
    kAwdlBaStationId = 3,
    kAwdlCh6TxStaId = 15,
    kAwdlSchedCh6MacId = 3,
    IWX_LONG_GROUP = 1,
    IWX_ADD_STA = 0x18,
    IWX_REMOVE_STA = 0x19,
    IWX_FW_CMD_VER_UNKNOWN = 255,
    IWX_FLAG_SHUTDOWN = 1 << 0,
    IWX_FLAG_HW_ERR = 1 << 1,
    IWX_FLAG_STA_ACTIVE = 1 << 2,
    IWX_MGMT_TID = 15,
    IWX_DEFAULT_QUEUE_SIZE = 256,
    IWX_STA_GENERAL_PURPOSE = 1,
    IWX_STA_FLG_FAT_EN_20MHZ = 0,
    IWX_STA_FLG_MIMO_EN_SISO = 0,
    IWX_STA_FLG_FAT_EN_MSK = 1,
    IWX_STA_FLG_MIMO_EN_MSK = 2,
    IWX_ADD_STA_SUCCESS = 1,
    IWX_ADD_STA_STATUS_MASK = 255,
    IEEE80211_M_STA = 1,
    IEEE80211_M_MONITOR = 2,
    IEEE80211_S_SCAN = 1,
    IEEE80211_S_RUN = 5,
};

using bus_addr_t = uint64_t;
using OSObject = void;
using IOReturn = int;
struct Loop { bool inGate() { return true; } };
struct Gate { int runAction(IOReturn (*a)(OSObject *, void *, void *, void *, void *), void *p0, void *p1) { return a(nullptr, p0, p1, nullptr, nullptr); } };
static uint8_t etheranyaddr[6] = {};

struct iwx_tfh_tfd { uint8_t b[4]; };
struct iwx_gen3_bc_tbl { uint8_t b[4]; };
struct iwx_agn_scd_bc_tbl { uint8_t b[4]; };
struct iwx_device_cmd { uint8_t b[4]; };

struct iwx_tx_queue_cfg_cmd {
    uint8_t sta_id;
    uint8_t tid;
    uint16_t flags;
    uint32_t cb_size;
    uint64_t byte_cnt_addr;
    uint64_t tfdq_addr;
};
struct iwx_tx_queue_cfg_rsp {
    uint16_t queue_number;
    uint16_t flags;
    uint16_t write_pointer;
    uint16_t reserved;
};
struct iwx_cmd_header { uint8_t code, group_id, idx, qid; };
struct iwx_rx_packet {
    iwx_cmd_header hdr;
    uint8_t data[sizeof(iwx_tx_queue_cfg_rsp)];
};
struct iwx_host_cmd {
    uint32_t id = 0;
    uint16_t len[2] = {};
    const void *data[2] = {};
    uint32_t flags = 0;
    size_t resp_pkt_len = 0;
    iwx_rx_packet *resp_pkt = nullptr;
};
struct iwx_add_sta_cmd {
    uint8_t sta_id, station_type;
    uint32_t mac_id_n_color;
    uint8_t addr[6];
    uint16_t tid_disable_tx;
    uint32_t station_flags, station_flags_msk;
};
struct iwx_rm_sta_cmd { uint8_t sta_id; };

struct DmaTag {
    uint32_t epochVal = 1;
    unsigned deferCount = 0;
    uint32_t freeNow = 32U * 1024U * 1024U;
    uint32_t freeBytes() const { return freeNow; }
    uint32_t epoch() const { return epochVal; }
    void deferRecycling() { ++deferCount; }
};
struct iwx_dma_info { void *vaddr = nullptr; bus_addr_t paddr = 0; size_t size = 0; };
#include <BssAmsdu.hpp>
struct iwx_tx_data { bus_addr_t cmd_paddr = 0; void *map = nullptr; };
struct iwx_tx_ring {
    int qid = IWX_INVALID_QUEUE;
    int ring_count = 0;
    int queued = 0;
    int cur = 0;
    int tail = 0;
    uint32_t map_size = 0;
    iwx_dma_info desc_dma, bc_tbl, cmd_dma;
    iwx_tfh_tfd *desc = nullptr;
    iwx_device_cmd *cmd = nullptr;
    iwx_tx_data data[16];
};
struct TidData { int qid = -1; };
struct ieee80211com { int ic_opmode = IEEE80211_M_STA; int ic_state = IEEE80211_S_RUN; };
struct iwx_softc {
    DmaTag *sc_dmat = nullptr;
    ieee80211com sc_ic;
    int sc_generation = 1;
    int sc_flags = 0;
    int sc_device_family = IWX_DEVICE_FAMILY_AX210;
    int first_data_qid = 1;
    iwx_tx_ring txq[8];
    TidData sc_tid_data[8];
    bool sc_mld_queue_active[8] = {};
    uint8_t sc_mld_queue_owner[8] = {}, sc_mld_queue_tid[8] = {}, sc_mld_queue_sta[8] = {};
    int sc_mld_aux_qid = IWX_INVALID_QUEUE;
    int init_task = 0;
};
static bool mldApi = false;
static bool iwx_mld_api(const iwx_softc *) { return mldApi; }
static int restartTasks = 0;
static void *systq = nullptr;
static void task_add(void *, int *) { ++restartTasks; }

struct CoexBaQueueOwner { int generation, listener, peer, slot; };
namespace ItlAWDL {
static bool isPeerStation(unsigned s) { return s >= 3 && s <= 11; }
}

static bool awdlCoexTx = true, awdlCoexData = false, awdlStopping = false, awdlUnassoc = false;
static bool bssAmsduTx = false;
static uint32_t bssAmsduTxMapSize = 0, bssAmsduTxMapFallback = 0, bssAmsduTxMapBudget = 0;
static inline bool awdlCoexStateReady(const ieee80211com *ic) {
    return ic->ic_state == IEEE80211_S_RUN || (awdlUnassoc && ic->ic_state == IEEE80211_S_SCAN);
}
static bool awdlSchedCh6Added = true, awdlCh6TxStaAdded = false, awdlCh6TxOff = false;
static int awdlSchedCh6Gen = 1, awdlCh6TxGen = 1, awdlCh6TxQueue = -1;
static uint32_t awdlCh6TxSetups = 0, awdlCh6TxErr = 0;
static uint64_t awdlCh6TxServedSessionUS = 0, awdlCh6TxTplUS = 0;
static int awdlCoexQueue = -1, awdlCoexOrphanQueue = -1, awdlCoexQueueAssigned = -1;
static int awdlCoexGeneration = 1, awdlCoexOrphanGen = -1, awdlCoexBaGen = 1;
static uint32_t awdlCoexQueueWritePointer = 0;
static const char *awdlCoexQueueStage = "";
static bool awdlCoexSetupOk = true, awdlPeerCurrent = true;
static bool awdlCoexSetupCurrent(int) { return awdlCoexSetupOk; }
static bool awdlCoexBaQueueCurrent(int, int, int, int) { return awdlPeerCurrent; }
static void *awdlPeerForTxQueue(int) { return nullptr; }
static inline bool awdlGenMatches(const struct iwx_softc *sc, int qGen, bool allowPrevious) {
    return qGen == sc->sc_generation || (allowPrevious && qGen == sc->sc_generation - 1);
}
static inline bool awdlCh6TxQueueMatches(const struct iwx_softc *sc, int qid, bool allowPrevious = false) {
    return awdlCh6TxQueue >= 0 && awdlGenMatches(sc, awdlCh6TxGen, allowPrevious) && qid == awdlCh6TxQueue;
}
static int p2pGen = -1, p2pMgmtQueue = -1, p2pDataQueue = -1;
static inline bool p2pTxQueueMatches(const struct iwx_softc *sc, int qid, bool allowPrevious = false) {
    return awdlGenMatches(sc, p2pGen, allowPrevious) &&
        ((p2pMgmtQueue >= 0 && qid == p2pMgmtQueue) || (p2pDataQueue >= 0 && qid == p2pDataQueue));
}
static inline bool awdlCoexQueueMatches(const struct iwx_softc *sc, int qid, bool allowPrevious = false) {
    return awdlCoexQueue >= 0 && awdlGenMatches(sc, awdlCoexGeneration, allowPrevious) && qid == awdlCoexQueue;
}
static inline bool awdlCoexOrphanMatches(const struct iwx_softc *sc, int qid, bool allowPrevious = false) {
    return awdlCoexOrphanQueue >= 0 && awdlGenMatches(sc, awdlCoexOrphanGen, allowPrevious) &&
        qid == awdlCoexOrphanQueue;
}
static inline void *awdlPeerForTxQueueInGen(const struct iwx_softc *sc, int qid, bool allowPrevious = false) {
    return awdlGenMatches(sc, awdlCoexBaGen, allowPrevious) ? awdlPeerForTxQueue(qid) : nullptr;
}
static inline void *awdlFlowForTxQueueInGen(const struct iwx_softc *, int, bool = false) { return nullptr; }
static std::vector<int> mapSizes;      // the packet maps made, in order
static int bigMapsLeft = -1;           // 12 KB maps that still succeed; -1 no limit
static int bus_dmamap_create(DmaTag *, int size, int, int, int, int, void **m) {
    *m = nullptr;
    if (size == int(ItlBssAmsdu::kBaMapSize) && bigMapsLeft >= 0 && bigMapsLeft-- == 0) { bigMapsLeft = 0; return ENOMEM; }
    mapSizes.push_back(size);
    return 0;
}
static uint32_t IWX_AGG_SSN_TO_TXQ_IDX(uint32_t w, int n) { return n ? w % uint32_t(n) : 0; }

static std::vector<std::string> events;
static int tvqmForceRet = 0;
static bool useRealTvqm = true;
static bool cmdFailMask = false;
static int cmdSendErr = 0;
static uint16_t cmdAssignQid = 2;
static bool bumpGenInCmd = false;
static bool setHwErrInCmd = false;
static bool bumpGenInFlush = false;
static iwx_rx_packet enableRespPkt, disableRespPkt;

class ItlIwx {
public:
    Loop loop; Gate gate;
    Loop *getMainWorkLoop() { return &loop; }
    Gate *getMainCommandGate() { return &gate; }
    bool dmaDetaching = false;
    uint64_t dmaEpoch = 1;
    int awdlMonitorQueue = -1;
    int awdlMonitorGeneration = -1;
    uint32_t getTxQueueSize() { return 256; }
    unsigned retireCount = 0;
    void iwx_tx_ring_init(iwx_softc *, iwx_tx_ring *r, uint32_t) { r->ring_count = 4; }
    int iwx_dma_contig_alloc(DmaTag *, iwx_dma_info *d, size_t sz, int) {
        d->vaddr = new uint8_t[sz](); d->paddr = 0x1000; d->size = sz; return 0;
    }
    void iwx_dma_contig_retire(iwx_dma_info *d) {
        if (d && d->vaddr) {
            ++retireCount;
            events.push_back("dma-retire");
            delete[] static_cast<uint8_t *>(d->vaddr);
            d->vaddr = nullptr;
            d->paddr = 0;
            d->size = 0;
        }
    }
    void iwx_reset_tx_ring(iwx_softc *, iwx_tx_ring *) { events.push_back("ring-reset"); }
    void iwx_free_tx_ring(iwx_softc *, iwx_tx_ring *r) {
        events.push_back("ring-free");
        delete[] static_cast<uint8_t *>(r->desc_dma.vaddr); r->desc_dma.vaddr = nullptr;
        delete[] static_cast<uint8_t *>(r->bc_tbl.vaddr); r->bc_tbl.vaddr = nullptr;
        delete[] static_cast<uint8_t *>(r->cmd_dma.vaddr); r->cmd_dma.vaddr = nullptr;
    }
    uint8_t iwx_lookup_cmd_ver(iwx_softc *, int, int) { return 12; }
    size_t iwx_rx_packet_payload_len(iwx_rx_packet *) { return sizeof(iwx_tx_queue_cfg_rsp); }
    void iwx_free_resp(iwx_softc *, iwx_host_cmd *h) {
        if (h->resp_pkt) { events.push_back("free-resp"); h->resp_pkt = nullptr; }
    }
    int iwx_send_cmd(iwx_softc *sc, iwx_host_cmd *h) {
        if (mldApi) {   // only the new command exists in this firmware
            assert(h->id == IWX_WIDE_ID(IWX_MLD_DATA_PATH_GROUP, IWX_MLD_SCD_QUEUE_CONFIG));
            const auto *add = static_cast<const iwx_mld_txq_cfg_cmd *>(h->data[0]);
            assert(h->len[0] == sizeof(*add) && iwx_mld_get_le32(&add->operation) == IWX_MLD_TXQ_ADD);
            char buf[64];
            snprintf(buf, sizeof(buf), "mld-add:0x%x:%u", iwx_mld_get_le32(&add->u.add.sta_mask), add->u.add.tid);
            events.push_back(buf);
            if (cmdSendErr) return cmdSendErr;
            memset(&enableRespPkt, 0, sizeof(enableRespPkt));
            if (cmdFailMask) enableRespPkt.hdr.group_id = IWX_CMD_FAILED_MSK;
            reinterpret_cast<iwx_tx_queue_cfg_rsp *>(enableRespPkt.data)->queue_number = cmdAssignQid;
            h->resp_pkt = &enableRespPkt;
            if (bumpGenInCmd) ++sc->sc_generation;
            if (setHwErrInCmd) sc->sc_flags |= IWX_FLAG_HW_ERR;
            return 0;
        }
        assert(h->id == IWX_SCD_QUEUE_CFG);
        const auto *cmd = static_cast<const iwx_tx_queue_cfg_cmd *>(h->data[0]);
        if (cmd->flags & IWX_TX_QUEUE_CFG_ENABLE_QUEUE) {
            events.push_back("scd-enable");
            if (cmdSendErr) return cmdSendErr;
            memset(&enableRespPkt, 0, sizeof(enableRespPkt));
            if (cmdFailMask) enableRespPkt.hdr.group_id = IWX_CMD_FAILED_MSK;
            auto *rsp = reinterpret_cast<iwx_tx_queue_cfg_rsp *>(enableRespPkt.data);
            rsp->queue_number = cmdAssignQid;
            rsp->write_pointer = 0;
            h->resp_pkt = &enableRespPkt;
            if (bumpGenInCmd) ++sc->sc_generation;
            if (setHwErrInCmd) sc->sc_flags |= IWX_FLAG_HW_ERR;
            return 0;
        }
        assert(cmd->flags == 0 && cmd->cb_size == 0 && cmd->byte_cnt_addr == 0 && cmd->tfdq_addr == 0);
        events.push_back("scd-disable:" + std::to_string(cmd->sta_id) + ":" + std::to_string(cmd->tid));
        memset(&disableRespPkt, 0, sizeof(disableRespPkt));
        h->resp_pkt = &disableRespPkt;
        return 0;
    }
    int iwx_flush_sta_tids(iwx_softc *sc, int sta, uint16_t tids) {
        char buf[48];
        snprintf(buf, sizeof(buf), "flush:%d:0x%04x", sta, unsigned(tids));
        events.push_back(buf);
        if (bumpGenInFlush) ++sc->sc_generation;
        return 0;
    }
    int iwx_send_cmd_pdu_status(iwx_softc *, int cmd, size_t, void *, uint32_t *status) {
        assert(cmd == IWX_ADD_STA);
        events.push_back("sta-add");
        *status = IWX_ADD_STA_SUCCESS;
        return 0;
    }
    int iwx_send_cmd_pdu(iwx_softc *, int cmd, int, size_t length, void *data) {
        if (cmd == IWX_WIDE_ID(IWX_MLD_DATA_PATH_GROUP, IWX_MLD_SCD_QUEUE_CONFIG)) {
            const auto *rm = static_cast<const iwx_mld_txq_cfg_cmd *>(data);
            assert(mldApi && length == sizeof(*rm) && iwx_mld_get_le32(&rm->operation) == IWX_MLD_TXQ_REMOVE);
            char buf[64];
            snprintf(buf, sizeof(buf), "mld-remove:0x%x:%u", iwx_mld_get_le32(&rm->u.remove.sta_mask),
                     iwx_mld_get_le32(&rm->u.remove.tid));
            events.push_back(buf);
            return 0;
        }
        assert(cmd == IWX_REMOVE_STA);
        events.push_back("sta-remove:" + std::to_string(static_cast<iwx_rm_sta_cmd *>(data)->sta_id));
        return 0;
    }
    int iwx_tvqm_enable_txq(struct iwx_softc *sc, int tid, int ssn, uint32_t size,
                            int stationId = 0, const CoexBaQueueOwner *owner = nullptr);
    int iwx_tvqm_enable_txq_real(struct iwx_softc *sc, int tid, int ssn, uint32_t size,
                                 int stationId = 0, const CoexBaQueueOwner *owner = nullptr);
    int awdlCh6TxSetup(struct iwx_softc *sc);
    int iwx_mld_txq_remove_fw(struct iwx_softc *sc, int sta_id, int tid);
};

int ItlIwx::iwx_tvqm_enable_txq(struct iwx_softc *sc, int tid, int ssn, uint32_t size,
                                int stationId, const CoexBaQueueOwner *owner) {
    if (!useRealTvqm) { events.push_back("tvqm-stub-fail"); return tvqmForceRet; }
    return iwx_tvqm_enable_txq_real(sc, tid, ssn, size, stationId, owner);
}

// MLD_REMOVE_FN
// TVQM_FN
// CH6_FN

static bool saw(const std::string &e) {
    return std::find(events.begin(), events.end(), e) != events.end();
}
static void before(const std::string &a, const std::string &b) {
    auto ia = std::find(events.begin(), events.end(), a);
    auto ib = std::find(events.begin(), events.end(), b);
    assert(ia != events.end() && ib != events.end() && ia < ib);
}
static void resetEnv(iwx_softc &sc, DmaTag &dma) {
    events.clear();
    sc = iwx_softc{}; dma = DmaTag{}; sc.sc_dmat = &dma;
    awdlCoexTx = true; awdlCoexData = false; awdlStopping = false;
    awdlSchedCh6Added = true; awdlCh6TxStaAdded = false; awdlCh6TxOff = false;
    awdlSchedCh6Gen = 1; awdlCh6TxGen = 1; awdlCh6TxQueue = -1;
    awdlCoexQueue = -1; awdlCoexOrphanQueue = -1;
    awdlCoexGeneration = 1; awdlCoexOrphanGen = -1; awdlCoexBaGen = 1;
    awdlCoexSetupOk = true; awdlPeerCurrent = true;
    cmdFailMask = false; cmdSendErr = 0; cmdAssignQid = 2;
    bumpGenInCmd = false; setHwErrInCmd = false; bumpGenInFlush = false;
    mldApi = false; restartTasks = 0;
}
static void freeRings(ItlIwx &driver, iwx_softc &sc) {
    for (auto &ring : sc.txq) driver.iwx_free_tx_ring(&sc, &ring);
}

int main()
{
    ItlIwx driver;
    iwx_softc sc; DmaTag dma;

    // 1. iwx_tvqm_enable_txq: post-enable rejection (ch6-queue-owned) flushes the TID and disables
    //    the FW queue via SCD_QUEUE_CFG(flags=0) strictly BEFORE freeing the host ring.
    //    Clean firmware disable frees the ring without retiring buffers or poisoning the DMA arena.
    resetEnv(sc, dma);
    driver.retireCount = 0;
    useRealTvqm = true;
    awdlCoexQueue = 2; // collides with cmdAssignQid == 2
    int ret = driver.iwx_tvqm_enable_txq(&sc, IWX_MGMT_TID, 0, IWX_DEFAULT_QUEUE_SIZE, kAwdlCh6TxStaId);
    assert(ret == -EIO);
    before("scd-enable", "flush:15:0x8000");
    before("flush:15:0x8000", "scd-disable:15:15");
    before("scd-disable:15:15", "ring-free");
    assert(dma.deferCount == 0 && driver.retireCount == 0);

    // 2. iwx_tvqm_enable_txq: if SCD_QUEUE_CFG(ENABLE) fails (IWX_CMD_FAILED_MSK), do NOT flush or disable;
    //    retire only desc_dma + bc_tbl (2 buffers), never deferRecycling() for the whole arena.
    resetEnv(sc, dma);
    driver.retireCount = 0;
    useRealTvqm = true;
    cmdFailMask = true;
    ret = driver.iwx_tvqm_enable_txq(&sc, IWX_MGMT_TID, 0, IWX_DEFAULT_QUEUE_SIZE, kAwdlCh6TxStaId);
    assert(ret == -EIO);
    assert(saw("scd-enable") && saw("ring-free"));
    assert(!saw("flush:15:0x8000") && !saw("scd-disable:15:15"));
    assert(dma.deferCount == 0 && driver.retireCount == 2);

    // 3. iwx_tvqm_enable_txq: if generation changed or IWX_FLAG_HW_ERR set before fail:, skip flush/disable
    //    and retire only desc_dma + bc_tbl without global deferRecycling().
    for (int mode = 0; mode < 2; ++mode) {
        resetEnv(sc, dma);
        driver.retireCount = 0;
        useRealTvqm = true;
        sc.txq[2].queued = 1; // forces queue-busy rejection regardless of generation bump
        if (mode == 0) bumpGenInCmd = true;
        else setHwErrInCmd = true;
        ret = driver.iwx_tvqm_enable_txq(&sc, IWX_MGMT_TID, 0, IWX_DEFAULT_QUEUE_SIZE, kAwdlCh6TxStaId);
        assert(ret == -EIO);
        assert(saw("ring-free") && !saw("flush:15:0x8000") && !saw("scd-disable:15:15"));
        assert(dma.deferCount == 0 && driver.retireCount == 2);
    }

    // 4. awdlCh6TxSetup: on queue failure, flush all STA TIDs strictly BEFORE REMOVE_STA.
    resetEnv(sc, dma);
    useRealTvqm = false;
    tvqmForceRet = -EIO;
    ret = driver.awdlCh6TxSetup(&sc);
    assert(ret == EIO && awdlCh6TxOff);
    before("sta-add", "tvqm-stub-fail");
    before("tvqm-stub-fail", "flush:15:0xffff");
    before("flush:15:0xffff", "sta-remove:15");

    // 5. awdlCh6TxSetup: if firmware restarts during flush, do NOT send REMOVE_STA to the new generation.
    resetEnv(sc, dma);
    useRealTvqm = false;
    tvqmForceRet = -EIO;
    bumpGenInFlush = true;
    ret = driver.awdlCh6TxSetup(&sc);
    assert(ret == EIO);
    assert(saw("flush:15:0xffff") && !saw("sta-remove:15"));

    // 6. MLD API: a queue of each AWDL station is recorded with its station, beside the Wi-Fi station's on the same
    //    TID, and a second one for the same station and TID is refused without asking the firmware.
    resetEnv(sc, dma);
    useRealTvqm = true; mldApi = true;
    cmdAssignQid = 1;
    assert(driver.iwx_tvqm_enable_txq(&sc, IWX_MGMT_TID, 0, IWX_DEFAULT_QUEUE_SIZE, IWX_STATION_ID) == 1);
    cmdAssignQid = 4;
    assert(driver.iwx_tvqm_enable_txq(&sc, IWX_MGMT_TID, 0, IWX_DEFAULT_QUEUE_SIZE, kAwdlCh6TxStaId) == 4);
    assert(saw("mld-add:0x1:15") && saw("mld-add:0x8000:15"));
    assert(sc.sc_mld_queue_active[4] && sc.sc_mld_queue_sta[4] == kAwdlCh6TxStaId && sc.sc_mld_queue_tid[4] == IWX_MGMT_TID &&
           sc.sc_mld_queue_owner[4] == IWX_MLD_QUEUE_OWNER_AWDL);
    assert(sc.sc_mld_queue_sta[1] == IWX_STATION_ID && sc.sc_mld_queue_owner[1] == IWX_MLD_QUEUE_OWNER_PEER_MGMT);
    size_t sent = events.size();
    cmdAssignQid = 5;
    assert(driver.iwx_tvqm_enable_txq(&sc, IWX_MGMT_TID, 0, IWX_DEFAULT_QUEUE_SIZE, kAwdlCh6TxStaId) == -EBUSY);
    assert(events.size() == sent);
    // A number that another queue holds: the new pair is removed, and the old queue is untouched.
    cmdAssignQid = 4;
    assert(driver.iwx_tvqm_enable_txq(&sc, IWX_MGMT_TID, 0, IWX_DEFAULT_QUEUE_SIZE, IWX_MONITOR_STA_ID) == -EIO);
    assert(saw("mld-remove:0x1000:15") && !saw("mld-remove:0x8000:15") && !restartTasks);
    assert(sc.sc_mld_queue_active[4] && sc.sc_mld_queue_sta[4] == kAwdlCh6TxStaId);
    freeRings(driver, sc);

    // 7. MLD API: a queue the host rejects is flushed and removed in the firmware before its ring is freed.
    resetEnv(sc, dma);
    driver.retireCount = 0;
    mldApi = true;
    awdlCoexQueue = 2;
    assert(driver.iwx_tvqm_enable_txq(&sc, IWX_MGMT_TID, 0, IWX_DEFAULT_QUEUE_SIZE, kAwdlCh6TxStaId) == -EIO);
    before("mld-add:0x8000:15", "flush:15:0x8000");
    before("flush:15:0x8000", "mld-remove:0x8000:15");
    before("mld-remove:0x8000:15", "ring-free");
    assert(dma.deferCount == 0 && driver.retireCount == 0 && !sc.sc_mld_queue_active[2]);

    // 8. MLD API: nothing more is sent after a refused command, or once the firmware restarted or failed.
    for (int mode = 0; mode < 4; ++mode) {
        resetEnv(sc, dma);
        driver.retireCount = 0;
        mldApi = true;
        awdlCoexQueue = 2;
        cmdFailMask = mode == 0; cmdSendErr = mode == 1 ? EIO : 0;
        bumpGenInCmd = mode == 2; setHwErrInCmd = mode == 3;
        if (mode == 2) sc.txq[2].queued = 1;
        assert(driver.iwx_tvqm_enable_txq(&sc, IWX_MGMT_TID, 0, IWX_DEFAULT_QUEUE_SIZE, kAwdlCh6TxStaId) < 0);
        assert(saw("ring-free") && !saw("flush:15:0x8000") && !saw("mld-remove:0x8000:15"));
        assert(!sc.sc_mld_queue_active[2]);
        assert(dma.deferCount == 0 && driver.retireCount == 2);
    }

    // 6. iwx_tvqm_enable_txq: fwqid 1 succeeds unassociated (awdlUnassoc, cmdver 12, !STA_ACTIVE)
    //    even if first_data_qid == 1, and is rejected as queue-owned when STA_ACTIVE is set or awdlUnassoc is off.
    resetEnv(sc, dma);
    useRealTvqm = true;
    awdlUnassoc = true;
    cmdAssignQid = 1;
    ret = driver.iwx_tvqm_enable_txq(&sc, IWX_MGMT_TID, 0, IWX_DEFAULT_QUEUE_SIZE, IWX_MONITOR_STA_ID);
    assert(ret == 1);
    resetEnv(sc, dma);
    useRealTvqm = true;
    awdlUnassoc = false;
    cmdAssignQid = 1;
    ret = driver.iwx_tvqm_enable_txq(&sc, IWX_MGMT_TID, 0, IWX_DEFAULT_QUEUE_SIZE, IWX_MONITOR_STA_ID);
    assert(ret == -EIO && std::string(awdlCoexQueueStage) == "queue-owned");
    resetEnv(sc, dma);
    useRealTvqm = true;
    awdlUnassoc = true;
    sc.sc_flags = IWX_FLAG_STA_ACTIVE;
    cmdAssignQid = 1;
    ret = driver.iwx_tvqm_enable_txq(&sc, IWX_MGMT_TID, 0, IWX_DEFAULT_QUEUE_SIZE, IWX_MONITOR_STA_ID);
    assert(ret == -EIO && std::string(awdlCoexQueueStage) == "queue-owned");

    // 9. -itlwmamsdutx: a Wi-Fi data queue takes 12 KB buffers only while the pool's reserve stays free, every other
    //    queue keeps the default, and one failed 12 KB buffer puts the rest of the ring on small ones.
    const int big = int(ItlBssAmsdu::kBaMapSize), small = MCLBYTES;
    struct { bool on; uint32_t free; int left, sta, tid; std::vector<int> maps; uint32_t mapSize, budget, fallback; } rings[] = {
        {false, 32U << 20, -1, IWX_STATION_ID, 0, {small, small, small, small}, 0, 0, 0},
        {true, 32U << 20, -1, IWX_STATION_ID, 0, {big, big, big, big}, 12288, 0, 0},
        {true, ItlBssAmsdu::kPoolReserve, -1, IWX_STATION_ID, 0, {small, small, small, small}, 4096, 1, 0},
        {true, 32U << 20, 1, IWX_STATION_ID, 0, {big, small, small, small}, 4096, 0, 1},
        {true, 32U << 20, -1, kAwdlBaStationId, 0, {small, small, small, small}, 0, 0, 0},
        {true, 32U << 20, -1, IWX_STATION_ID, IWX_MGMT_TID, {small, small, small, small}, 0, 0, 0},
    };
    for (const auto &want : rings) {
        resetEnv(sc, dma);
        useRealTvqm = true;
        cmdAssignQid = 4;
        bssAmsduTx = want.on; dma.freeNow = want.free; bigMapsLeft = want.left;
        bssAmsduTxMapSize = bssAmsduTxMapBudget = bssAmsduTxMapFallback = 0;
        mapSizes.clear();
        assert(driver.iwx_tvqm_enable_txq(&sc, want.tid, 0, IWX_DEFAULT_QUEUE_SIZE, want.sta) == 4);
        assert(mapSizes == want.maps);
        assert(sc.txq[4].map_size == want.mapSize && bssAmsduTxMapSize == want.mapSize);
        assert(bssAmsduTxMapBudget == want.budget && bssAmsduTxMapFallback == want.fallback);
        freeRings(driver, sc);
    }
    bssAmsduTx = false; bigMapsLeft = -1;

    std::puts("TVQM fail-path disable and awdlCh6TxSetup flush-before-REMOVE_STA: passed (host mocks only)");
    return 0;
}
"""

tvqm_renamed = tvqm_fn.replace("int ItlIwx::\niwx_tvqm_enable_txq(", "int ItlIwx::\niwx_tvqm_enable_txq_real(", 1)
program = program.replace("// MLD_OWNERS", owners).replace("// MLD_REMOVE_FN", mld_remove_fn)
program = program.replace("// TVQM_FN", tvqm_renamed).replace("// CH6_FN", ch6_fn)

with tempfile.TemporaryDirectory(prefix="forbiddenitlwm-tvqm-") as directory:
    src = Path(directory) / "test.cpp"
    src.write_text(program)
    out = Path(directory) / "test"
    subprocess.run(["xcrun", "clang++", "-std=c++14", "-fsanitize=address,undefined",
                    "-I" + str(root / "include"), "-I" + str(root / "itlwm/hal_iwx"), str(src), "-o", str(out)], check=True)
    subprocess.run([str(out)], check=True)
