/*
 * ItlP2PProtocol.h
 * Shared ABI between ForbiddenItlwm.kext (ItlP2PUserClient / ItlIwxP2P)
 * and userspace Wi-Fi Direct / Miracast daemons (e.g. forbidden-miracastd).
 *
 * Off by default; enabled only with the -itlp2p boot-arg (zero idle firmware overhead when enabled).
 */
#ifndef ITL_P2P_PROTOCOL_H
#define ITL_P2P_PROTOCOL_H

#include <stdint.h>

#define ITL_P2P_ABI_VERSION      1U
#define ITL_P2P_SERVICE_NAME     "ItlP2PService"
#define ITL_P2P_MAX_FRAME_LEN    2048U
#define ITL_P2P_MAX_SSID_LEN     32U

/* IOUserClient externalMethod selectors */
enum ItlP2PSelector {
    kItlP2PSelectorGetStatus     = 0,  /* out: ItlP2PStatus */
    kItlP2PSelectorSetMode       = 1,  /* in:  ItlP2PModeRequest, out: ItlP2PStatus */
    kItlP2PSelectorTxMgmt        = 2,  /* in:  ItlP2PFrame */
    kItlP2PSelectorRxMgmt        = 3,  /* out: ItlP2PFrame (non-blocking dequeue) */
    kItlP2PSelectorConnectGO     = 4,  /* in:  ItlP2PConnectGORequest */
    kItlP2PSelectorInstallKey    = 5,  /* in:  ItlP2PKeyRequest */
    kItlP2PSelectorTxData        = 6,  /* in:  ItlP2PFrame (802.3 Ethernet payload) */
    kItlP2PSelectorRxData        = 7,  /* out: ItlP2PFrame (802.3 Ethernet payload) */
    kItlP2PSelectorCount         = 8
};

enum ItlP2PMode {
    kItlP2PModeIdle              = 0,  /* P2P off, AWDL fully restored */
    kItlP2PModeDiscover          = 1,  /* MAC 3 P2P_DEVICE on listen channel (e.g. ch 11) */
    kItlP2PModeClientConnecting  = 2,  /* MAC 3 P2P_STA associating to GO */
    kItlP2PModeClientConnected   = 3   /* MAC 3 P2P_STA associated + data path active */
};

enum ItlP2PKeyType {
    kItlP2PKeyTypePairwiseCCMP   = 1,  /* PTK TK (16 bytes, CCMP-128) */
    kItlP2PKeyTypeGroupCCMP      = 2   /* GTK (16 bytes, CCMP-128) */
};

#pragma pack(push, 1)

struct ItlP2PStatus {
    uint32_t abi_version;
    uint32_t enabled;            /* 1 if Wi-Fi Direct P2P service is enabled (off by default; opt-in -itlp2p) */
    uint32_t mode;               /* enum ItlP2PMode */
    uint32_t en0_channel;        /* primary STA channel (e.g. 157) */
    uint32_t p2p_channel;        /* active P2P channel */
    uint32_t shared_phy0;        /* 1 if P2P shares PHY 0 with en0 (zero off-channel!) */
    uint32_t awdl_ch6_paused;    /* 1 if AWDL ch6 was parked to borrow MAC 3 / PHY 2 */
    uint32_t mac_ctx_active;     /* 1 if firmware MAC 3 context is live */
    uint32_t sta_active;         /* 1 if firmware STA 15 (GO) is added */
    uint32_t keys_installed;     /* bit0=PTK, bit1=GTK */
    uint32_t rx_mgmt_queued;
    uint32_t rx_data_queued;
    uint32_t tx_mgmt_count;
    uint32_t rx_mgmt_count;
    uint32_t tx_data_count;
    uint32_t rx_data_count;
    uint32_t fw_last_error;
    uint8_t  p2p_mac[6];         /* locally administered P2P Device MAC */
    uint8_t  go_bssid[6];        /* connected GO BSSID */
};

struct ItlP2PModeRequest {
    uint32_t abi_version;
    uint32_t mode;               /* kItlP2PModeIdle or kItlP2PModeDiscover */
    uint32_t channel;            /* e.g. 11 for LG webOS p2p_listen_channel */
    uint32_t dwell_ms;           /* Time Event dwell duration (e.g. 500..2000 ms) */
};

struct ItlP2PConnectGORequest {
    uint32_t abi_version;
    uint32_t channel;            /* operating channel negotiated with GO (e.g. 157) */
    uint32_t bandwidth_mhz;      /* 20, 40, or 80 */
    uint8_t  go_bssid[6];
    uint8_t  ssid_len;
    uint8_t  reserved;
    uint8_t  ssid[ITL_P2P_MAX_SSID_LEN];
};

struct ItlP2PKeyRequest {
    uint32_t abi_version;
    uint32_t key_type;           /* enum ItlP2PKeyType */
    uint8_t  key_index;          /* 0 for PTK, 1..3 for GTK */
    uint8_t  key_len;            /* 16 for CCMP-128 */
    uint8_t  reserved[2];
    uint8_t  key[32];
    uint8_t  rsc[8];
};

struct ItlP2PFrame {
    uint32_t abi_version;
    uint32_t length;             /* 0 means queue empty on Rx */
    uint32_t channel;            /* channel on which frame was RX'd or should TX */
    int32_t  rssi;               /* dBm on RX */
    uint64_t timestamp_us;       /* monotonic clock */
    uint8_t  data[ITL_P2P_MAX_FRAME_LEN];
};

#pragma pack(pop)

#endif /* ITL_P2P_PROTOCOL_H */
