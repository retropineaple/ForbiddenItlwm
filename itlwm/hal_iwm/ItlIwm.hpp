/*
* Copyright (C) 2020  钟先耀
*
* This program is free software; you can redistribute it and/or modify
* it under the terms of the GNU General Public License as published by
* the Free Software Foundation; either version 2 of the License, or
* (at your option) any later version.
*
* This program is distributed in the hope that it will be useful,
* but WITHOUT ANY WARRANTY; without even the implied warranty of
* MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
* GNU General Public License for more details.
*/

#ifndef ItlIwm_hpp
#define ItlIwm_hpp

#include <compat.h>
#include "itlhdr.h"
#include <linux/kernel.h>

#include <IOKit/IOWorkLoop.h>
#include <IOKit/network/IOGatedOutputQueue.h>
#include <libkern/c++/OSString.h>
#include <IOKit/IOService.h>
#include <IOKit/pci/IOPCIDevice.h>
#include <IOKit/IOLib.h>
#include <libkern/OSKextLib.h>
#include <libkern/c++/OSMetaClass.h>
#include <IOKit/IOFilterInterruptEventSource.h>

#include <HAL/ItlHalService.hpp>
#include <HAL/ItlDriverInfo.hpp>
#include <HAL/ItlDriverController.hpp>
#include "ItlAWDLTargets.hpp"
constexpr int kIwmAwdlPeerStaId = 3;
#if defined(ITL_AWDL_NATIVE) && defined(AIRPORT_VTD)
#include "IwmAWDLPolicy.hpp"
#include "IwmAWDLRoc.hpp"
#include <AWDLPeerSchedule.hpp>
#include <AWDLIwmSyncGate.hpp>
#include <AWDLBlockAck.hpp>
#include <AWDLIwmDataActivity.hpp>
#include <AWDLIwmRxReorder.hpp>
#include <AWDLIwmTxRate.hpp>
#include <AWDLPeerProbe.hpp>
#include <AWDLElection.hpp>
#include <AWDLIwmSyncSched.hpp>
#endif
namespace ItlIwmAWDL { struct RocMccProfile; }

class ItlIwm : public ItlHalService, ItlDriverInfo, ItlDriverController {
    OSDeclareDefaultStructors(ItlIwm)
    
public:
    //kext
    void free() override;
    virtual bool attach(IOPCIDevice *device) override;
    virtual void detach(IOPCIDevice *device) override;
#ifdef AIRPORT_VTD
    bool inRateControlGate() {
        return getMainWorkLoop()->inGate();
    }

    template <typename Action>
    IOReturn runRateControlAction(Action action) {
        if (inRateControlGate())
            return action();
        return getMainCommandGate()->runAction(
            [](OSObject *, void *arg0, void *, void *, void *) -> IOReturn {
                return (*static_cast<Action *>(arg0))();
            }, &action);
    }
#endif
    IOReturn enable(IONetworkInterface *netif) override;
    IOReturn disable(IONetworkInterface *netif) override;
    virtual struct ieee80211com *get80211Controller() override;
#ifdef AIRPORT_WCL
    IOReturn setScanHomeAwayTime(uint32_t milliseconds) override {
        com.sc_ic.ic_wcl_scan_away_time_ms = milliseconds;
        return kIOReturnSuccess;
    }
#endif
    
    static bool intrFilter(OSObject *object, IOFilterInterruptEventSource *src);
    static IOReturn _iwm_start_task(OSObject *target, void *arg0, void *arg1, void *arg2, void *arg3);
    
    void releaseAll();
    
    struct _ifnet *getIfp();
    struct iwm_softc *getSoft();
    IOEthernetInterface *getNetworkInterface();
    
    virtual ItlDriverInfo *getDriverInfo() override;
    
    virtual ItlDriverController *getDriverController() override;
    
    //driver info
    virtual const char *getFirmwareVersion() override;
    
    virtual int16_t getBSSNoise() override;
    
    virtual bool is5GBandSupport() override;
    
    virtual int getTxNSS() override;
    
    virtual const char *getFirmwareName() override;
    
    virtual UInt32 supportedFeatures() override;

    virtual const char *getFirmwareCountryCode() override;

    virtual uint32_t getTxQueueSize() override;
    
    //driver controller
    virtual void clearScanningFlags() override;
    
    virtual IOReturn setMulticastList(IOEthernetAddress *addr, int count) override;
    
    //utils
    int    iwm_send_bt_init_conf(struct iwm_softc *);
    
    //fw
    static uint8_t iwm_fw_valid_tx_ant(struct iwm_softc *sc);
    static uint8_t iwm_fw_valid_rx_ant(struct iwm_softc *sc);
    void    iwm_toggle_tx_ant(struct iwm_softc *sc, uint8_t *ant);
    uint32_t iwm_get_tx_ant(struct iwm_softc *sc, struct ieee80211_node *ni,
                            int type, struct ieee80211_frame *wh);
    
    //scan
    uint8_t iwm_umac_scan_fill_channels(struct iwm_softc *sc,
                                        struct iwm_scan_channel_cfg_umac *chan, int n_ssids, int bgscan);
    
    //coex
    uint16_t iwm_coex_agg_time_limit(struct iwm_softc *, struct ieee80211_node *);
    uint8_t iwm_coex_tx_prio(struct iwm_softc *, struct ieee80211_frame *, uint8_t);
    static bool iwm_coex_is_ant_avail(struct iwm_softc *, u8);
    static bool iwm_coex_is_mimo_allowed(struct iwm_softc *, struct ieee80211_node *);
    static bool iwm_coex_is_tpc_allowed(struct iwm_softc *, bool);
    static bool iwm_coex_is_shared_ant_avail(struct iwm_softc *);
    
    uint8_t iwm_lookup_cmd_ver(struct iwm_softc *, uint8_t, uint8_t);
    int    iwm_store_cscheme(struct iwm_softc *, uint8_t *, size_t);
    int    iwm_firmware_store_section(struct iwm_softc *, enum iwm_ucode_type,
                                      uint8_t *, size_t);
    int    iwm_set_default_calib(struct iwm_softc *, const void *);
    void    iwm_fw_info_free(struct iwm_fw_info *);
    int    iwm_read_firmware(struct iwm_softc *, enum iwm_ucode_type);
    uint32_t iwm_read_prph_unlocked(struct iwm_softc *, uint32_t);
    uint32_t iwm_read_prph(struct iwm_softc *, uint32_t);
    void    iwm_write_prph_unlocked(struct iwm_softc *, uint32_t, uint32_t);
    void    iwm_write_prph(struct iwm_softc *, uint32_t, uint32_t);
    void    iwm_write_prph64(struct iwm_softc *, uint64_t, uint64_t);
    int    iwm_read_mem(struct iwm_softc *, uint32_t, void *, int);
    int    iwm_write_mem(struct iwm_softc *, uint32_t, const void *, int);
    int    iwm_write_mem32(struct iwm_softc *, uint32_t, uint32_t);
    int    iwm_poll_bit(struct iwm_softc *, int, uint32_t, uint32_t, int);
    int    iwm_nic_lock(struct iwm_softc *);
    void    iwm_nic_assert_locked(struct iwm_softc *);
    void    iwm_nic_unlock(struct iwm_softc *);
    void    iwm_set_bits_mask_prph(struct iwm_softc *, uint32_t, uint32_t,
                                   uint32_t);
    void    iwm_set_bits_prph(struct iwm_softc *, uint32_t, uint32_t);
    void    iwm_clear_bits_prph(struct iwm_softc *, uint32_t, uint32_t);
    int    iwm_dma_contig_alloc(bus_dma_tag_t, struct iwm_dma_info *, bus_size_t, bus_size_t);
    void    iwm_dma_contig_free(struct iwm_dma_info *);
    int    iwm_alloc_rx_ring(struct iwm_softc *, struct iwm_rx_ring *);
    void    iwm_disable_rx_dma(struct iwm_softc *);
    void    iwm_reset_rx_ring(struct iwm_softc *, struct iwm_rx_ring *);
    void    iwm_free_rx_ring(struct iwm_softc *, struct iwm_rx_ring *);
    int    iwm_alloc_tx_ring(struct iwm_softc *, struct iwm_tx_ring *, int);
    void    iwm_reset_tx_ring(struct iwm_softc *, struct iwm_tx_ring *);
    void    iwm_free_tx_ring(struct iwm_softc *, struct iwm_tx_ring *);
    void    iwm_enable_rfkill_int(struct iwm_softc *);
    int    iwm_check_rfkill(struct iwm_softc *);
    void    iwm_enable_interrupts(struct iwm_softc *);
    void    iwm_enable_fwload_interrupt(struct iwm_softc *);
    void    iwm_restore_interrupts(struct iwm_softc *);
    void    iwm_disable_interrupts(struct iwm_softc *);
    void    iwm_ict_reset(struct iwm_softc *);
    int    iwm_set_hw_ready(struct iwm_softc *);
    int    iwm_prepare_card_hw(struct iwm_softc *);
    void    iwm_apm_config(struct iwm_softc *);
    int    iwm_apm_init(struct iwm_softc *);
    void    iwm_apm_stop(struct iwm_softc *);
    int    iwm_allow_mcast(struct iwm_softc *);
    void    iwm_init_msix_hw(struct iwm_softc *);
    void    iwm_conf_msix_hw(struct iwm_softc *, int);
    int    iwm_clear_persistence_bit(struct iwm_softc *);
    int    iwm_start_hw(struct iwm_softc *);
    void    iwm_stop_device(struct iwm_softc *);
    void    iwm_nic_config(struct iwm_softc *);
    int    iwm_nic_rx_init(struct iwm_softc *);
    int    iwm_nic_rx_legacy_init(struct iwm_softc *);
    int    iwm_nic_rx_mq_init(struct iwm_softc *);
    int    iwm_nic_tx_init(struct iwm_softc *);
    int    iwm_nic_init(struct iwm_softc *);
    int    iwm_enable_ac_txq(struct iwm_softc *, int, int);
    int    iwm_enable_txq(struct iwm_softc *, int, int, int, int, int, int);
    int    iwm_disable_txq(struct iwm_softc *, uint8_t, uint8_t, uint8_t);
    int    iwm_enable_default_tx_queues(struct iwm_softc *);
    int    iwm_disable_tx_queues(struct iwm_softc *);
    int    iwm_post_alive(struct iwm_softc *);
    struct iwm_phy_db_entry *iwm_phy_db_get_section(struct iwm_softc *, uint16_t,
                                                    uint16_t);
    int    iwm_phy_db_set_section(struct iwm_softc *,
                                  struct iwm_calib_res_notif_phy_db *);
    int    iwm_is_valid_channel(uint16_t);
    uint8_t    iwm_ch_id_to_ch_index(uint16_t);
    uint16_t iwm_channel_id_to_papd(uint16_t);
    uint16_t iwm_channel_id_to_txp(struct iwm_softc *, uint16_t);
    int    iwm_phy_db_get_section_data(struct iwm_softc *, uint32_t, uint8_t **,
                                       uint16_t *, uint16_t);
    int    iwm_send_phy_db_cmd(struct iwm_softc *, uint16_t, uint16_t, void *);
    int    iwm_phy_db_send_all_channel_groups(struct iwm_softc *, uint16_t,
                                              uint8_t);
    int    iwm_send_phy_db_data(struct iwm_softc *);
    void    iwm_te_v2_to_v1(const struct iwm_time_event_cmd_v2 *,
                            struct iwm_time_event_cmd_v1 *);
    int    iwm_send_time_event_cmd(struct iwm_softc *,
                                   const struct iwm_time_event_cmd *);
    void    iwm_protect_session(struct iwm_softc *, struct iwm_node *, uint32_t,
                                uint32_t);
    void    iwm_unprotect_session(struct iwm_softc *, struct iwm_node *);
    int    iwm_nvm_read_chunk(struct iwm_softc *, uint16_t, uint16_t, uint16_t,
                              uint8_t *, uint16_t *);
    int    iwm_nvm_read_section(struct iwm_softc *, uint16_t, uint8_t *,
                                uint16_t *, size_t);
    void    iwm_init_channel_map(struct iwm_softc *, const uint16_t * const,
                                 const uint8_t *nvm_channels, size_t nchan);
    int    iwm_mimo_enabled(struct iwm_softc *);
    void    iwm_setup_ht_rates(struct iwm_softc *);
    void    iwm_setup_vht_rates(struct iwm_softc *);
    static void    iwm_mac_ctxt_task(void *);
    static void    iwm_chan_ctxt_task(void *);
    static void    iwm_updateprot(struct ieee80211com *);
    static void    iwm_updateslot(struct ieee80211com *);
    static void    iwm_updateedca(struct ieee80211com *);
    static void    iwm_updatedtim(struct ieee80211com *);
    void   iwm_init_reorder_buffer(struct iwm_reorder_buffer *, uint16_t,
                                   uint16_t);
    void   iwm_clear_reorder_buffer(struct iwm_softc *, struct iwm_rxba_data *);
    static int    iwm_ampdu_rx_start(struct ieee80211com *, struct ieee80211_node *,
                                     uint8_t);
    static void    iwm_ampdu_rx_stop(struct ieee80211com *, struct ieee80211_node *,
                                     uint8_t);
    static void   iwm_rx_ba_session_expired(void *);
    static void   iwm_reorder_timer_expired(void *);
    static uint8_t iwm_num_of_ant(uint8_t mask);
    int    iwm_sta_rx_agg(struct iwm_softc *, struct ieee80211_node *, uint8_t,
                           uint16_t, uint16_t, int, int);
    static int    iwm_ampdu_tx_start(struct ieee80211com *, struct ieee80211_node *,
                              uint8_t);
    static void    iwm_ampdu_tx_stop(struct ieee80211com *, struct ieee80211_node *,
                              uint8_t);
    static void     iwm_update_chw(struct ieee80211com *);
    int iwm_sta_tx_agg(struct iwm_softc *, struct ieee80211_node *,
                        uint8_t, uint8_t, uint16_t, int);
    static void    iwm_ba_task(void *);
    
    int    iwm_parse_nvm_data(struct iwm_softc *, const uint16_t *,
                              const uint16_t *, const uint16_t *,
                              const uint16_t *, const uint16_t *,
                              const uint16_t *, int);
    void    iwm_set_hw_address_8000(struct iwm_softc *, struct iwm_nvm_data *,
                                    const uint16_t *, const uint16_t *);
    int    iwm_parse_nvm_sections(struct iwm_softc *, struct iwm_nvm_section *);
    int    iwm_nvm_init(struct iwm_softc *);
    int    iwm_firmware_load_sect(struct iwm_softc *, uint32_t, const uint8_t *,
                                  uint32_t);
    int    iwm_firmware_load_chunk(struct iwm_softc *, uint32_t, const uint8_t *,
                                   uint32_t);
    int    iwm_load_firmware_7000(struct iwm_softc *, enum iwm_ucode_type);
    int    iwm_load_cpu_sections_8000(struct iwm_softc *, struct iwm_fw_sects *,
                                      int , int *);
    int    iwm_load_firmware_8000(struct iwm_softc *, enum iwm_ucode_type);
    int    iwm_load_firmware(struct iwm_softc *, enum iwm_ucode_type);
    int    iwm_start_fw(struct iwm_softc *, enum iwm_ucode_type);
    int    iwm_send_tx_ant_cfg(struct iwm_softc *, uint8_t);
    int    iwm_send_phy_cfg_cmd(struct iwm_softc *);
    int    iwm_load_ucode_wait_alive(struct iwm_softc *, enum iwm_ucode_type);
    int    iwm_send_dqa_cmd(struct iwm_softc *);
    int    iwm_run_init_mvm_ucode(struct iwm_softc *, int);
    int    iwm_config_ltr(struct iwm_softc *);
    int    iwm_rx_addbuf(struct iwm_softc *, int, int);
    int    iwm_get_signal_strength(struct iwm_softc *, struct ieee80211_rx_status *, struct iwm_rx_phy_info *);
    int    iwm_rxmq_get_signal_strength(struct iwm_softc *, struct ieee80211_rx_status *, uint32_t, struct iwm_rx_mpdu_desc *);
    void    iwm_rx_rx_phy_cmd(struct iwm_softc *, struct iwm_rx_packet *,
                              struct iwm_rx_data *);
    int    iwm_get_noise(const struct iwm_statistics_rx_non_phy *);
    int    iwm_rx_hwdecrypt(struct iwm_softc *, mbuf_t, uint32_t,
               struct ieee80211_rxinfo *);
#if defined(ITL_AWDL_NATIVE) && defined(AIRPORT_VTD)
    bool   iwm_awdl_receive(struct iwm_softc *, mbuf_t, unsigned, int32_t, uint8_t,
                            const struct iwm_rx_mpdu_desc * = nullptr);
    void   iwm_awdl_rx_reorder_reset();
    void   iwm_awdl_rx_reorder_flush_and_reset();
    void   iwm_awdl_rx_reorder_flush_tid(uint8_t tid);
    void   iwm_awdl_rx_reorder_bar(uint8_t baid, uint16_t nssn);
    void   iwm_awdl_rx_reorder_expire(uint64_t nowUS);
    void   iwm_awdl_publish_rx(struct iwm_softc *);
#endif
    int    iwm_ccmp_decap(struct iwm_softc *, mbuf_t,
                          struct ieee80211_node *, struct ieee80211_rxinfo *);
    void    iwm_rx_frame(struct iwm_softc *, mbuf_t, int, uint32_t, int, int,
                         uint32_t, struct ieee80211_rxinfo *, struct mbuf_list *);
    void    iwm_rx_tx_cmd_single(struct iwm_softc *, struct iwm_tx_resp *,
                                 int, int);
    void    iwm_ampdu_tx_done(struct iwm_softc *, struct iwm_cmd_header *,
                              struct iwm_node *, struct iwm_tx_ring *, uint32_t, uint8_t,
                              uint8_t, uint16_t, int, struct iwm_agg_tx_status *);
    void    iwm_rx_tx_ba_notif(struct iwm_softc *, struct iwm_rx_packet *, struct iwm_rx_data *);
    void    iwm_rx_tx_cmd(struct iwm_softc *, struct iwm_rx_packet *,
                          struct iwm_rx_data *);
    void    iwm_ampdu_rate_control(struct iwm_softc *, struct ieee80211_node *, struct iwm_tx_ring *, uint16_t, uint16_t, struct ieee80211_tx_info *, int, uint32_t);
    void iwm_rx_mpdu_mq(struct iwm_softc *sc, mbuf_t m, void *pktdata,
                   size_t maxlen, struct mbuf_list *ml);
    void    iwm_rx_bmiss(struct iwm_softc *, struct iwm_rx_packet *,
                         struct iwm_rx_data *);
    int    iwm_binding_cmd(struct iwm_softc *, struct iwm_node *, uint32_t);
    int    iwm_send_binding(struct iwm_softc *, uint32_t phy, bool is2GHz, uint32_t action,
                            uint32_t mac, uint32_t second, uint32_t *status);
    int    iwm_phy_ctxt_cmd_uhb(struct iwm_softc *, struct iwm_phy_ctxt *, uint8_t,
                                uint8_t, uint32_t, uint32_t);
    void    iwm_phy_ctxt_cmd_hdr(struct iwm_softc *, struct iwm_phy_ctxt *,
                                 struct iwm_phy_context_cmd *, uint32_t, uint32_t);
    void    iwm_phy_ctxt_cmd_data(struct iwm_softc *, struct iwm_phy_context_cmd *,
                                  struct ieee80211_channel *, uint8_t, uint8_t);
    int    iwm_phy_ctxt_cmd(struct iwm_softc *, struct iwm_phy_ctxt *, uint8_t,
                            uint8_t, uint32_t, uint32_t);
    int    iwm_send_cmd(struct iwm_softc *, struct iwm_host_cmd *);
    int    iwm_send_cmd_pdu(struct iwm_softc *, uint32_t, uint32_t, uint16_t,
                            const void *);
    int    iwm_send_cmd_status(struct iwm_softc *, struct iwm_host_cmd *,
                               uint32_t *);
    int    iwm_send_cmd_pdu_status(struct iwm_softc *, uint32_t, uint16_t,
                                   const void *, uint32_t *);
    void    iwm_free_resp(struct iwm_softc *, struct iwm_host_cmd *);
    void    iwm_cmd_done(struct iwm_softc *, int, int, int);
    void    iwm_update_sched(struct iwm_softc *, int, int, uint8_t, uint16_t);
    void    iwm_reset_sched(struct iwm_softc *, int, int, uint8_t);
    const struct iwl_rs_rate_info *iwm_tx_fill_cmd(struct iwm_softc *, struct iwm_node *,
                                           struct ieee80211_frame *, struct iwm_tx_cmd *);
    void iwm_txd_done(struct iwm_softc *, struct iwm_tx_data *);
    void iwm_ampdu_txq_advance(struct iwm_softc *, struct iwm_tx_ring *, int);
    void iwm_clear_oactive(struct iwm_softc *, struct iwm_tx_ring *);
    int    iwm_tx(struct iwm_softc *, mbuf_t, struct ieee80211_node *, int,
                  int awdlRateIndex = -1, uint8_t awdlAntenna = 0, uint32_t rocLifetime = 0,
                  bool awdlAmpdu = false, bool awdlHt = false);
#if defined(ITL_AWDL_NATIVE) && defined(AIRPORT_VTD)
    int    iwm_awdl_tx_setup(struct iwm_softc *, uint32_t macIdAndColor);
    int    iwm_awdl_tx_teardown(struct iwm_softc *);
    void   iwm_awdl_tx_reset();
    int    iwm_awdl_tx_tick(struct iwm_softc *, uint8_t channel, const uint8_t *address);
    void   iwm_awdl_peer_tx_pause_step(struct iwm_softc *, bool wantPause);
    int    iwm_awdl_rxba_tick(struct iwm_softc *sc);
    void   iwm_awdl_tx_publish();
    void   iwm_awdl_tx_complete(struct iwm_softc *, struct iwm_tx_resp *, uint8_t index, int qid, uint8_t staId);
    void   iwm_awdl_ba_notif(struct iwm_softc *, struct iwm_ba_notif *);
    int    iwm_awdl_tx_submit(struct iwm_softc *, mbuf_t, const uint8_t *address);
    void   iwm_awdl_roc_tx_tick(uint64_t now);
    void   iwm_awdl_roc_tx_complete(struct iwm_tx_resp *, uint8_t index);
#endif
    int    iwm_flush_tx_path(struct iwm_softc *, int);
    void    iwm_led_enable(struct iwm_softc *);
    void    iwm_led_disable(struct iwm_softc *);
    int    iwm_led_is_enabled(struct iwm_softc *);
    static void    iwm_led_blink_timeout(void *);
    void    iwm_led_blink_start(struct iwm_softc *);
    void    iwm_led_blink_stop(struct iwm_softc *);
    int    iwm_beacon_filter_send_cmd(struct iwm_softc *,
                                      struct iwm_beacon_filter_cmd *);
    void    iwm_beacon_filter_set_cqm_params(struct iwm_softc *, struct iwm_node *,
                                             struct iwm_beacon_filter_cmd *);
    int    iwm_update_beacon_abort(struct iwm_softc *, struct iwm_node *, int);
    void    iwm_power_build_cmd(struct iwm_softc *, struct iwm_node *,
                                struct iwm_mac_power_cmd *);
    int    iwm_power_mac_update_mode(struct iwm_softc *, struct iwm_node *);
    int    iwm_power_update_device(struct iwm_softc *);
    int    iwm_enable_beacon_filter(struct iwm_softc *, struct iwm_node *);
    int    iwm_disable_beacon_filter(struct iwm_softc *);
    int    iwm_add_sta_cmd(struct iwm_softc *, struct iwm_node *, int, unsigned int);
    int    iwm_add_aux_sta(struct iwm_softc *);
    int    iwm_rm_sta_cmd(struct iwm_softc *, struct iwm_node *);
    int    iwm_drain_sta(struct iwm_softc *, struct iwm_node *, bool);
    uint16_t iwm_scan_rx_chain(struct iwm_softc *);
    uint32_t iwm_scan_rate_n_flags(struct iwm_softc *, int, int);
    uint8_t    iwm_lmac_scan_fill_channels(struct iwm_softc *,
                                           struct iwm_scan_channel_cfg_lmac *, int, int);
    int iwm_fill_probe_req_v1(struct iwm_softc *, struct iwm_scan_probe_req_v1 *);
    int    iwm_fill_probe_req(struct iwm_softc *, struct iwm_scan_probe_req *);
    int    iwm_lmac_scan(struct iwm_softc *, int);
    int    iwm_config_umac_scan(struct iwm_softc *);
    int    iwm_umac_scan_size(struct iwm_softc *sc);
    struct iwm_scan_umac_chan_param *iwm_get_scan_req_umac_chan_param(struct iwm_softc *sc, struct iwm_scan_req_umac *req);
    void *iwm_get_scan_req_umac_data(struct iwm_softc *sc, struct iwm_scan_req_umac *req);
    int    iwm_umac_scan(struct iwm_softc *, int);
    void    iwm_mcc_update(struct iwm_softc *, struct iwm_mcc_chub_notif *);
    uint8_t    iwm_ridx2rate(struct ieee80211_rateset *, int);
    void    iwm_ack_rates(struct iwm_softc *, struct iwm_node *, int *, int *);
    void    iwm_mac_ctxt_cmd_common(struct iwm_softc *, struct iwm_node *,
                                    struct iwm_mac_ctx_cmd *, uint32_t);
    void    iwm_mac_ctxt_cmd_fill_sta(struct iwm_softc *, struct iwm_node *,
                                      struct iwm_mac_data_sta *, int);
    int    iwm_mac_ctxt_cmd(struct iwm_softc *, struct iwm_node *, uint32_t, int);
    int    iwm_update_quotas(struct iwm_softc *, struct iwm_node *, int);
    void    iwm_add_task(struct iwm_softc *, struct taskq *, struct task *);
    void    iwm_del_task(struct iwm_softc *, struct taskq *, struct task *);
    int    iwm_scan(struct iwm_softc *);
    static int    iwm_bgscan(struct ieee80211com *);
    int    iwm_umac_scan_abort(struct iwm_softc *);
    int    iwm_lmac_scan_abort(struct iwm_softc *);
    int    iwm_scan_abort(struct iwm_softc *);
    int    iwm_phy_ctxt_update(struct iwm_softc *, struct iwm_phy_ctxt *,
                               struct ieee80211_channel *, uint8_t, uint8_t, uint32_t);
    int    iwm_auth(struct iwm_softc *);
    int    iwm_deauth(struct iwm_softc *);
    int    iwm_run(struct iwm_softc *);
    int    iwm_run_stop(struct iwm_softc *);
    static struct ieee80211_node *iwm_node_alloc(struct ieee80211com *);
    int    iwm_set_key_v1(struct ieee80211com *, struct ieee80211_node *,
                          struct ieee80211_key *);
    static int    iwm_set_key(struct ieee80211com *, struct ieee80211_node *,
                              struct ieee80211_key *);
    void    iwm_delete_key_v1(struct ieee80211com *,
                              struct ieee80211_node *, struct ieee80211_key *);
    static void    iwm_delete_key(struct ieee80211com *,
                                  struct ieee80211_node *, struct ieee80211_key *);
    static void    iwm_calib_timeout(void *);
    int    iwm_media_change(struct _ifnet *);
    static void    iwm_newstate_task(void *);
    static int    iwm_newstate(struct ieee80211com *, enum ieee80211_state, int);
    void    iwm_endscan(struct iwm_softc *);
    static void    iwm_scan_task(void *);
    void    iwm_scan_publish(struct iwm_softc *);
    void    iwm_fill_sf_command(struct iwm_softc *, struct iwm_sf_cfg_cmd *,
                                struct ieee80211_node *);
    int    iwm_sf_config(struct iwm_softc *, int);
    int    iwm_send_update_mcc_cmd(struct iwm_softc *, const char *, ItlIwmAWDL::RocMccProfile *profile = nullptr);
    int    iwm_send_soc_conf(struct iwm_softc *);
    int    iwm_send_temp_report_ths_cmd(struct iwm_softc *);
    void    iwm_tt_tx_backoff(struct iwm_softc *, uint32_t);
    int iwm_fill_paging_mem(struct iwm_softc *, const struct iwm_fw_sects *);
    int iwm_alloc_fw_paging_mem(struct iwm_softc *, const struct iwm_fw_sects *);
    void    iwm_free_fw_paging(struct iwm_softc *);
    int    iwm_save_fw_paging(struct iwm_softc *, const struct iwm_fw_sects *);
    int    iwm_send_paging_cmd(struct iwm_softc *, const struct iwm_fw_sects *);
    int    iwm_init_hw(struct iwm_softc *);
    int    iwm_init(struct _ifnet *);
    static void    iwm_start(struct _ifnet *);
    void    iwm_stop(struct _ifnet *);
    static void    iwm_watchdog(struct _ifnet *);
    static int    iwm_ioctl(struct _ifnet *, u_long, caddr_t);
#ifdef IWM_DEBUG
    const char *iwm_desc_lookup(uint32_t);
    void    iwm_nic_error(struct iwm_softc *);
    void    iwm_nic_umac_error(struct iwm_softc *);
#endif
    void    iwm_rx_mpdu(struct iwm_softc *, mbuf_t, void *, size_t,
                        struct mbuf_list *);
    void   iwm_flip_address(uint8_t *);
    int    iwm_detect_duplicate(struct iwm_softc *, mbuf_t,
               struct iwm_rx_mpdu_desc *, struct ieee80211_rxinfo *);
    int    iwm_is_sn_less(uint16_t, uint16_t, uint16_t);
    void   iwm_release_frames(struct iwm_softc *, struct ieee80211_node *,
               struct iwm_rxba_data *, struct iwm_reorder_buffer *, uint16_t,
               struct mbuf_list *);
    int    iwm_oldsn_workaround(struct iwm_softc *, struct ieee80211_node *,
               int, struct iwm_reorder_buffer *, uint32_t, uint32_t);
    int    iwm_rx_reorder(struct iwm_softc *, mbuf_t, int,
               struct iwm_rx_mpdu_desc *, int, int, uint32_t,
               struct ieee80211_rxinfo *, struct mbuf_list *);
    int    iwm_rx_pkt_valid(struct iwm_rx_packet *);
    void    iwm_rx_pkt(struct iwm_softc *, struct iwm_rx_data *,
                       struct mbuf_list *);
    void    iwm_notif_intr(struct iwm_softc *);
    static int    iwm_intr(OSObject *object, IOInterruptEventSource* sender, int count);
    static int    iwm_intr_msix(OSObject *object, IOInterruptEventSource* sender, int count);
    static int    iwm_match(IOPCIDevice *);
    int    iwm_preinit(struct iwm_softc *);
    void    iwm_attach_hook(struct device *);
    bool    iwm_attach(struct iwm_softc *, struct pci_attach_args *);
    static void    iwm_init_task(void *);
    int    iwm_activate(struct iwm_softc *, int);
    int    iwm_resume(struct iwm_softc *);

#if defined(ITL_AWDL_NATIVE) && defined(AIRPORT_VTD)
private:
    struct {
        bool ready = false;
        bool halted = false;
        int generation = -1;
        uint64_t lastProgress = 0;
        uint64_t lastSync = 0;
        uint64_t lastData = 0;
        uint32_t queueResult = 0;
        uint32_t staResult = 0;
        uint32_t built = 0;
        uint32_t buildResult = 0;
        uint32_t submitted = 0;
        uint32_t submitErrors = 0;
        uint32_t ok = 0;
        uint32_t failed = 0;
        uint32_t noStatus = 0;
        uint32_t lastStatus = 0;
        uint32_t stuck = 0;
        uint32_t refusedChannel = 0;
        uint32_t data = 0;
        uint32_t bigData = 0;
        uint32_t dataOK = 0;
        uint32_t dataFailed = 0;
        uint32_t rate = 0;
        uint32_t antenna = 0;
        uint32_t rateFlags = 0; // last AWDL TX rate_n_flags handed to firmware
        uint32_t aggRuns = 0;   // D10: tx completions that covered more than one frame
        uint32_t aggFrames = 0; // total frames those completions covered
        uint32_t aggMax = 0;    // largest single completion run
        uint32_t aggBaRuns = 0; // D11: BA notifications that reclaimed an aggregate queue
        uint32_t aggBaTxed = 0; // frames the firmware reported as sent in those BA notifications
        uint32_t aggBaAcked = 0;// of those, acknowledged
        uint32_t aggBaMax = 0;  // largest txed in one BA notification
        uint32_t aggLastRate = 0;    // tx_resp->initial_rate on last A-MPDU TX response
        uint32_t aggLastFail = 0;    // tx_resp->failure_frame on last A-MPDU TX response
        uint32_t singleLastRate = 0; // tx_resp->initial_rate on last agg-queue single-frame response
        uint32_t singleLastFail = 0; // tx_resp->failure_frame on last agg-queue single-frame response
        uint32_t queueConflict = 0; // setup refused because the AP link owns the queue
        uint32_t txGapCount = 0;    // bulk UnicastData submit-to-submit intervals (<200ms)
        uint32_t txGapOver1ms = 0;
        uint32_t txGapOver3ms = 0;
        uint32_t txGapOver5ms = 0;
        uint32_t txGapMaxUS = 0;
        uint64_t txGapSumUS = 0;
        uint64_t txLastSubmitUS = 0;
    } awdlTx;
#endif

public:
    IOInterruptEventSource* fInterrupt;
    IOPCIDevice *pciNub;
    struct pci_attach_args pci;
    struct iwm_softc com;

#if defined(ITL_AWDL_NATIVE) && defined(AIRPORT_VTD)
    // AW start/end event builders (free functions in ItlIwm.cpp) run on the watchdog
    // work loop and need the peer schedule and the synced peer's address.
    ItlAWDL::PeerSchedule &iwmAwSyncSched() { return awdlAwSyncSched; }
    const uint8_t *iwmAwSyncAddr() const { return awdlAwSyncAddr; }
    bool iwmAwdlDataCounts(uint32_t *rxPkts, uint32_t *txPkts) const;
    unsigned iwmAwdlDataPeers(ItlAWDL::DataPeer *out, unsigned max, uint64_t withinUS, uint64_t *nowUS) const;
    struct IwmElectionSnapshot {
        bool active;
        bool following;
        bool clockValid;
        uint64_t runUS;
        ItlAWDL::ElectionAdvert advert;
        ItlAWDL::Clock clock;
    };
    bool iwmAwdlElectionSnapshot(IwmElectionSnapshot *out) const;
    bool iwmAwdlClockState(ItlAWDL::ElectionAdvert *advert, ItlAWDL::Clock *clock) const;
    bool iwmAwdlUmiActive() const { return !dmaDetaching && awdlUmiEnabled && awdlTxEnabled && !awdlBlocked; }
    // -itlawdlunassoc: WCL.cpp asks whether the standalone listener may run unassociated.
    bool iwmAwdlStandaloneActive() const { return awdlStandaloneEnabled; }
    // AirportItlwmV2.cpp: only advertise 80 MHz operating class (128) when the active
    // AWDL TX/PHY path is actually configured for VHT80.
    bool iwmAwdlVht80Active() const { return !awdlTx.ready || awdlVht80Active; }
    // AirportItlwmV2.cpp: wake the AWDL task immediately when macOS turns AWDL
    // back on while dual-PHY is parked in awdl-off.
    void iwmAwdlWakeFromSync();
#endif

#if defined(ITL_AWDL_NATIVE) && defined(AIRPORT_VTD)
private:
    static void iwm_awdl_timeout(void *);
    static void iwm_awdl_task(void *);
    void iwm_awdl_arm(unsigned milliseconds);
    void iwm_awdl_tick();
    bool iwm_awdl_active(struct iwm_softc *);
    unsigned iwm_awdl_associated_channel();
    unsigned iwm_awdl_standalone_channel();
    unsigned iwm_awdl_multi_channel(unsigned associated, uint8_t *wantWidth);
    bool iwm_awdl_multi_phy_setup(unsigned channel, uint8_t wantWidth);
    unsigned iwm_awdl_station_channel();
    bool iwm_awdl_channel_permitted(unsigned);
    bool iwm_awdl_channel_listen_permitted(unsigned);
    void iwm_awdl_roc_tick(unsigned home, const uint8_t *address, uint64_t now);
    void iwm_awdl_roc_notify(const struct iwm_time_event_notif &);
    bool iwm_awdl_roc_gp2(uint32_t &gp2);
    bool iwm_awdl_roc_may_tx(uint32_t lifetime);
    int iwm_awdl_roc_scan_barrier();
    int iwm_awdl_roc_drain();
    void iwm_awdl_roc_tx_stop();
    unsigned iwm_awdl_rx_channel();
    int iwm_awdl_leave();
    int iwm_awdl_remove();
    int iwm_awdl_mac(uint32_t action);
    int iwm_awdl_go_beacon(uint32_t macCtx);
    int iwm_awdl_binding(bool add);
    void iwm_awdl_reset();
    void iwm_awdl_fault(int error, bool firmwareInterrupt = false, const char *reason = nullptr);
    void iwm_awdl_publish();
    void iwm_aw_sync_note(const uint8_t *frame, size_t length, unsigned channel, uint64_t nowUS);
    void iwm_aw_sync_pin_peer(const uint8_t *peer, uint64_t nowUS, bool force = false, bool bigData = false);
    bool iwm_aw_sync_wait(uint64_t nowUS, uint64_t *waitUS, bool dozing = true,
                          bool allowAwayPause = false,
                          uint64_t maxAwayWaitUS = ItlAWDL::IwmAwSyncGate::kAwayMaxWaitUS);
    int  iwm_awdl_ensure_peer_sta(struct iwm_softc *sc, const uint8_t *peerAddr);
    int  iwm_awdl_peer_sta_switch(struct iwm_softc *sc);
    int  iwm_awdl_ba_request(struct iwm_softc *sc);
    int  iwm_awdl_ba_apply(struct iwm_softc *sc);
    int  iwm_awdl_ba_tx_delba_recover(struct iwm_softc *sc);
    unsigned iwm_awdl_tx_pump(struct iwm_softc *sc, const uint8_t *address,
                              unsigned budget, bool allowLqInit);
    int  iwm_awdl_lq_apply(struct iwm_softc *sc, bool forceUpdate = false);
    void iwm_awdl_rate_reset();
    void iwm_awdl_election_run(struct iwm_softc *, uint64_t nowUS);
    void iwm_awdl_election_reset();
    void iwm_awdl_umi_done(bool acked);
    void iwm_aw_sync_publish();
    CTimeout *awdlTimer;
    struct task awdlTask;
    bool awdlEnabled, awdlTxEnabled, awdlDataRxPromiscEnabled, awdlBlocked, awdlBusy, awdlMacAdded, awdlBound;
    // -itlawdlunassoc: with Wi-Fi on but no network joined, keep the AWDL listener
    // bound to the idle station PHY on an allowed AWDL channel (standalone, no
    // station MAC in the binding) so AirDrop does not need an association.
    bool awdlStandaloneEnabled = false;
    bool awdlStandaloneBound = false;
    bool awdlStandalonePhyDirty = false;
    unsigned awdlStandaloneChannel = 0;
    int awdlStandalonePhyResult = 0;
    // -itlawdliwmmulti: give the AWDL listener its own PHY context (sc_phyctxt[1])
    // and binding on an AWDL social channel (149 / 44 / 6) while the station stays
    // associated on another AP channel (e.g. ch 48), using firmware DYNAMIC_QUOTA
    // (aligned with hal_iwx -itlawdlcoexmulti).
    static constexpr int kIwmAwdlMultiPhyId = 1;
    bool awdlMultiEnabled = false;
    bool awdlMultiForce20 = false;
    bool awdlMultiActive = false;
    uint8_t awdlMultiWidth = 0;
    int awdlMultiPhyWidth = -1;
    int awdlPhyBuildingId = -1;
    int awdlMultiPhyResult = 0;
    int awdlMultiPhyUncertainGen = -1;
    int awdlMultiWide80FailedGen = -1;
    int awdlMultiBindFailedGen = -1;
    const char *awdlMultiState = "off";
    uint32_t awdlMultiAdds = 0;
    uint32_t awdlMultiFallbacks = 0;
    // Honor macOS setAWDL_SYNC_ENABLED(0): suppress unsolicited sync TX while
    // associated and park the dual-PHY secondary binding after multiOffGraceUS
    // so firmware DYNAMIC_QUOTA stops MCC channel switching at idle.
    bool awdlHonorOff = false;
    bool awdlMultiOffParked = false;
    bool awdlMultiLinkSettled = false;
    unsigned awdlMultiLinkChan = 0;
    int awdlMultiLinkGen = -1;
    uint64_t awdlMultiLinkSeenUS = 0;
    uint64_t awdlMultiOffSinceUS = 0;
    uint32_t awdlMultiOffRemoves = 0;
    uint32_t awdlMultiOffWakes = 0;
    uint32_t awdlOffSyncSkips = 0;
    bool awdlForceMode, awdlDeviceMatch, awdlFirmwareMatch;
    bool awdlRxSampleEnabled;
    bool awdlRocEnabled, awdlRocBlocked, awdlRocPlanEnabled, awdlRocPlanReady;
    bool awdlRocTxEnabled, awdlRocRate24, awdlRocMapKnown;
    int apMacType = 0;   // AP 模式可行性探针：0=关，3=PIBSS，4=IBSS，8=GO
    ItlIwmAWDL::RocWindow awdlRoc;
    ItlIwmAWDL::RocMccProfile awdlRocMcc;
    ItlAWDL::IwmRxPeers awdlRocRxPeers;
    ItlAWDL::IwmDataActivity awdlDataActivity = {};
    bool awdlFullPreset = false;
    // Same-channel peer availability-window alignment (-itlawdliwmawsync). The
    // listener transmits blind today; this follows the peer's own sync so frames
    // land inside its availability window instead of whenever the radio is idle.
    bool awdlAwSyncEnabled = false;
    // -itlawdlresync: on every AWDL context teardown/rebind (AP <-> standalone
    // switch) forget a refuted peer schedule, let the first ADDBA request bypass
    // the sync gate, resist foreign sync hijackers, and pin active data peers.
    bool awdlResyncOnSwitch = false;
    // -itlawdltx64: 64 frames per 2 ms TX tick instead of 32.
    bool awdlTxBurst64 = false;
    // -itlawdlnopaus: skip the sync-gate pause during bulk TX.
    bool awdlTxNoPause = false;
    // M2 trial: send AWDL unicast data at 54 Mbps legacy instead of 24 (the
    // highest legacy rate; no firmware station change involved).
    bool awdlRate54 = false;
    bool awdlHtEnabled = false;
    // S2 (-itlawdliwm2x2): 2x2 MIMO HT (MCS15, antennas A+B) for AWDL unicast
    // data. Needs the station MIMO_EN_MIMO2 flag; falls back to SISO MCS7 when
    // the firmware/NVM does not expose both TX chains.
    bool awdlMimo2x2 = false;
    // VHT 80 MHz 2x2 + SGI (-itlvht80): requires an 80 MHz association and
    // MIMO2; falls back to HT 20 MHz if the firmware rejects the station flags.
    bool awdlVht80 = false, awdlVht80Active = false;
    uint32_t awdlVht80Fallbacks = 0;
    // M2c probe (-itlawdliwmba): ask the peer for a Block Ack session on TID 0
    // before any data path change, so we learn whether it accepts at all.
    bool awdlBaEnabled = false, awdlBaTried = false, awdlBaAccepted = false;
    uint8_t awdlBaToken = 0;
    uint32_t awdlBaAnswers = 0, awdlBaStatus = 0xffff, awdlBaErrors = 0, awdlBaBlock = 0;
    uint32_t awdlBaCalls = 0, awdlBaAttempts = 0, awdlBaSeen = 0;
    uint8_t awdlBaSample[40] = {};
    uint8_t awdlBaSampleLen = 0;
    // -itlawdlrxba: accept the peer's inbound ADDBA requests (peer -> Mac data)
    // and add a receive BA session on the AWDL peer station so the peer can
    // aggregate its transmissions instead of sending one MPDU at a time.
    static constexpr unsigned kIwmAwdlRxBaMaxSlots = 4;
    struct AwdlRxBaSlot {
        bool applied = false;
        uint8_t tid = 0;
        uint8_t baid = 0xff;
        uint16_t ssn = 0;
        uint64_t lastUsedUS = 0;
        ItlAWDL::RxReorderBuffer<mbuf_t> reorder = {};
    };
    bool awdlRxBaEnabled = false, awdlRxBaPending = false, awdlRxBaApplied = false;
    bool awdlRxReorderEnabled = true;
    ItlAWDL::AddbaRequest awdlRxBaReq = {};
    AwdlRxBaSlot awdlRxBaSlots[kIwmAwdlRxBaMaxSlots] = {};
    uint8_t awdlRxBaTid = 0, awdlRxBaBaid = 0xff;
    uint16_t awdlRxBaSeq = 0, awdlRxBaSsn = 0;
    uint32_t awdlRxBaSeen = 0, awdlRxBaAnswers = 0, awdlRxBaErrors = 0, awdlRxBaResult = 0, awdlRxBaIgnored = 0;
    uint32_t awdlBaDelbaSeen = 0, awdlBaTxDelbaSeen = 0, awdlBaRxDelbaSeen = 0;
    bool awdlBaTxDelbaPending = false;
    uint32_t awdlBaTxDelbaRecoveries = 0;
    // -itlawdlrxdiag: read-only RX burst diagnostics for peer -> Mac.
    bool awdlRxDiag = false;
    uint32_t awdlRxDiagData = 0;
    uint32_t awdlRxGapLt20 = 0, awdlRxGap20to100 = 0, awdlRxGap100to500 = 0,
             awdlRxGap500to2k = 0, awdlRxGapGt2k = 0, awdlRxBursts = 0;
    uint32_t awdlRxSnContig = 0, awdlRxSnGaps = 0, awdlRxNoBa = 0;
    uint64_t awdlRxPrevTsf = 0;
    uint16_t awdlRxPrevSn = 0;
    uint8_t awdlRxPrevBaid = 0xff;
    bool awdlRxPrevSnValid = false;
    uint32_t awdlRxRateFlags = 0, awdlRxRateVht = 0, awdlRxRateVht2ss = 0, awdlRxRateHt = 0, awdlRxRateLegacy = 0;
    uint32_t awdlRxMcsLast = 0, awdlRxNssLast = 0, awdlRxNssMax = 0, awdlRxBwLast = 0, awdlRxSgiLast = 0;
    uint64_t awdlBaNextTryUS = 0;
    uint32_t awdlMacIdColor = 0, awdlBaStaResult = 0;
    bool awdlBaStaApplied = false;
    bool awdlPeerStaCreated = false, awdlAggQueueEnabled = false;
    uint8_t awdlPeerStaAddr[6] = {};
    uint64_t awdlPeerStaLastDataUS = 0;
    uint64_t awdlPeerStaLastBigUS = 0;
    bool awdlPeerStaSwitchPending = false, awdlPeerStaSwitching = false;
    uint8_t awdlPeerStaSwitchAddr[6] = {};
    uint8_t awdlPinCandAddr[6] = {};
    uint32_t awdlPinCandCount = 0;
    uint32_t awdlPeerStaSwitches = 0;
    bool awdlPeerHwPauseEnabled = false;
    bool awdlPeerTxPaused = false;
    uint32_t awdlPeerTxHwPauses = 0, awdlPeerTxHwResumes = 0, awdlPeerTxHwPauseErrors = 0;
    bool awdlBaRefillEnabled = false;
    uint32_t awdlBaRefillKicks = 0, awdlBaRefillFrames = 0, awdlBaEmptyWithReady = 0;
    uint8_t awdlIntCoalescing = IWM_HOST_INT_TIMEOUT_DEF;
    uint16_t awdlBaPeerWindow = 0;
    bool awdlBaTidChosen = false;
    uint8_t awdlBaTidActive = 7;
    int awdlAggQueue = IWM_FIRST_AGG_TX_QUEUE + 7;
    uint32_t awdlAggQueueResult = 0;
    int awdlBaLastErr = 0;
    // LLuptak PR #729 port: link-quality table + A-MPDU limit for the AWDL
    // peer station (VHT80 2SS MCS9 SGI+LDPC first, with BA-driven rate stepping).
    bool awdlLqEnabled = false, awdlLqArmed = false, awdlLqApplied = false;
    bool awdlVht80Bcc = false, awdlLqStepEnabled = true, awdlLqUpdatePending = false;
    bool awdlLqStbcEnabled = true, awdlLqStart1ss = false, awdlLqRtsEnabled = false;
    int awdlLqStartStep = -1;
    uint8_t awdlLqColor = 0;
    uint8_t awdlAggFrameLimit = ItlAWDL::kIwmDefaultAggFrameLimit;
    unsigned awdlBaMpduDensUS = 4;
    ItlAWDL::TxBaRateStepper awdlRateStepper = {};
    char awdlLqLastStepStats[128] = "none";
    uint32_t awdlLqResult = 0, awdlLqSends = 0, awdlLqTopRate = 0;
    uint32_t awdlLqBaSkippedAway = 0;
    uint32_t awdlBaNotifTid = 0, awdlBaNotifSeqCtl = 0, awdlBaNotifScdSsn = 0;
    uint32_t awdlBaNotifFlow = 0, awdlBaNotifTxed = 0, awdlBaNotifAcked = 0;
    uint32_t awdlBaNotifBmLo = 0, awdlBaNotifBmHi = 0;
    ItlAWDL::PeerSchedule awdlAwSyncSched = {};
    ItlAWDL::IwmAwSyncGate awdlAwSyncGate = {};
    uint8_t awdlAwSyncAddr[6] = {};
    uint8_t awdlAwSyncPendingAddr[6] = {};
    bool awdlAwSyncLastDataValid = false;
    uint8_t awdlAwSyncLastDataAddr[6] = {};
    uint8_t awdlAwSyncLastDataSeq[16] = {};
    uint8_t awdlAwSyncLastDataPresent = 0;
    uint32_t awdlAwSyncPendingCount = 0, awdlAwSyncIgnored = 0;
    uint64_t awdlAwSyncHeardUS = 0;
    uint64_t awdlDataPeerPinnedUS = 0;
    uint64_t awdlBigTxUS = 0;
    uint64_t awdlBigRxUS = 0;
    uint32_t awdlAwSyncSent = 0, awdlAwSyncDefer = 0, awdlAwSyncUnknown = 0;
    uint32_t awdlAwSyncLate = 0, awdlAwSyncReset = 0;
    bool awdlElectionEnabled = false;
    bool awdlUmiEnabled = false;
    ItlAWDL::Election awdlElection = {};
    ItlAWDL::ElectionResult awdlElectionNow = {};
    uint64_t awdlElectionRunUS = 0;
    uint32_t awdlElectionLastMacChoiceVer = 0;
    uint32_t awdlElectionChanges = 0;
    uint32_t awdlElectionMacOSUsed = 0;
    uint32_t awdlElectionMacOSFallback = 0;
    uint32_t awdlElectionClocked = 0;
    uint32_t awdlElectionPinned = 0;
    volatile uint32_t awdlElectSnapVer = 0;
    IwmElectionSnapshot awdlElectSnap = {};
    ItlAWDL::IwmSyncScheduler awdlSyncSched = {};
    uint32_t awdlSyncAwAligned = 0;
    uint32_t awdlSyncFallback = 0;
    bool awdlUmiInFlight = false;
    int awdlUmiInFlightSlot = -1;
    uint8_t awdlUmiInFlightPeer[6] = {};
    uint32_t awdlUmiSubmitted = 0, awdlUmiAcked = 0, awdlUmiFailed = 0, awdlUmiSubmitFailed = 0;
    uint8_t awdlRocTxChannel;
    uint8_t awdlRocChannel, awdlRocMask, awdlRocHostMask, awdlRocHostListenMask;
    uint8_t awdlRocListenMask, awdlRocPlanRequestedMask;
    uint8_t awdlRocPlanFirst, awdlRocPlanSecond, awdlRocTxFirst, awdlRocTxSecond;
    uint8_t awdlRocTxPlan[16];
    uint16_t awdlRocTxPlanSlots;
    uint32_t awdlRocPlanVersion;
    unsigned awdlRocHome, awdlRocVisits, awdlRocStarts, awdlRocEnds, awdlRocRevision;
    unsigned awdlRocObserved, awdlRocForwarded, awdlRocMpdu, awdlRocMpduBad;
    unsigned awdlRocWindowMpdu, awdlRocWindowOtherChannelMpdu, awdlRocWindowBadStatus;
    uint32_t awdlRocWindowLastChannel, awdlRocWindowLastStatus;
    unsigned awdlRocBeacons, awdlRocActionCandidates, awdlRocUnconfirmedMpdu;
    uint64_t awdlRocBeaconFingerprint;
    uint32_t awdlRocTargetBeacons, awdlRocTargetOutsideWindow, awdlRocTargetScanBeacons;
    uint32_t awdlRocDwellMin, awdlRocDwellMax;
    uint64_t awdlRocNext, awdlRocDeadline, awdlRocReadyAt;
    int awdlRocResult;
    const char *awdlRocStage;
    struct {
        uint64_t epoch = 0, slot = 0, sampleUS = 0, scanGuard = 0, stopAt = 0;
        uint32_t requestGp2 = 0;
        unsigned scans = 0, slotIndex = 0, planSlot = 15, inWindow = 0, rateMbps = 0;
        int generation = -1;
        bool owned = false, syncSubmitted = false, data = false, expectsAck = false, draining = false;
        bool planSlotTxAllowed = false, planInitialized = false;
        uint32_t submitted = 0, dataSubmitted = 0, failed = 0, acked = 0, dataAcked = 0;
        uint32_t done = 0, flushes = 0, lost = 0, missed = 0, missedLate = 0;
        uint32_t missedNoSync = 0, missedNoStart = 0, missedNoSyncGateMask = 0, lastStatus = 0;
        uint32_t missedLastEarlyUS = 0, missedLastLateUS = 0, missedMaxLateUS = 0;
        uint32_t gateMask = 0, lastGateMask = 0;
        uint32_t lastWindowStarts = 0, lastWindowEnds = 0, lastWindowDwellUS = 0;
        unsigned lastPlanSlot = 15;
        unsigned ownedPlanSlot = 15, lastSubmittedPlanSlot = 15;
        bool lastPlanSlotTxAllowed = false;
        bool lastSubmittedExpectsAck = false;
        uint8_t ownedChannel = 0, ownedKind = 0;
        uint8_t lastSubmittedChannel = 0, lastSubmittedKind = 0;
        uint16_t submittedPlanSlots = 0, dataSubmittedPlanSlots = 0;
        uint16_t ackedPlanSlots = 0, failedPlanSlots = 0;
        uint16_t missedLatePlanSlots = 0, missedNoSyncPlanSlots = 0;
        uint16_t lastRawStatus = 0;
        uint8_t lastTryCount = 0;
    } awdlRocTx;
    unsigned awdlEpoch, awdlAdds, awdlRemoves, awdlFaults, awdlRecovers = 0;
    unsigned awdlStaleScanClears = 0;
    uint64_t awdlScanBlockedSince = 0;
    // -itlawdlunassoc: start of the real firmware scan currently running while
    // standing alone; 0 when none is. A scan whose completion never arrives
    // (leaving IWM_FLAG_SCANNING set) is cleared 8 s later by
    // iwm_newstate_task() or the AWDL tick.
    uint64_t awdlScanHeldUS = 0;
    // Stall recovery rebuilds the context when completions go quiet. l3qua reports
    // that it breaks AirDrop on the AC 9461 and that disabling it restores transfers,
    // so it is off by default and enabled only by -itlawdliwmstallrec.
    bool awdlStallRecoverEnabled = false;
    // TXOP bursting: with edca_txop = 0 every MPDU pays a fresh backoff/SIFS
    // round, which is why one 1500 B frame costs ~813 us at 54 Mbps. A non-zero
    // TXOP lets the firmware keep the medium across several frames.
    unsigned awdlDataSeq = 0, awdlBaSeq = 0, awdlBaStartSeq = 0;
    bool awdlTxVo = false;
    unsigned awdlTxopUS = 0;
    // -itlwaggvo: put the AWDL aggregate queue (TID0/7 on the peer station) in
    // the VO FIFO instead of BE, so the aggregated stream sits on the high
    // priority AC rather than behind best-effort traffic.
    bool awdlAggVo = false;
    // 隔离实验：在已验证成功的 AWDL LISTENER 上下文上，仅把 mac_type 换成 GO。
    bool apGoProbe2 = false, apGo2Done = false;
    int apGo2Err = 0, apGo2Reset = 0;
    // 决定实验 v9：GO 保持不撤 + 下发 beacon 模板，看 iPad 能否搜到 SSID。
    bool apGoProbe3 = false, apGo3Done = false;
    int apGo3Err = 0, apGo3Reset = 0, apGo3BeaconErr = 0;
    int apGo3BcnVer = -1, apGo3TxVer = -1;
    uint64_t awdlLastCompleteUS = 0;
    unsigned awdlCandidateChannel = 0;
    uint8_t awdlCandidateAddr[IEEE80211_ADDR_LEN];
    uint32_t awdlPhy, awdlStationMac, awdlBindingStatus;
    uint64_t awdlReadyAt, awdlPublishAt;
    int awdlMacResult, awdlBindResult, awdlTxResult, awdlLastError;
    const char *awdlStage, *awdlFaultReason;
#endif
};

#endif /* ItlIwm_hpp */
