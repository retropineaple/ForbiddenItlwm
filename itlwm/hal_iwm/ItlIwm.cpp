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

#include "ItlIwm.hpp"
#include <AWDLIwmTx.hpp>
#include <AWDLPeerCache.hpp>
#if defined(ITL_AWDL_NATIVE) && defined(AIRPORT_VTD)
#include "IwmAWDLBeacon.hpp"
extern bool itlAWDLFlag(const char *);
#endif
#include "IwmAWDLPolicy.hpp"

// The AW start/end event builders defined below run from AirportItlwmV2's -itlawstart
// timer and need this device's peer schedule; there is one AWDL radio, so one pointer.
static ItlIwm *g_iwmAwdl;
namespace ItlAWDL { struct ElectionAdvert; struct Clock; }
#if defined(ITL_AWDL_NATIVE) && defined(AIRPORT_VTD)
void itlAWDLBuildersUseIwm(bool);
#endif

// WCL.cpp: true only on an iwm-attached card started with -itlawdlunassoc (standalone listener
// with no network joined). iwx cards and default iwm builds return false.
#if defined(ITL_AWDL_NATIVE) && defined(AIRPORT_VTD)
bool itlAWDLIwmUnassocEnabled(void)
{
    return g_iwmAwdl && g_iwmAwdl->iwmAwdlStandaloneActive();
}
#else
bool itlAWDLIwmUnassocEnabled(void)
{
    return false;
}

bool itlAWDLDataCountsIwm(uint32_t *, uint32_t *)
{
    return false;
}

unsigned itlAWDLDataPeersIwm(ItlAWDL::DataPeer *, unsigned, uint64_t, uint64_t *)
{
    return 0;
}

bool itlAWDLClockStateIwm(ItlAWDL::ElectionAdvert *, ItlAWDL::Clock *)
{
    return false;
}

bool itlAWDLIwmUmiEnabled()
{
    return false;
}

bool itlAWDLIwmVht80Active()
{
    return false;
}

void itlAWDLIwmSyncNotify(bool)
{
}
#endif

#define super ItlHalService
OSDefineMetaClassAndStructors(ItlIwm, ItlHalService)

void ItlIwm::
detach(IOPCIDevice *device)
{
    if (__atomic_load_n(&g_iwmAwdl, __ATOMIC_ACQUIRE) == this)
        __atomic_store_n(&g_iwmAwdl, static_cast<ItlIwm *>(nullptr), __ATOMIC_RELEASE);
#ifdef AIRPORT_VTD
    getMainCommandGate()->runAction(
        [](OSObject *, void *arg0, void *arg1, void *, void *) -> IOReturn {
            auto that = static_cast<ItlIwm *>(arg0);
            auto pci = static_cast<IOPCIDevice *>(arg1);
            that->dmaDetaching = true;
            that->dmaEpoch++;
            that->com.sc_ic.ic_ac.ac_if.if_flags &= ~(IFF_UP | IFF_RUNNING);
            that->com.sc_ic.ic_state = IEEE80211_S_INIT;
            timeout_del(&that->com.sc_ic.ic_bgscan_timeout);
            that->com.sc_flags |= IWM_FLAG_SHUTDOWN;
            that->com.sc_generation++;
#if defined(ITL_AWDL_NATIVE)
            that->iwm_awdl_reset();
#endif
            pci->setBusMasterEnable(false);
            auto intr = that->com.ih;
            if (intr && intr->intr)
                intr->intr->disable();
            for (unsigned int i = 0; i < nitems(that->com.txq); i++)
                that->iwm_reset_tx_ring(&that->com, &that->com.txq[i]);
            return kIOReturnSuccess;
        }, this, device);
#endif
    struct _ifnet *ifp = &com.sc_ic.ic_ac.ac_if;
    struct iwm_softc *sc = &com;
#ifdef AIRPORT_VTD
    releaseAll();
    taskq_destroy(systq);
    taskq_destroy(com.sc_nswq);
#endif
    
    for (int txq_i = 0; txq_i < nitems(sc->txq); txq_i++)
        iwm_free_tx_ring(sc, &sc->txq[txq_i]);
    iwm_rs_free(sc);
    iwm_free_rx_ring(sc, &sc->rxq);
    iwm_dma_contig_free(&sc->ict_dma);
    iwm_dma_contig_free(&sc->kw_dma);
    iwm_dma_contig_free(&sc->sched_dma);
    iwm_dma_contig_free(&sc->fw_dma);
#ifdef AIRPORT_VTD
    iwm_free_fw_paging(sc);
#endif
    ieee80211_ifdetach(ifp);
#ifndef AIRPORT_VTD
    taskq_destroy(systq);
    taskq_destroy(com.sc_nswq);
#endif
    releaseAll();
}

bool ItlIwm::
attach(IOPCIDevice *device)
{
    __atomic_store_n(&g_iwmAwdl, this, __ATOMIC_RELEASE);
#if defined(ITL_AWDL_NATIVE) && defined(AIRPORT_VTD)
    // The -itlawstart timer in AirportItlwmV2.cpp builds AW start/end payloads here.
    itlAWDLBuildersUseIwm(true);
    // D7: the iPad's sync cadence is several seconds; 8 s keeps fresh() true at arrival so the
    // phase follows smoothly instead of re-anchoring on every frame (iwx keeps 2 s).
    ItlAWDL::peerScheduleStaleUS() = 8000000;
#endif
#if defined(ITL_AWDL_NATIVE) && defined(AIRPORT_VTD)
    awdlRxSampleEnabled = false;
    awdlFaultReason = "none";
    awdlDataRxPromiscEnabled = false;
    awdlRocPlanEnabled = awdlRocPlanReady = false;
    awdlRocHostListenMask = 0;
    awdlRocListenMask = awdlRocPlanRequestedMask = 0;
    awdlRocPlanFirst = awdlRocPlanSecond = awdlRocTxFirst = awdlRocTxSecond = 0;
    memset(awdlRocTxPlan, 0, sizeof(awdlRocTxPlan));
    awdlRocTxPlanSlots = 0;
    awdlRocPlanVersion = 0;
    awdlRocWindowMpdu = awdlRocWindowOtherChannelMpdu = awdlRocWindowBadStatus = 0;
    awdlRocWindowLastChannel = awdlRocWindowLastStatus = 0;
#endif
    pci.pa_tag = device;
    pci.workloop = getMainWorkLoop();
#ifdef AIRPORT_VTD
    if (!prepareDma(device, 36))
        return false;
    pci.pa_dmat = dmaArena;
#endif
    if (!iwm_attach(&com, &pci)) {
        detach(device);
        releaseAll();
        return false;
    }
#if defined(ITL_AWDL_NATIVE) && defined(AIRPORT_VTD)
    int argument = 0;
    {
        if (PE_parse_boot_argn("-itlawdlapgo", &argument, sizeof(argument)))
            apMacType = IWM_FW_MAC_TYPE_GO;
        else if (PE_parse_boot_argn("-itlawdlappibss", &argument, sizeof(argument)))
            apMacType = IWM_FW_MAC_TYPE_PIBSS;
        else if (PE_parse_boot_argn("-itlawdlapibss", &argument, sizeof(argument)))
            apMacType = IWM_FW_MAC_TYPE_IBSS;
        if (apMacType)
            XYLog("AP mac_type probe armed: type=%d\n", apMacType);
    }
    const bool awdlForceRequested = PE_parse_boot_argn("-itlawdliwmforce", &argument, sizeof(argument));
    const bool awdlFullRequested = PE_parse_boot_argn("-itlawdliwmfull", &argument, sizeof(argument));
    if (awdlForceRequested || awdlFullRequested || PE_parse_boot_argn("-itlawdliwm", &argument, sizeof(argument))) {
        const auto profile = ItlIwmAWDL::profile(
            com.sc_device_family == IWM_DEVICE_FAMILY_8000,
            com.sc_device_family == IWM_DEVICE_FAMILY_9000);
        const bool targetMatch = profile != ItlIwmAWDL::Profile::Unsupported;
        const bool firmwareMatch = ItlIwmAWDL::firmwareMatches(profile, com.sc_fwname, com.sc_fwver);
        const bool requiredFirmwareCaps = ItlIwmAWDL::capabilitiesMatch(profile,
            com.sc_device_family == IWM_DEVICE_FAMILY_8000, com.sc_mqrx_supported,
            isset(com.sc_enabled_capa, IWM_UCODE_TLV_CAPA_DQA_SUPPORT));
        awdlForceMode = awdlForceRequested;
        awdlDeviceMatch = targetMatch;
        awdlFirmwareMatch = firmwareMatch;
        // Force mode bypasses the hardware-family and firmware compatibility policy,
        // including the RX path/DQA capability gate. This is intentionally unsafe:
        // incompatible firmware may reject a command or restart. The iwm backend
        // and its software queue remain required because the implementation uses them.
        if (!awdlForceRequested && (!targetMatch || !firmwareMatch || !requiredFirmwareCaps)) {
            auto *controller = getController();
            controller->setProperty("ITLAWDLCoexStage", !requiredFirmwareCaps ?
                "unsupported-iwm-firmware-prerequisite" : "unsupported-iwm-device");
            controller->setProperty("ITLAWDLCoexForceMode", awdlForceMode);
            controller->setProperty("ITLAWDLCoexDeviceMatch", awdlDeviceMatch);
            controller->setProperty("ITLAWDLCoexFirmwareMatch", awdlFirmwareMatch);
        } else if (com.sc_nswq) {
            task_set(&awdlTask, iwm_awdl_task, this, "iwm_awdl");
            timeout_set(&awdlTimer, iwm_awdl_timeout, this);
            awdlEnabled = awdlTimer != nullptr;
            awdlFullPreset = awdlEnabled && awdlFullRequested;
            awdlTxEnabled = awdlEnabled &&
                (awdlFullPreset || PE_parse_boot_argn("-itlawdliwmtx", &argument, sizeof(argument)));
            awdlElectionEnabled = awdlTxEnabled &&
                !PE_parse_boot_argn("-itlawdlnoelect", &argument, sizeof(argument));
            awdlUmiEnabled = awdlTxEnabled &&
                !PE_parse_boot_argn("-itlawdlnoumi", &argument, sizeof(argument));
            awdlElection.reset();
            awdlElectionNow = {};
            awdlElectionRunUS = 0;
            awdlElectionLastMacChoiceVer = 0;
            awdlElectionChanges = awdlElectionMacOSUsed = awdlElectionMacOSFallback = awdlElectionClocked = awdlElectionPinned = 0;
            awdlElectSnapVer = 0;
            awdlElectSnap = {};
            awdlSyncSched.reset();
            awdlSyncAwAligned = awdlSyncFallback = 0;
            awdlUmiInFlight = false;
            awdlUmiInFlightSlot = -1;
            memset(awdlUmiInFlightPeer, 0, sizeof(awdlUmiInFlightPeer));
            awdlUmiSubmitted = awdlUmiAcked = awdlUmiFailed = awdlUmiSubmitFailed = 0;
            // Promiscuous RX is a separate iwm-only experiment. The tested-set
            // flag -itlawdlcoexdata defaults on globally, but enabling this
            // firmware filter by default faulted the AC 9461 during testing.
            const bool explicitDataRx = PE_parse_boot_argn("-itlawdliwmrxdata", &argument, sizeof(argument)) ||
                PE_parse_boot_argn("-itlawdldatarx", &argument, sizeof(argument));
            awdlDataRxPromiscEnabled = ItlIwmAWDL::promiscuousDataRx(awdlEnabled, explicitDataRx);
            awdlRocEnabled = awdlEnabled && PE_parse_boot_argn("-itlawdliwmroc", &argument, sizeof(argument));
            awdlRocTxEnabled = awdlRocEnabled && PE_parse_boot_argn("-itlawdliwmroctx", &argument, sizeof(argument));
            awdlRocPlanEnabled = awdlRocEnabled &&
                PE_parse_boot_argn("-itlawdliwmrocplan", &argument, sizeof(argument));
            awdlRocRate24 = awdlRocTxEnabled &&
                PE_parse_boot_argn("-itlawdliwmrocrate24", &argument, sizeof(argument));
            awdlRxSampleEnabled = PE_parse_boot_argn("-itlawdliwmrxsample", &argument, sizeof(argument));
            awdlRate54 = awdlTxEnabled &&
                PE_parse_boot_argn("-itlawdliwmrate54", &argument, sizeof(argument));
            awdlBaEnabled = awdlTxEnabled &&
                (awdlFullPreset || PE_parse_boot_argn("-itlawdliwmba", &argument, sizeof(argument)));
            awdlHtEnabled = awdlTxEnabled &&
                (awdlFullPreset || PE_parse_boot_argn("-itlawdliwmht", &argument, sizeof(argument)));
            /* S2: 2x2 MIMO HT (MCS15) for AWDL unicast data. */
            awdlMimo2x2 = awdlHtEnabled &&
                (awdlFullPreset || PE_parse_boot_argn("-itlawdliwm2x2", &argument, sizeof(argument)));
            /* VHT 80 MHz 2x2 + SGI for AWDL unicast data. The -itlawdliwm*
             * prefix collides with the base flag, so use an unrelated name. */
            awdlVht80 = awdlMimo2x2 &&
                (awdlFullPreset || PE_parse_boot_argn("-itlvht80", &argument, sizeof(argument)));
            /* LQ_CMD + STA_RATE opt-in: separate from -itlawdliwmba so BA can
             * be tested with per-frame rates before enabling the LQ table. */
            awdlLqEnabled = awdlBaEnabled &&
                (awdlFullPreset || PE_parse_boot_argn("-itlv80lq", &argument, sizeof(argument)));
            /* Opt-out fallback switches for VHT80 LDPC, BA-driven rate stepping,
             * 1SS STBC, MPDU start spacing, and A-MPDU frame limit. */
            awdlVht80Bcc = awdlVht80 &&
                PE_parse_boot_argn("-itlv80bcc", &argument, sizeof(argument));
            awdlLqStepEnabled = awdlLqEnabled &&
                !PE_parse_boot_argn("-itlawdlnostep", &argument, sizeof(argument));
            awdlLqStbcEnabled = awdlLqEnabled &&
                !PE_parse_boot_argn("-itlawdlnostbc", &argument, sizeof(argument));
            awdlLqStart1ss = awdlLqEnabled &&
                PE_parse_boot_argn("-itlawdl1ss", &argument, sizeof(argument));
            awdlLqRtsEnabled = awdlLqEnabled &&
                PE_parse_boot_argn("-itlawdlrts", &argument, sizeof(argument));
            int stepValue = -1;
            if (awdlLqEnabled &&
                PE_parse_boot_argn("itlawdlstep", &stepValue, sizeof(stepValue)) &&
                stepValue >= 0 && stepValue < ItlAWDL::kIwmLqStepCount)
                awdlLqStartStep = stepValue;
            int aggLimitValue = 0;
            if (PE_parse_boot_argn("itlawdlagg", &aggLimitValue, sizeof(aggLimitValue)))
                awdlAggFrameLimit = ItlAWDL::sanitizeAggFrameLimit(aggLimitValue);
            int densValue = -1;
            if (PE_parse_boot_argn("itlawdldens", &densValue, sizeof(densValue)))
                awdlBaMpduDensUS = ItlAWDL::sanitizeMpduDensityUS(densValue);
            awdlAwSyncEnabled = awdlEnabled &&
                (awdlFullPreset || PE_parse_boot_argn("-itlawdliwmawsync", &argument, sizeof(argument)));
            /* -itlawdlresync: forget a refuted peer schedule, re-negotiate BA
             * automatically after AP <-> standalone switches, resist foreign
             * sync hijackers, and pin active AirDrop data peers. */
            awdlResyncOnSwitch = awdlEnabled &&
                (awdlFullPreset || PE_parse_boot_argn("-itlawdlresync", &argument, sizeof(argument)));
            /* -itlawdltx64: 64 frames per 2 ms tick instead of 32, so the TX
             * submission ceiling rises from ~24 MB/s to ~47 MB/s. */
            awdlTxBurst64 = awdlTxEnabled &&
                (awdlFullPreset || PE_parse_boot_argn("-itlawdltx64", &argument, sizeof(argument)));
            /* -itlawdlnopaus: no sync-gate pause during bulk TX.
             * -itlawdlnohwpa: keep software away-gate without hardware
             * IWM_STA_FLG_DISABLE_TX pause on the peer station. */
            awdlTxNoPause = awdlAwSyncEnabled &&
                PE_parse_boot_argn("-itlawdlnopaus", &argument, sizeof(argument));
            awdlPeerHwPauseEnabled = awdlAwSyncEnabled && !awdlTxNoPause &&
                !PE_parse_boot_argn("-itlawdlnohwpa", &argument, sizeof(argument));
            /* Completion-driven BA refill (aligned with hal_iwx -itlawdlcoexbarefill):
             * refill awdlAggQueue immediately when BA_NOTIF reclaims slots instead
             * of waiting for the next awdlTimer tick. -itlawdlnobarefill opts out. */
            awdlBaRefillEnabled = awdlBaEnabled &&
                (awdlFullPreset || PE_parse_boot_argn("-itlawdlbarefill", &argument, sizeof(argument))) &&
                !PE_parse_boot_argn("-itlawdlnobarefill", &argument, sizeof(argument));
            /* Shorter interrupt coalescing (aligned with hal_iwx itlawdlintcoal=4,
             * 4 * 32 us = 128 us vs default 0x40 = 2048 us) so BA notifications and
             * inbound QUIC ACKs reach the host promptly. -itlawdlnocoal keeps 0x40. */
            awdlIntCoalescing = IWM_HOST_INT_TIMEOUT_DEF;
            if (awdlTxEnabled && (awdlFullPreset || awdlBaEnabled) &&
                !PE_parse_boot_argn("-itlawdlnocoal", &argument, sizeof(argument)))
                awdlIntCoalescing = 4;
            int coalValue = -1;
            if (awdlEnabled &&
                PE_parse_boot_argn("itlawdlintcoal", &coalValue, sizeof(coalValue)) &&
                coalValue >= IWM_HOST_INT_TIMEOUT_MIN && coalValue <= IWM_HOST_INT_TIMEOUT_MAX)
                awdlIntCoalescing = uint8_t(coalValue);
            /* Stall recovery: off by default. l3qua confirmed on the AC 9461 that it breaks
             * AirDrop and that removing it restores transfers, so it is now opt-in via
             * -itlawdliwmstallrec instead of opt-out. */
            awdlStallRecoverEnabled =
                PE_parse_boot_argn("-itlawdliwmstallrec", &argument, sizeof(argument));
            /* No-association listener: with Wi-Fi on but no network joined, bind the
             * AWDL LISTENER MAC alone to the idle station PHY on an allowed AWDL
             * channel. Same flag name as iwx's unassociated mode (#186). */
            awdlStandaloneEnabled = awdlEnabled &&
                (awdlFullPreset || PE_parse_boot_argn("-itlawdlunassoc", &argument, sizeof(argument))) &&
                !PE_parse_boot_argn("-itlawdlnounassoc", &argument, sizeof(argument));
            /* Dual-PHY AWDL (-itlawdliwmmulti): keep the station on phyctxt[0]
             * (any AP channel, e.g. ch 48) and bind the AWDL listener to its own
             * phyctxt[1] on an AWDL social channel (149/44/6) using firmware
             * DYNAMIC_QUOTA (aligned with hal_iwx -itlawdlcoexmulti).
             * -itlawdliwmmulti20 forces 20 MHz on phyctxt[1]. */
            awdlMultiEnabled = awdlEnabled && !awdlRocEnabled &&
                PE_parse_boot_argn("-itlawdliwmmulti", &argument, sizeof(argument));
            awdlMultiForce20 = awdlMultiEnabled &&
                PE_parse_boot_argn("-itlawdliwmmulti20", &argument, sizeof(argument));
            awdlMultiActive = false;
            awdlMultiWidth = 0;
            awdlMultiPhyWidth = -1;
            awdlPhyBuildingId = -1;
            awdlMultiPhyResult = 0;
            awdlMultiPhyUncertainGen = -1;
            awdlMultiWide80FailedGen = -1;
            awdlMultiBindFailedGen = -1;
            awdlMultiState = awdlMultiEnabled
                ? (isset(com.sc_enabled_capa, IWM_UCODE_TLV_CAPA_DYNAMIC_QUOTA)
                    ? "waiting" : "no-dynamic-quota")
                : "off";
            awdlMultiAdds = awdlMultiFallbacks = 0;
            awdlHonorOff = awdlEnabled && !awdlRocEnabled &&
                !PE_parse_boot_argn("-itlawdliwmnooff", &argument, sizeof(argument));
            awdlMultiOffParked = false;
            awdlMultiLinkSettled = false;
            awdlMultiLinkChan = 0;
            awdlMultiLinkGen = -1;
            awdlMultiLinkSeenUS = 0;
            awdlMultiOffSinceUS = 0;
            awdlMultiOffRemoves = awdlMultiOffWakes = awdlOffSyncSkips = 0;
            /* TXOP 突发：boot-arg 写 itlwtxop=<微秒>（不带前导 '-'）给 EDCA 填 txop，
             * -itlawdliwmvo 把数据放 VO。XNU 的 PE_parse_boot_argn 对以 '-' 开头的
             * 参数一律当布尔开关，值恒为 1，带值参数必须无 '-'。 */
            awdlTxVo = awdlTxEnabled &&
                (awdlFullPreset || PE_parse_boot_argn("-itlawdliwmvo", &argument, sizeof(argument)));
            int txopValue = 0;
            if (PE_parse_boot_argn("itlwtxop", &txopValue, sizeof(txopValue)) &&
                txopValue > 0 && txopValue <= 8160)
                awdlTxopUS = (unsigned)txopValue;
            /* Aggregate queue FIFO 高优先级实验：-itlwaggvo 把 AWDL 聚合队列从
             * BE FIFO 换到 VO FIFO（EDCA 参数不变）。 */
            awdlAggVo = awdlTxEnabled &&
                (awdlFullPreset || PE_parse_boot_argn("-itlwaggvo", &argument, sizeof(argument)));
            /* 接收方向 Block Ack：-itlawdlrxba 在收到对端 ADDBA Request 时回
             * ADDBA Response，并把 RX BA 挂到 AWDL peer station，让对端发送走 A-MPDU。
             * 默认启用宿主侧 RX 重排缓冲；-itlawdlnoreorder 可显式关闭做对比。 */
            awdlRxBaEnabled = awdlEnabled &&
                (awdlFullPreset || PE_parse_boot_argn("-itlawdlrxba", &argument, sizeof(argument)));
            awdlRxReorderEnabled = awdlRxBaEnabled &&
                !PE_parse_boot_argn("-itlawdlnoreorder", &argument, sizeof(argument));
            /* 只读诊断：-itlawdlrxdiag 统计对端→Mac 的 MPDU 间隔、SN 连续性和 PHY 速率。
             * 故意不纳入 -itlawdliwmfull，需要抓统计分析时单独开启。 */
            awdlRxDiag = awdlEnabled &&
                PE_parse_boot_argn("-itlawdlrxdiag", &argument, sizeof(argument));
            /* 兜底：开了 VO 但没给 txop 值也走 3008，免得只测到一半变量。 */
            if (awdlTxVo && !awdlTxopUS)
                awdlTxopUS = 3008;
            /* GO 隔离探针：在 LISTENER 上下文上只换 mac_type。 */
            apGoProbe2 = PE_parse_boot_argn("-itlawdlapgo2", &argument, sizeof(argument));
            /* GO 决定性实验：GO 保持 + beacon 模板。 */
            apGoProbe3 = PE_parse_boot_argn("-itlawdlapgo3", &argument, sizeof(argument));
            awdlAwSyncSched = {};
            // Entry 0 = extended AW 0, as the wire format defines and as iwx's
            // iface161 policy assumes until 300 frames calibrate it. A refutation
            // turns the assumption off and the gate falls back to blind sending.
            awdlAwSyncSched.assumeZero = true;
            awdlAwSyncSched.reset();
            awdlAwSyncGate.resetAll();
            awdlLqBaSkippedAway = 0;
            awdlPeerTxPaused = false;
            awdlPeerTxHwPauses = awdlPeerTxHwResumes = awdlPeerTxHwPauseErrors = 0;
            awdlBaRefillKicks = awdlBaRefillFrames = awdlBaEmptyWithReady = 0;
            awdlBaPeerWindow = 0;
            awdlBaTxDelbaPending = false;
            awdlBaTxDelbaRecoveries = 0;
            memset(awdlAwSyncAddr, 0, sizeof(awdlAwSyncAddr));
            memset(awdlAwSyncPendingAddr, 0, sizeof(awdlAwSyncPendingAddr));
            awdlAwSyncLastDataValid = false;
            memset(awdlAwSyncLastDataAddr, 0, sizeof(awdlAwSyncLastDataAddr));
            memset(awdlAwSyncLastDataSeq, 0, sizeof(awdlAwSyncLastDataSeq));
            awdlAwSyncLastDataPresent = 0;
            awdlAwSyncPendingCount = awdlAwSyncIgnored = 0;
            awdlAwSyncHeardUS = awdlDataPeerPinnedUS = 0;
            awdlAwSyncSent = awdlAwSyncDefer = awdlAwSyncUnknown = 0;
            awdlAwSyncLate = awdlAwSyncReset = 0;
            if (awdlRocEnabled) {
                if (!awdlTxEnabled && !awdlRocTxEnabled) {
                    // A leading 's' makes the boot argument unambiguously a string.
                    char selector[19] = {};
                    if (PE_parse_boot_argn("itlawdlbeacon", selector, sizeof(selector)) &&
                        selector[0] == 's' && !selector[17] && !selector[18])
                        awdlRocBeaconFingerprint = ItlIwmAWDL::beaconFingerprint(selector + 1);
                }
                awdlRocBlocked = !awdlForceMode &&
                    (!isset(com.sc_enabled_capa, IWM_UCODE_TLV_CAPA_HOTSPOT_SUPPORT) ||
                    !isset(com.sc_enabled_capa, IWM_UCODE_TLV_CAPA_ULTRA_HB_CHANNELS) ||
                    !isset(com.sc_ucode_api, IWM_UCODE_TLV_API_WIFI_MCC_UPDATE));
                awdlRoc = {};
                awdlRocStage = awdlRocBlocked ? "unsupported-firmware" : "waiting-for-link";
            }
            awdlStage = awdlEnabled ? "waiting-for-link" : "no-timer";
            getController()->setProperty("ITLAWDLCoexBackend", "iwm");
            /* 固件能力位：AP/热点是否在固件声明支持范围内 */
            getController()->setProperty("ITLAWDLAPCapHotspot",
                (uint32_t)(isset(com.sc_enabled_capa, IWM_UCODE_TLV_CAPA_HOTSPOT_SUPPORT) ? 1 : 0), 32);
            getController()->setProperty("ITLAWDLAPCapUltraHB",
                (uint32_t)(isset(com.sc_enabled_capa, IWM_UCODE_TLV_CAPA_ULTRA_HB_CHANNELS) ? 1 : 0), 32);
            getController()->setProperty("ITLAWDLAPCapBoundCDB",
                (uint32_t)(isset(com.sc_enabled_capa, IWM_UCODE_TLV_CAPA_BINDING_CDB_SUPPORT) ? 1 : 0), 32);
            getController()->setProperty("ITLAWDLAPCapDynQuota",
                (uint32_t)(isset(com.sc_enabled_capa, IWM_UCODE_TLV_CAPA_DYNAMIC_QUOTA) ? 1 : 0), 32);
            iwm_awdl_publish();
            // Standalone mode must start ticking at attach time: when the interface
            // comes up without a network there is no newstate transition to arm it,
            // and the listener otherwise sat in "waiting-for-link" forever.
            if (awdlStandaloneEnabled)
                iwm_awdl_arm(1000);
        } else {
            auto *controller = getController();
            controller->setProperty("ITLAWDLCoexStage", "missing-iwm-software-queue");
            controller->setProperty("ITLAWDLCoexForceMode", awdlForceMode);
            controller->setProperty("ITLAWDLCoexDeviceMatch", awdlDeviceMatch);
            controller->setProperty("ITLAWDLCoexFirmwareMatch", awdlFirmwareMatch);
        }
    }
#endif
    return true;
}

#if defined(ITL_AWDL_NATIVE) && defined(AIRPORT_VTD)
extern bool itlAWDLBuildVerified();
extern bool itlAWDLIwmAddress(IOEthernetController *, uint8_t *);
extern bool itlAWDLIwmChannelPlan(uint8_t *, uint32_t *);

namespace {
constexpr uint32_t listenerMac = IWM_FW_CMD_ID_AND_COLOR(1, 0);

uint64_t iwm_awdl_now_us()
{
    uint64_t absolute, ns;
    clock_get_uptime(&absolute);
    absolutetime_to_nanoseconds(absolute, &ns);
    return ns / 1000;
}

// -itlawdlunassoc: settle before the standalone listener is rebuilt after a Wi-Fi
// scan; iwx's unassociated mode waits the same 500 ms (kAwdlUnassocIdleSettleUS).
constexpr uint64_t kAwdlUnassocIdleSettleUS = 500000ULL;
}

#if defined(ITL_AWDL_NATIVE) && defined(AIRPORT_VTD)
// ---- AW start / end event builders, driven by AirportItlwmV2's -itlawstart timer ----
// The glue posts APPLE80211_M_AWDL_AVAILABILITY_WINDOW_START (41) / END (43) on the AWDL
// interface; IO80211AWDLPeerManager::monitorAWEvents reads them as the AW start event that
// stops its per-second "checking election" warnings. iwx builds these from its scheduler;
// iwm builds them from the peer's schedule (PeerSchedule clock) and macOS's own channel
// plan, so the kernel finally sees the AW that the force mode has been driving all along.
// The glue picks these via itlAWDLBuildersUseIwm(true) at attach; the iwx functions keep
// their names and stay the default.
extern volatile uint32_t itlAWDLSyncOn;
extern volatile uint32_t itlAWDLAwStartFollowing;
void itlAWDLBuildersUseIwm(bool);
static uint32_t g_iwmAwStartLastEaw;
static uint8_t g_iwmAwStartLastMaster[6] = {};
static bool g_iwmAwStartLastClockValid = false;
static bool g_iwmAwStartHaveLast = false, g_iwmAwOpen = false;
static uint64_t g_iwmAwOpenStartUS = 0, g_iwmAwOpenEawUS = 0;

bool itlAWDLAwStartIwm(uint8_t *out, uint64_t *nextInUS)
{
    if (nextInUS)
        *nextInUS = 100000;
    ItlIwm *iwm = __atomic_load_n(&g_iwmAwdl, __ATOMIC_ACQUIRE);
    if (!out || !nextInUS || !iwm || !itlAWDLSyncOn)
        return false;
    const uint64_t now = iwm_awdl_now_us();
    uint32_t eaw = 0;
    uint64_t into = 0;
    uint64_t eawUS = 0;
    uint8_t masterAddr[6] = {};
    uint8_t topMasterAddr[6] = {};
    uint32_t following = 1;
    ItlIwm::IwmElectionSnapshot snap{};
    if (iwm->iwmAwdlElectionSnapshot(&snap) &&
        snap.active && snap.runUS && now >= snap.runUS && now - snap.runUS <= 2000000ULL) {
        const ItlAWDL::Clock c = snap.clockValid && snap.clock.eawUS ? snap.clock : ItlAWDL::ownClock();
        if (memcmp(g_iwmAwStartLastMaster, snap.advert.master, 6) != 0 ||
            g_iwmAwStartLastClockValid != snap.clockValid) {
            g_iwmAwStartHaveLast = false;
            memcpy(g_iwmAwStartLastMaster, snap.advert.master, 6);
            g_iwmAwStartLastClockValid = snap.clockValid;
        }
        eawUS = c.eawUS;
        eaw = ItlAWDL::clockEawAt(c, now, &into);
        following = snap.following ? 1U : 0U;
        memcpy(masterAddr, snap.advert.sync, 6);
        memcpy(topMasterAddr, snap.advert.master, 6);
    } else {
        ItlAWDL::PeerSchedule &s = iwm->iwmAwSyncSched();
        // D7: the AW window is the listener's own AF clock, not the peer's. Real chips keep
        // reporting AW starts every EAW while sync is enabled even when the peer has nothing to
        // say; the peer's sync frames only phase-align the anchor. Gating on s.fresh() stalled
        // the events for 20+ s stretches (kPeerScheduleStaleUS=2 s < the iPad's sync cadence)
        // and IO80211AWDLPeerManager went straight back to its per-second "Did not get AW start
        // event ... checking election" storm. Gate on calibration only: eawUS known means the
        // period is learned; the anchor free-runs between frames.
        if (!s.eawUS)
            return false;
        eawUS = s.eawUS;
        eaw = s.eawAt(now, &into);
        memcpy(masterAddr, iwm->iwmAwSyncAddr(), 6);
        memcpy(topMasterAddr, iwm->iwmAwSyncAddr(), 6);
    }
    if (g_iwmAwStartHaveLast && eaw == g_iwmAwStartLastEaw) {
        // The glue clamps the timer to 200 ms, which fires early on long extended AWs:
        // nothing new to post, come back at the boundary.
        *nextInUS = eawUS - into;
        return false;
    }
    g_iwmAwStartHaveLast = true;
    g_iwmAwStartLastEaw = eaw;
    const uint64_t start = now - into;
    *nextInUS = eawUS - into;
    // macOS's own entry for this slot, as sanityCheckAWStart compares it; 0 stays 0.
    uint8_t plan[16] = {};
    uint32_t planVersion = 0;
    itlAWDLIwmChannelPlan(plan, &planVersion);
    const uint32_t ch = plan[eaw & 15];
    memset(out, 0, 36);
    const uint16_t seq = uint16_t(eaw * 4);
    out[0] = uint8_t(seq);
    out[1] = uint8_t(seq >> 8);
    itlAWDLAwStartFollowing = following;
    memcpy(out + 0x08, masterAddr, 6);    // Master
    memcpy(out + 0x0e, topMasterAddr, 6); // TopMaster
    const uint32_t ts = uint32_t(start);
    out[0x14] = uint8_t(ts >> 24);
    out[0x15] = uint8_t(ts >> 16);
    out[0x16] = uint8_t(ts >> 8);
    out[0x17] = uint8_t(ts);
    const uint32_t version = 1;
    memcpy(out + 0x18, &version, 4);
    memcpy(out + 0x1c, &ch, 4);
    const uint32_t flags = !ch ? 0 : 0x2 /* 20 MHz */ | (ch <= 14 ? 0x8u /* 2.4 GHz */ : 0x10u /* 5 GHz */);
    memcpy(out + 0x20, &flags, 4);
    g_iwmAwOpen = true;
    g_iwmAwOpenStartUS = start;
    g_iwmAwOpenEawUS = eawUS;
    return true;
}

bool itlAWDLAwEndIwm(uint8_t *out, size_t length)
{
    ItlIwm *iwm = __atomic_load_n(&g_iwmAwdl, __ATOMIC_ACQUIRE);
    if (!out || length < 40 || !iwm || !g_iwmAwOpen)
        return false;
    ItlAWDL::PeerSchedule &s = iwm->iwmAwSyncSched();
    const uint64_t eawUS = g_iwmAwOpenEawUS ? g_iwmAwOpenEawUS : s.eawUS;
    if (!eawUS)
        return false;
    const uint64_t end = g_iwmAwOpenStartUS + eawUS;
    const uint64_t now = iwm_awdl_now_us();
    if (now < end)
        return false;
    memset(out, 0, length);
    const uint32_t ts = uint32_t(end);
    out[0x04] = uint8_t(ts >> 24);
    out[0x05] = uint8_t(ts >> 16);
    out[0x06] = uint8_t(ts >> 8);
    out[0x07] = uint8_t(ts);
    // Intel firmware keeps beacon tracking to itself: one per 102.4 ms while the
    // station has a channel, as the iwx estimate does.
    const uint32_t beacons = uint32_t((now - g_iwmAwOpenStartUS) / 102400);
    memcpy(out + 0x0c, &beacons, 4);
    g_iwmAwOpen = false;
    return true;
}

bool ItlIwm::iwmAwdlDataCounts(uint32_t *rxPkts, uint32_t *txPkts) const
{
    if (!rxPkts || !txPkts || dmaDetaching || !awdlBound || awdlBlocked || awdlBusy)
        return false;
    *rxPkts = __atomic_load_n(&com.sc_awdl_rx.data, __ATOMIC_RELAXED);
    *txPkts = __atomic_load_n(&awdlTx.data, __ATOMIC_RELAXED);
    return true;
}

unsigned ItlIwm::iwmAwdlDataPeers(ItlAWDL::DataPeer *out, unsigned max, uint64_t withinUS, uint64_t *nowUS) const
{
    if (!out || !max || !nowUS || dmaDetaching || !awdlBound || awdlBlocked || awdlBusy)
        return 0;
    const uint64_t now = iwm_awdl_now_us();
    *nowUS = now;
    return awdlDataActivity.snapshot(out, max, now, withinUS);
}

bool ItlIwm::iwmAwdlElectionSnapshot(IwmElectionSnapshot *out) const
{
    if (!out)
        return false;
    for (unsigned attempt = 0; attempt < 4; ++attempt) {
        const uint32_t v1 = __atomic_load_n(&awdlElectSnapVer, __ATOMIC_ACQUIRE);
        if (!v1)
            return false;
        if (v1 & 1)
            continue;
        IwmElectionSnapshot copy = awdlElectSnap;
        __atomic_thread_fence(__ATOMIC_SEQ_CST);
        const uint32_t v2 = __atomic_load_n(&awdlElectSnapVer, __ATOMIC_ACQUIRE);
        if (v1 == v2) {
            *out = copy;
            return true;
        }
    }
    return false;
}

bool ItlIwm::iwmAwdlClockState(ItlAWDL::ElectionAdvert *advert, ItlAWDL::Clock *clock) const
{
    if (!advert || !clock || dmaDetaching || !awdlBound || awdlBlocked || awdlBusy || !awdlElectionEnabled)
        return false;
    IwmElectionSnapshot snap{};
    if (!iwmAwdlElectionSnapshot(&snap) || !snap.active || !snap.runUS)
        return false;
    const uint64_t now = iwm_awdl_now_us();
    if (now < snap.runUS || now - snap.runUS > 1000000ULL)
        return false;
    *advert = snap.advert;
    *clock = snap.clockValid ? snap.clock : ItlAWDL::ownClock();
    return true;
}

bool itlAWDLDataCountsIwm(uint32_t *rxPkts, uint32_t *txPkts)
{
    const ItlIwm *iwm = __atomic_load_n(&g_iwmAwdl, __ATOMIC_ACQUIRE);
    return iwm ? iwm->iwmAwdlDataCounts(rxPkts, txPkts) : false;
}

unsigned itlAWDLDataPeersIwm(ItlAWDL::DataPeer *out, unsigned max, uint64_t withinUS, uint64_t *nowUS)
{
    const ItlIwm *iwm = __atomic_load_n(&g_iwmAwdl, __ATOMIC_ACQUIRE);
    return iwm ? iwm->iwmAwdlDataPeers(out, max, withinUS, nowUS) : 0;
}

bool itlAWDLClockStateIwm(ItlAWDL::ElectionAdvert *advert, ItlAWDL::Clock *clock)
{
    const ItlIwm *iwm = __atomic_load_n(&g_iwmAwdl, __ATOMIC_ACQUIRE);
    return iwm ? iwm->iwmAwdlClockState(advert, clock) : false;
}

bool itlAWDLIwmUmiEnabled()
{
    const ItlIwm *iwm = __atomic_load_n(&g_iwmAwdl, __ATOMIC_ACQUIRE);
    return iwm ? iwm->iwmAwdlUmiActive() : false;
}

bool itlAWDLIwmVht80Active()
{
    const ItlIwm *iwm = __atomic_load_n(&g_iwmAwdl, __ATOMIC_ACQUIRE);
    return iwm ? iwm->iwmAwdlVht80Active() : true;
}

void ItlIwm::iwmAwdlWakeFromSync()
{
    if (!awdlEnabled || !awdlHonorOff || dmaDetaching || awdlBlocked ||
        (com.sc_flags & IWM_FLAG_SHUTDOWN) || !com.sc_nswq)
        return;
    if (__atomic_load_n(&awdlMultiOffParked, __ATOMIC_ACQUIRE))
        task_add(com.sc_nswq, &awdlTask);
}

void itlAWDLIwmSyncNotify(bool enabled)
{
    if (!enabled)
        return;
    ItlIwm *iwm = __atomic_load_n(&g_iwmAwdl, __ATOMIC_ACQUIRE);
    if (iwm)
        iwm->iwmAwdlWakeFromSync();
}
#endif

void ItlIwm::iwm_awdl_publish()
{
    auto *controller = getController();
    controller->setProperty("ITLAWDLCoexAdded", awdlBound && !awdlBlocked && !awdlBusy);
    controller->setProperty("ITLAWDLCoexStandalone", awdlStandaloneEnabled);
    controller->setProperty("ITLAWDLCoexStandaloneBound", awdlStandaloneBound);
    controller->setProperty("ITLAWDLCoexStandaloneChannel", uint32_t(awdlStandaloneChannel), 32);
    controller->setProperty("ITLAWDLCoexStandalonePhyResult", uint32_t(awdlStandalonePhyResult), 32);
    controller->setProperty("ITLAWDLCoexMultiEnabled", awdlMultiEnabled);
    controller->setProperty("ITLAWDLCoexMultiActive", awdlMultiActive);
    controller->setProperty("ITLAWDLCoexMultiWidth", uint32_t(awdlMultiWidth), 32);
    controller->setProperty("ITLAWDLCoexMultiState", awdlMultiState);
    controller->setProperty("ITLAWDLCoexMultiPhyResult", uint32_t(awdlMultiPhyResult), 32);
    controller->setProperty("ITLAWDLCoexMultiAdds", awdlMultiAdds, 32);
    controller->setProperty("ITLAWDLCoexMultiFallbacks", awdlMultiFallbacks, 32);
    controller->setProperty("ITLAWDLIwmHonorOff", awdlHonorOff);
    controller->setProperty("ITLAWDLIwmSyncOn", __atomic_load_n(&itlAWDLSyncOn, __ATOMIC_ACQUIRE), 32);
    controller->setProperty("ITLAWDLIwmOffSyncSkips", awdlOffSyncSkips, 32);
    controller->setProperty("ITLAWDLIwmOffRemoves", awdlMultiOffRemoves, 32);
    controller->setProperty("ITLAWDLIwmOffWakes", awdlMultiOffWakes, 32);
    controller->setProperty("ITLAWDLCoexForceMode", awdlForceMode);
    controller->setProperty("ITLAWDLCoexDeviceMatch", awdlDeviceMatch);
    controller->setProperty("ITLAWDLCoexFirmwareMatch", awdlFirmwareMatch);
    controller->setProperty("ITLAWDLCoexChannel", uint32_t(com.sc_awdl_channel), 32);
    controller->setProperty("ITLAWDLCoexStage", awdlStage);
    {
        const uint64_t dbgNow = iwm_awdl_now_us();
        char dbg[160];
        snprintf(dbg, sizeof(dbg), "flags=0x%x state=%u ready_ms=%lld cand=%u chan=%u blocked_ms=%lld stale_clears=%u scan_ms=%lld wcl_scan=%d/%d busy=%d",
                 (unsigned)com.sc_flags, (unsigned)com.sc_ic.ic_state,
                 awdlReadyAt ? (long long)((int64_t)(awdlReadyAt - dbgNow) / 1000) : -1LL,
                 awdlCandidateChannel, iwm_awdl_station_channel(),
                 awdlScanBlockedSince ? (long long)((dbgNow - awdlScanBlockedSince) / 1000) : -1LL,
                 awdlStaleScanClears,
                 awdlScanHeldUS ? (long long)((int64_t)(dbgNow - awdlScanHeldUS) / 1000) : -1LL,
                 com.sc_ic.ic_wcl_scan_requested ? 1 : 0, com.sc_ic.ic_wcl_join_requested ? 1 : 0,
                 com.sc_ic.ic_awdl_data_busy ? 1 : 0);
        controller->setProperty("ITLAWDLCoexStandaloneDbg", dbg);
    }
    controller->setProperty("ITLAWDLCoexFaultReason", awdlFaultReason);
    controller->setProperty("ITLAWDLCoexTxRequested", awdlTxEnabled);
    controller->setProperty("ITLAWDLCoexMacResult", uint32_t(awdlMacResult), 32);
    controller->setProperty("ITLAWDLCoexBindResult", uint32_t(awdlBindResult), 32);
    controller->setProperty("ITLAWDLCoexBindStatus", awdlBindingStatus, 32);
    controller->setProperty("ITLAWDLCoexTxSetupResult", uint32_t(awdlTxResult), 32);
    controller->setProperty("ITLAWDLCoexLastError", uint32_t(awdlLastError), 32);
    iwm_aw_sync_publish();
    controller->setProperty("ITLAWDLCoexAdds", awdlAdds, 32);
    controller->setProperty("ITLAWDLCoexRecovers", awdlRecovers, 32);
    controller->setProperty("ITLAWDLCoexTxopUS", awdlTxopUS, 32);
    controller->setProperty("ITLAWDLCoexAggVo", (uint32_t)(awdlAggVo ? 1 : 0), 32);
    controller->setProperty("ITLAWDLCoexDataSeq", awdlDataSeq, 32);
    controller->setProperty("ITLAWDLCoexTxOnVo", (uint32_t)(awdlTxVo ? 1 : 0), 32);
    controller->setProperty("ITLAWDLIwmFullPreset", awdlFullPreset);
    controller->setProperty("ITLAWDLIwmHt", awdlHtEnabled);
    controller->setProperty("ITLAWDLCoexRemoves", awdlRemoves, 32);
    controller->setProperty("ITLAWDLCoexFaults", awdlFaults, 32);
    controller->setProperty("ITLAWDLCoexRxDataPromisc", awdlDataRxPromiscEnabled);
    if (awdlRocEnabled) {
        controller->setProperty("ITLAWDLCoexHomeChannel", uint32_t(iwm_awdl_associated_channel()), 32);
        controller->setProperty("ITLAWDLCoexStationChannel", uint32_t(iwm_awdl_station_channel()), 32);
        controller->setProperty("ITLAWDLCoexRocStage", awdlRocStage);
        controller->setProperty("ITLAWDLCoexRocChannel", uint32_t(awdlRocChannel), 32);
        controller->setProperty("ITLAWDLCoexRocAllowedMask", uint32_t(awdlRocMask), 32);
        controller->setProperty("ITLAWDLCoexRocMccMask", uint32_t(awdlRocMcc.mask), 32);
        controller->setProperty("ITLAWDLCoexRocHostMask", uint32_t(awdlRocHostMask), 32);
        controller->setProperty("ITLAWDLCoexRocMccListenMask", uint32_t(awdlRocMcc.listenMask), 32);
        controller->setProperty("ITLAWDLCoexRocHostListenMask", uint32_t(awdlRocHostListenMask), 32);
        controller->setProperty("ITLAWDLCoexRocListenMask", uint32_t(awdlRocListenMask), 32);
        controller->setProperty("ITLAWDLCoexRocPlanEnabled", awdlRocPlanEnabled);
        controller->setProperty("ITLAWDLCoexRocPlanReady", awdlRocPlanReady);
        controller->setProperty("ITLAWDLCoexRocPlanVersion", awdlRocPlanVersion, 32);
        controller->setProperty("ITLAWDLCoexRocPlanRequestedMask", uint32_t(awdlRocPlanRequestedMask), 32);
        controller->setProperty("ITLAWDLCoexRocPlanFirst", uint32_t(awdlRocPlanFirst), 32);
        controller->setProperty("ITLAWDLCoexRocPlanSecond", uint32_t(awdlRocPlanSecond), 32);
        controller->setProperty("ITLAWDLCoexRocTxFirst", uint32_t(awdlRocTxFirst), 32);
        controller->setProperty("ITLAWDLCoexRocTxSecond", uint32_t(awdlRocTxSecond), 32);
        controller->setProperty("ITLAWDLCoexRocTxPlanSlotMask", uint32_t(awdlRocTxPlanSlots), 32);
        if (awdlRocPlanEnabled && awdlRocTxEnabled) {
            char plan[64] = {};
            size_t used = 0;
            for (unsigned i = 0; i < nitems(awdlRocTxPlan) && used < sizeof(plan); ++i) {
                const int written = snprintf(plan + used, sizeof(plan) - used, "%s%u",
                    i ? "," : "", unsigned(awdlRocTxPlan[i]));
                if (written < 0 || size_t(written) >= sizeof(plan) - used)
                    break;
                used += size_t(written);
            }
            controller->setProperty("ITLAWDLCoexRocEffectivePlan", plan);
        }
        char profile[160];
        const auto &mcc = awdlRocMcc;
        const auto &nvm = com.sc_awdl_nvm_flags;
        snprintf(profile, sizeof(profile),
            "mcc=%04x source=%u count=%u status=%u mccFlags(6/40/44/149)=%04x/%04x/%04x/%04x nvmFlags=%04x/%04x/%04x/%04x",
            unsigned(mcc.country), unsigned(mcc.source), mcc.count, mcc.status,
            mcc.flags[0], mcc.flags[1], mcc.flags[2], mcc.flags[3],
            unsigned(nvm[6]), unsigned(nvm[40]), unsigned(nvm[44]), unsigned(nvm[149]));
        controller->setProperty("ITLAWDLCoexRocProfile", profile);
        controller->setProperty("ITLAWDLCoexRocDwellMinUS", awdlRocDwellMin, 32);
        controller->setProperty("ITLAWDLCoexRocDwellMaxUS", awdlRocDwellMax, 32);
        controller->setProperty("ITLAWDLCoexRocMPDU", awdlRocMpdu, 32);
        controller->setProperty("ITLAWDLCoexRocMPDUBad", awdlRocMpduBad, 32);
        controller->setProperty("ITLAWDLCoexRocRxWindowMPDU", awdlRocWindowMpdu, 32);
        controller->setProperty("ITLAWDLCoexRocRxWindowOtherChannelMPDU", awdlRocWindowOtherChannelMpdu, 32);
        controller->setProperty("ITLAWDLCoexRocRxWindowBadStatus", awdlRocWindowBadStatus, 32);
        controller->setProperty("ITLAWDLCoexRocRxWindowLastChannel", awdlRocWindowLastChannel, 32);
        controller->setProperty("ITLAWDLCoexRocRxWindowLastStatus", awdlRocWindowLastStatus, 32);
        controller->setProperty("ITLAWDLCoexRocBeacons", awdlRocBeacons, 32);
        if (awdlRocBeaconFingerprint) {
            controller->setProperty("ITLAWDLCoexRocTargetBeacons", awdlRocTargetBeacons, 32);
            controller->setProperty("ITLAWDLCoexRocTargetOutsideWindow", awdlRocTargetOutsideWindow, 32);
            controller->setProperty("ITLAWDLCoexRocTargetScanBeacons", awdlRocTargetScanBeacons, 32);
        }
        controller->setProperty("ITLAWDLCoexRocActionCandidates", awdlRocActionCandidates, 32);
        controller->setProperty("ITLAWDLCoexRocUnconfirmedMPDU", awdlRocUnconfirmedMpdu, 32);
        controller->setProperty("ITLAWDLCoexRocVisits", awdlRocVisits, 32);
        controller->setProperty("ITLAWDLCoexRocStarts", awdlRocStarts + awdlRoc.starts, 32);
        controller->setProperty("ITLAWDLCoexRocEnds", awdlRocEnds + awdlRoc.ends, 32);
        controller->setProperty("ITLAWDLCoexRocObserved", awdlRocObserved, 32);
        controller->setProperty("ITLAWDLCoexRocForwarded", awdlRocForwarded, 32);
        controller->setProperty("ITLAWDLCoexRocResult", uint32_t(awdlRocResult), 32);
        if (awdlRocTxEnabled) {
            controller->setProperty("ITLAWDLCoexRocTxChannel", uint32_t(awdlRocTxChannel), 32);
            controller->setProperty("ITLAWDLCoexRocTxRateMbps", awdlRocTx.rateMbps, 32);
            controller->setProperty("ITLAWDLCoexRocTxRate24Enabled", awdlRocRate24);
            controller->setProperty("ITLAWDLCoexRocTxSubmitted", awdlRocTx.submitted, 32);
            controller->setProperty("ITLAWDLCoexRocTxDataSubmitted", awdlRocTx.dataSubmitted, 32);
            controller->setProperty("ITLAWDLCoexRocTxAcked", awdlRocTx.acked, 32);
            controller->setProperty("ITLAWDLCoexRocTxDataAcked", awdlRocTx.dataAcked, 32);
            controller->setProperty("ITLAWDLCoexRocTxSubmittedPlanSlots", uint32_t(awdlRocTx.submittedPlanSlots), 32);
            controller->setProperty("ITLAWDLCoexRocTxDataSubmittedPlanSlots", uint32_t(awdlRocTx.dataSubmittedPlanSlots), 32);
            controller->setProperty("ITLAWDLCoexRocTxAckedPlanSlots", uint32_t(awdlRocTx.ackedPlanSlots), 32);
            controller->setProperty("ITLAWDLCoexRocTxFailedPlanSlots", uint32_t(awdlRocTx.failedPlanSlots), 32);
            controller->setProperty("ITLAWDLCoexRocTxLastSubmittedPlanSlot", uint32_t(awdlRocTx.lastSubmittedPlanSlot), 32);
            controller->setProperty("ITLAWDLCoexRocTxLastSubmittedChannel", uint32_t(awdlRocTx.lastSubmittedChannel), 32);
            controller->setProperty("ITLAWDLCoexRocTxLastSubmittedKind", uint32_t(awdlRocTx.lastSubmittedKind), 32);
            controller->setProperty("ITLAWDLCoexRocTxLastSubmittedExpectsAck", awdlRocTx.lastSubmittedExpectsAck);
            controller->setProperty("ITLAWDLCoexRocTxDone", awdlRocTx.done, 32);
            controller->setProperty("ITLAWDLCoexRocTxFailed", awdlRocTx.failed, 32);
            controller->setProperty("ITLAWDLCoexRocTxMissedSlots", awdlRocTx.missed, 32);
            controller->setProperty("ITLAWDLCoexRocTxMissedLateSlots", awdlRocTx.missedLate, 32);
            controller->setProperty("ITLAWDLCoexRocTxMissedNoSyncSlots", awdlRocTx.missedNoSync, 32);
            controller->setProperty("ITLAWDLCoexRocTxMissedNoStartSlots", awdlRocTx.missedNoStart, 32);
            controller->setProperty("ITLAWDLCoexRocTxMissedNoSyncGateMask", awdlRocTx.missedNoSyncGateMask, 32);
            controller->setProperty("ITLAWDLCoexRocTxMissedLatePlanSlots", uint32_t(awdlRocTx.missedLatePlanSlots), 32);
            controller->setProperty("ITLAWDLCoexRocTxMissedNoSyncPlanSlots", uint32_t(awdlRocTx.missedNoSyncPlanSlots), 32);
            controller->setProperty("ITLAWDLCoexRocTxMissedLastEarlyUS", awdlRocTx.missedLastEarlyUS, 32);
            controller->setProperty("ITLAWDLCoexRocTxMissedLastLateUS", awdlRocTx.missedLastLateUS, 32);
            controller->setProperty("ITLAWDLCoexRocTxMissedMaxLateUS", awdlRocTx.missedMaxLateUS, 32);
            controller->setProperty("ITLAWDLCoexRocTxFlushes", awdlRocTx.flushes, 32);
            controller->setProperty("ITLAWDLCoexRocTxLost", awdlRocTx.lost, 32);
            controller->setProperty("ITLAWDLCoexRocTxLastStatus", awdlRocTx.lastStatus, 32);
            controller->setProperty("ITLAWDLCoexRocTxLastRawStatus", uint32_t(awdlRocTx.lastRawStatus), 32);
            controller->setProperty("ITLAWDLCoexRocTxLastTryCount", uint32_t(awdlRocTx.lastTryCount), 32);
            controller->setProperty("ITLAWDLCoexRocTxGateMask", awdlRocTx.gateMask, 32);
            controller->setProperty("ITLAWDLCoexRocTxPlanSlot", uint32_t(awdlRocTx.planSlot), 32);
            controller->setProperty("ITLAWDLCoexRocTxPlanSlotAllowed", awdlRocTx.planSlotTxAllowed);
            controller->setProperty("ITLAWDLCoexRocTxPlanClockEpochUS", awdlRocTx.epoch, 64);
            controller->setProperty("ITLAWDLCoexRocTxLastGateMask", awdlRocTx.lastGateMask, 32);
            controller->setProperty("ITLAWDLCoexRocTxLastPlanSlot", uint32_t(awdlRocTx.lastPlanSlot), 32);
            controller->setProperty("ITLAWDLCoexRocTxLastPlanSlotAllowed", awdlRocTx.lastPlanSlotTxAllowed);
            controller->setProperty("ITLAWDLCoexRocTxLastWindowStarts", awdlRocTx.lastWindowStarts, 32);
            controller->setProperty("ITLAWDLCoexRocTxLastWindowEnds", awdlRocTx.lastWindowEnds, 32);
            controller->setProperty("ITLAWDLCoexRocTxLastWindowDwellUS", awdlRocTx.lastWindowDwellUS, 32);
            controller->setProperty("ITLAWDLCoexRocTxUnicastRetryLimit", ItlAWDL::iwmRocUnicastRetryLimit, 32);
            controller->setProperty("ITLAWDLCoexRocTxUnicastLifetimeUS", ItlAWDL::iwmRocUnicastLifetimeUS, 32);
        }
    }
    iwm_awdl_publish_rx(&com);
    if (awdlTxEnabled)
        iwm_awdl_tx_publish();
}

// Pin the active AirDrop data / ADDBA peer so foreign Apple devices in the
// neighbourhood cannot hold awdlAwSyncAddr before or during a transfer.
// Unanswered discovery probes are filtered out by callers; when a different
// peer starts a real session after the current peer station goes quiet (>=2 s),
// queue a safe command-gate peer station switch instead of locking it out.
void ItlIwm::iwm_aw_sync_pin_peer(const uint8_t *peer, uint64_t nowUS, bool force, bool bigData)
{
    if (!awdlResyncOnSwitch || !peer || awdlPeerStaSwitching)
        return;
    if (!memcmp(peer, etheranyaddr, sizeof(awdlAwSyncAddr)) || (peer[0] & 1) ||
        !memcmp(peer, com.sc_awdl_addr, sizeof(awdlAwSyncAddr)))
        return;
    if (awdlPeerStaCreated) {
        if (memcmp(peer, awdlPeerStaAddr, sizeof(awdlPeerStaAddr)) == 0) {
            awdlPeerStaLastDataUS = nowUS;
            if (bigData)
                awdlPeerStaLastBigUS = nowUS;
            awdlPeerStaSwitchPending = false;
            awdlPinCandCount = 0;
            // Defensive self-heal: keep awdlAwSyncAddr aligned with the active
            // peer station so rx.cpp matchesActivePeer cannot reject its ADDBA.
            if (memcmp(awdlAwSyncAddr, awdlPeerStaAddr, sizeof(awdlAwSyncAddr)) != 0) {
                memcpy(awdlAwSyncAddr, awdlPeerStaAddr, sizeof(awdlAwSyncAddr));
                awdlAwSyncPendingCount = 0;
                awdlAwSyncSched.reset();
                awdlAwSyncGate.resetState();
                ++awdlAwSyncReset;
                g_iwmAwStartHaveLast = false;
            }
            awdlAwSyncHeardUS = nowUS;
            awdlDataPeerPinnedUS = nowUS;
            if (awdlAwSyncSched.valid) {
                memcpy(awdlAwSyncLastDataAddr, awdlAwSyncAddr, sizeof(awdlAwSyncLastDataAddr));
                memcpy(awdlAwSyncLastDataSeq, awdlAwSyncSched.channels, sizeof(awdlAwSyncLastDataSeq));
                awdlAwSyncLastDataPresent = uint8_t(awdlAwSyncSched.presentEntries());
                awdlAwSyncLastDataValid = true;
            }
            return;
        }
        const bool oldBigActive = awdlPeerStaLastBigUS && nowUS >= awdlPeerStaLastBigUS &&
            nowUS - awdlPeerStaLastBigUS < 2000000ULL;
        const bool oldQuiet = !awdlPeerStaLastDataUS || nowUS < awdlPeerStaLastDataUS ||
            nowUS - awdlPeerStaLastDataUS >= 2000000ULL;
        // Never yank sta_id=3 while its current peer is actively transferring bulk data.
        if (oldBigActive)
            return;
        // If the old peer only sent small frames within 2 s, allow sustained bulk
        // frames from a new peer to take over sta_id=3; ignore small/force probes.
        if (!oldQuiet && !bigData)
            return;
        if (memcmp(peer, awdlPinCandAddr, sizeof(awdlPinCandAddr)) == 0)
            ++awdlPinCandCount;
        else {
            memcpy(awdlPinCandAddr, peer, sizeof(awdlPinCandAddr));
            awdlPinCandCount = 1;
        }
        if ((oldQuiet && force) || awdlPinCandCount >= (bigData ? 4U : 8U)) {
            memcpy(awdlPeerStaSwitchAddr, peer, sizeof(awdlPeerStaSwitchAddr));
            awdlPeerStaSwitchPending = true;
            awdlPinCandCount = 0;
        }
        return;
    }
    if (memcmp(peer, awdlAwSyncAddr, sizeof(awdlAwSyncAddr)) != 0) {
        const bool havePeer = memcmp(awdlAwSyncAddr, etheranyaddr, sizeof(awdlAwSyncAddr)) != 0;
        const bool recentPin = havePeer && awdlDataPeerPinnedUS &&
            nowUS >= awdlDataPeerPinnedUS && nowUS - awdlDataPeerPinnedUS < 3000000ULL;
        if (!force && recentPin) {
            if (memcmp(peer, awdlPinCandAddr, sizeof(awdlPinCandAddr)) == 0)
                ++awdlPinCandCount;
            else {
                memcpy(awdlPinCandAddr, peer, sizeof(awdlPinCandAddr));
                awdlPinCandCount = 1;
            }
            if (awdlPinCandCount < 4)
                return;
        }
        memcpy(awdlAwSyncAddr, peer, sizeof(awdlAwSyncAddr));
        awdlAwSyncPendingCount = 0;
        awdlPinCandCount = 0;
        awdlAwSyncSched.reset();
        awdlAwSyncGate.resetState();
        ++awdlAwSyncReset;
        g_iwmAwStartHaveLast = false;
        if (!awdlBaAccepted) {
            awdlBaTried = false;
            awdlBaAttempts = 0;
            awdlBaNextTryUS = 0;
        }
    } else {
        awdlPinCandCount = 0;
    }
    awdlAwSyncHeardUS = nowUS;
    awdlDataPeerPinnedUS = nowUS;
    if (awdlAwSyncSched.valid) {
        memcpy(awdlAwSyncLastDataAddr, awdlAwSyncAddr, sizeof(awdlAwSyncLastDataAddr));
        memcpy(awdlAwSyncLastDataSeq, awdlAwSyncSched.channels, sizeof(awdlAwSyncLastDataSeq));
        awdlAwSyncLastDataPresent = uint8_t(awdlAwSyncSched.presentEntries());
        awdlAwSyncLastDataValid = true;
    }
}

// M1: learn the peer's own availability windows from its sync frames. The
// listener has no timeline of its own today, so transmissions are blind; this
// feeds the shared PeerSchedule from the same parser iwx uses.
void ItlIwm::iwm_aw_sync_note(const uint8_t *frame, size_t length, unsigned channel, uint64_t nowUS)
{
    if (!awdlAwSyncEnabled || !frame || length < 24)
        return;
    ItlAWDL::PeerSyncInfo info = {};
    const bool sync = ItlAWDL::peerSyncFromAction(frame, length, &info);
    const uint8_t *source = frame + 10; // addr2: the station that sent this frame
    if (!sync) {
        // Data from the known peer still says which entries it is awake in; that
        // is what calibrates the offset instead of trusting entry 0.
        if (memcmp(source, awdlAwSyncAddr, sizeof(awdlAwSyncAddr)) == 0)
            awdlAwSyncSched.notePeerFrame(nowUS, uint8_t(channel));
        return;
    }
    if (memcmp(source, awdlAwSyncAddr, sizeof(awdlAwSyncAddr)) != 0) {
        // -itlawdlresync: several AWDL devices in the neighbourhood flip this
        // source several times a second (AwSyncResets, matching sequences with
        // foreign channels). Every flip reset the schedule and replaced the
        // peer's availability windows with another device's (2-4 entries on our
        // channel), pausing TX and sending ADDBA requests to the wrong peer.
        // Keep the known peer: ignore foreign sources while a live peer station
        // or active data peer is pinned, or until 8 s of silence / 8 consecutive
        // frames from the same new source.
        const bool havePeer = memcmp(awdlAwSyncAddr, etheranyaddr, sizeof(awdlAwSyncAddr)) != 0;
        const bool staPinned = awdlPeerStaCreated &&
            memcmp(awdlPeerStaAddr, awdlAwSyncAddr, sizeof(awdlPeerStaAddr)) == 0;
        const bool dataPinned = awdlDataPeerPinnedUS && nowUS >= awdlDataPeerPinnedUS &&
            nowUS - awdlDataPeerPinnedUS < 10000000ULL;
        const bool peerQuiet = !awdlAwSyncHeardUS || nowUS < awdlAwSyncHeardUS ||
            nowUS - awdlAwSyncHeardUS > 8000000ULL;
        if (awdlResyncOnSwitch && havePeer) {
            if (staPinned || dataPinned || awdlPeerStaSwitching) {
                ++awdlAwSyncIgnored;
                return;
            }
            if (!peerQuiet) {
                if (memcmp(source, awdlAwSyncPendingAddr, sizeof(awdlAwSyncPendingAddr)) == 0)
                    ++awdlAwSyncPendingCount;
                else {
                    memcpy(awdlAwSyncPendingAddr, source, sizeof(awdlAwSyncPendingAddr));
                    awdlAwSyncPendingCount = 1;
                }
                if (awdlAwSyncPendingCount < 8) {
                    ++awdlAwSyncIgnored;
                    return;
                }
            }
        }
        memcpy(awdlAwSyncAddr, source, sizeof(awdlAwSyncAddr));
        awdlAwSyncPendingCount = 0;
        awdlAwSyncSched.reset();
        awdlAwSyncGate.resetState();
        ++awdlAwSyncReset;
        // D7: the EAW counter restarts at 0 after a reset; drop the old dedup state
        // so the first boundary of the new anchor posts immediately.
        g_iwmAwStartHaveLast = false;
    } else {
        awdlAwSyncPendingCount = 0;
    }
    awdlAwSyncSched.note(info, nowUS, uint8_t(channel));
    awdlAwSyncSched.notePeerFrame(nowUS, uint8_t(channel));
    awdlAwSyncHeardUS = nowUS;
    if (awdlDataPeerPinnedUS && nowUS >= awdlDataPeerPinnedUS &&
        nowUS - awdlDataPeerPinnedUS < 10000000ULL) {
        memcpy(awdlAwSyncLastDataAddr, awdlAwSyncAddr, sizeof(awdlAwSyncLastDataAddr));
        memcpy(awdlAwSyncLastDataSeq, awdlAwSyncSched.channels, sizeof(awdlAwSyncLastDataSeq));
        awdlAwSyncLastDataPresent = uint8_t(awdlAwSyncSched.presentEntries());
        awdlAwSyncLastDataValid = true;
    }
}

// Returns true when the caller should hold the frame: the peer is known, its
// schedule is fresh, and we are outside its window. Anything unknown lets the
// frame go out exactly as it does today, so this can never be worse than blind.
bool ItlIwm::iwm_aw_sync_wait(uint64_t nowUS, uint64_t *waitUS, bool dozing, bool allowAwayPause,
                              uint64_t maxAwayWaitUS)
{
    if (!awdlAwSyncEnabled || !waitUS)
        return false;
    const bool held = awdlAwSyncGate.shouldWait(awdlAwSyncSched, nowUS, waitUS,
        dozing, allowAwayPause, maxAwayWaitUS);
    awdlAwSyncDefer = awdlAwSyncGate.defer;
    awdlAwSyncLate = awdlAwSyncGate.late;
    return held;
}

void ItlIwm::iwm_aw_sync_publish()
{
    auto *controller = getController();
    const uint64_t now = awdlAwSyncHeardUS ? iwm_awdl_now_us() : 0;
    controller->setProperty("ITLAWDLIwmAwSyncEnabled", awdlAwSyncEnabled);
    controller->setProperty("ITLAWDLIwmAwSyncKnown", awdlAwSyncSched.known());
    controller->setProperty("ITLAWDLIwmAwSyncAwUS", uint64_t(awdlAwSyncSched.awUS()), 64);
    controller->setProperty("ITLAWDLIwmAwSyncEntryOffset", uint32_t(awdlAwSyncSched.entryOffset()), 32);
    controller->setProperty("ITLAWDLIwmAwSyncPresent", uint32_t(awdlAwSyncSched.presentEntries()), 32);
    char sequence[64] = {};
    size_t used = 0;
    for (unsigned k = 0; k < 16 && used + 4 < sizeof(sequence); ++k)
        used += size_t(snprintf(sequence + used, sizeof(sequence) - used, k ? " %u" : "%u",
                                unsigned(awdlAwSyncSched.channels[k])));
    controller->setProperty("ITLAWDLIwmAwSyncSeq", sequence);
    controller->setProperty("ITLAWDLIwmAwSyncStaleUS",
        uint32_t(now > awdlAwSyncHeardUS ? now - awdlAwSyncHeardUS : 0), 32);
    controller->setProperty("ITLAWDLIwmAwSyncSent", awdlAwSyncSent, 32);
    controller->setProperty("ITLAWDLIwmAwSyncDefer", awdlAwSyncDefer, 32);
    controller->setProperty("ITLAWDLIwmAwSyncUnknown", awdlAwSyncUnknown, 32);
    controller->setProperty("ITLAWDLIwmAwSyncLate", awdlAwSyncLate, 32);
    controller->setProperty("ITLAWDLIwmAwSyncAwayPauses", awdlAwSyncGate.awayPauses, 32);
    controller->setProperty("ITLAWDLIwmAwSyncAwayDefer", awdlAwSyncGate.awayDefer, 32);
    controller->setProperty("ITLAWDLIwmAwSyncAwayForced", awdlAwSyncGate.awayForced, 32);
    controller->setProperty("ITLAWDLIwmAwSyncBulkActive", awdlAwSyncGate.bulk.active);
    controller->setProperty("ITLAWDLIwmAwSyncBulkChanges", awdlAwSyncGate.bulk.changes, 32);
    controller->setProperty("ITLAWDLIwmAwSyncResets", awdlAwSyncReset, 32);
    controller->setProperty("ITLAWDLIwmAwSyncIgnored", awdlAwSyncIgnored, 32);
    controller->setProperty("ITLAWDLIwmAwSyncPendingCnt", awdlAwSyncPendingCount, 32);
    char syncPeer[20] = {};
    snprintf(syncPeer, sizeof(syncPeer), "%02x:%02x:%02x:%02x:%02x:%02x",
        awdlAwSyncAddr[0], awdlAwSyncAddr[1], awdlAwSyncAddr[2],
        awdlAwSyncAddr[3], awdlAwSyncAddr[4], awdlAwSyncAddr[5]);
    controller->setProperty("ITLAWDLIwmAwSyncPeer", syncPeer);
    if (awdlAwSyncLastDataValid) {
        char lastDataPeer[20] = {};
        snprintf(lastDataPeer, sizeof(lastDataPeer), "%02x:%02x:%02x:%02x:%02x:%02x",
            awdlAwSyncLastDataAddr[0], awdlAwSyncLastDataAddr[1], awdlAwSyncLastDataAddr[2],
            awdlAwSyncLastDataAddr[3], awdlAwSyncLastDataAddr[4], awdlAwSyncLastDataAddr[5]);
        char lastDataSeq[64] = {};
        size_t lastUsed = 0;
        for (unsigned k = 0; k < 16 && lastUsed + 4 < sizeof(lastDataSeq); ++k)
            lastUsed += size_t(snprintf(lastDataSeq + lastUsed, sizeof(lastDataSeq) - lastUsed,
                                        k ? " %u" : "%u", unsigned(awdlAwSyncLastDataSeq[k])));
        controller->setProperty("ITLAWDLIwmAwSyncLastDataPeer", lastDataPeer);
        controller->setProperty("ITLAWDLIwmAwSyncLastDataSeq", lastDataSeq);
        controller->setProperty("ITLAWDLIwmAwSyncLastDataPresent", uint32_t(awdlAwSyncLastDataPresent), 32);
    } else {
        controller->setProperty("ITLAWDLIwmAwSyncLastDataPeer", "none");
        controller->setProperty("ITLAWDLIwmAwSyncLastDataSeq", "none");
        controller->setProperty("ITLAWDLIwmAwSyncLastDataPresent", uint32_t(0), 32);
    }
}

void ItlIwm::iwm_awdl_timeout(void *arg)
{
    auto *that = static_cast<ItlIwm *>(arg);
    if (!that->dmaDetaching && !that->awdlBlocked && !(that->com.sc_flags & IWM_FLAG_SHUTDOWN))
        task_add(that->com.sc_nswq, &that->awdlTask);
}

void ItlIwm::iwm_awdl_task(void *arg)
{
    auto *that = static_cast<ItlIwm *>(arg);
    that->getMainCommandGate()->runAction(
        [](OSObject *, void *owner, void *, void *, void *) -> IOReturn {
            static_cast<ItlIwm *>(owner)->iwm_awdl_tick();
            return kIOReturnSuccess;
        }, that);
}

void ItlIwm::iwm_awdl_arm(unsigned milliseconds)
{
    if (!awdlEnabled)
        return;
    getMainCommandGate()->runAction(
        [](OSObject *, void *owner, void *delay, void *, void *) -> IOReturn {
            auto *that = static_cast<ItlIwm *>(owner);
            if (that->awdlTimer && !that->dmaDetaching && !that->awdlBlocked &&
                !(that->com.sc_flags & IWM_FLAG_SHUTDOWN))
                timeout_add_msec(&that->awdlTimer, *static_cast<unsigned *>(delay));
            return kIOReturnSuccess;
        }, this, &milliseconds);
}

unsigned ItlIwm::iwm_awdl_associated_channel()
{
    auto *ic = &com.sc_ic;
    const auto *bss = reinterpret_cast<const iwm_node *>(ic->ic_bss);
    if (dmaDetaching || (com.sc_flags & (IWM_FLAG_SHUTDOWN | IWM_FLAG_HW_ERR | IWM_FLAG_RFKILL)) ||
        (IC2IFP(ic)->if_flags & (IFF_UP | IFF_RUNNING)) != (IFF_UP | IFF_RUNNING) ||
        ic->ic_state != IEEE80211_S_RUN || com.ns_nstate != IEEE80211_S_RUN ||
        ic->ic_opmode != IEEE80211_M_STA || !(com.sc_flags & IWM_FLAG_BINDING_ACTIVE) ||
        !(com.sc_flags & IWM_FLAG_STA_ACTIVE) ||
        !bss || !bss->in_ni.ni_associd || ((ic->ic_flags & IEEE80211_F_RSNON) && !bss->in_ni.ni_port_valid) ||
        bss->in_phyctxt != &com.sc_phyctxt[0] || !bss->in_phyctxt->channel ||
        !bss->in_ni.ni_chan || bss->in_ni.ni_chan == IEEE80211_CHAN_ANYC)
        return 0;

    const unsigned station = ieee80211_chan2ieee(ic, bss->in_ni.ni_chan);
    const unsigned phy = ieee80211_chan2ieee(ic, bss->in_phyctxt->channel);
    return station < nitems(com.sc_awdl_nvm_flags) && station == phy ? station : 0;
}

// -itlawdlunassoc: the channel the AWDL listener uses when no network is joined.
// macOS's own 16-entry AWDL sequence is preferred (it already names 149 or 44
// where the country allows it); a short fixed list is the fallback.
unsigned ItlIwm::iwm_awdl_standalone_channel()
{
    if (!awdlStandaloneEnabled || dmaDetaching ||
        (com.sc_flags & (IWM_FLAG_SHUTDOWN | IWM_FLAG_HW_ERR | IWM_FLAG_RFKILL)))
        return 0;
    auto *ic = &com.sc_ic;
    // No link means no IFF_RUNNING; the interface being UP with the radio
    // initialised is enough for the standalone listener (that is its whole point).
    if (!(IC2IFP(ic)->if_flags & IFF_UP) || ic->ic_opmode != IEEE80211_M_STA)
        return 0;
    // A join in progress owns phyctxt[0]; only stand alone while no link is up.
    if (ic->ic_state == IEEE80211_S_AUTH || ic->ic_state == IEEE80211_S_ASSOC ||
        ic->ic_state == IEEE80211_S_RUN)
        return 0;
    auto permitted = [this](unsigned ch) {
        return ch && ch < nitems(com.sc_awdl_nvm_flags) && iwm_awdl_channel_permitted(ch);
    };
    // Fixed preference: pinning one channel is what makes the listener predictable
    // for the peer's 149 slots (the associated path is pinned to the AP channel the
    // same way). 149 first where the country allows it, then 44, then 2.4 GHz.
    static const unsigned candidates[] = {149, 44, 6, 1, 11, 36, 40, 48, 153, 157, 161, 165};
    for (unsigned i = 0; i < nitems(candidates); ++i)
        if (permitted(candidates[i])) {
            awdlStandaloneChannel = candidates[i];
            return candidates[i];
        }
    awdlStandaloneChannel = 0;
    return 0;
}

bool ItlIwm::iwm_awdl_channel_permitted(unsigned channel)
{
    const auto &ic = com.sc_ic;
    if (!channel || channel >= nitems(com.sc_awdl_nvm_flags) || !isset(ic.ic_chan_active, channel))
        return false;
    const auto flags = com.sc_awdl_nvm_flags[channel];
    const auto hostFlags = ic.ic_channels[channel].ic_flags;
    return ItlIwmAWDL::channelPermitted(
        channel, iwm_awdl_associated_channel(), (flags & IWM_NVM_CHANNEL_VALID) != 0,
        (flags & IWM_NVM_CHANNEL_ACTIVE) != 0, (flags & IWM_NVM_CHANNEL_RADAR) != 0,
        true, (hostFlags & IEEE80211_CHAN_PASSIVE) != 0,
        (hostFlags & IEEE80211_CHAN_NOADHOC) != 0);
}

bool ItlIwm::iwm_awdl_channel_listen_permitted(unsigned channel)
{
    const auto &ic = com.sc_ic;
    if (!channel || channel >= nitems(com.sc_awdl_nvm_flags) || !isset(ic.ic_chan_active, channel))
        return false;
    const auto nvmFlags = com.sc_awdl_nvm_flags[channel];
    const auto hostFlags = ic.ic_channels[channel].ic_flags;
    return ic.ic_channels[channel].ic_freq && (nvmFlags & IWM_NVM_CHANNEL_VALID) &&
        !(nvmFlags & (IWM_NVM_CHANNEL_RADAR | IWM_NVM_CHANNEL_DFS)) &&
        !(hostFlags & IEEE80211_CHAN_DFS);
}

unsigned ItlIwm::iwm_awdl_multi_channel(unsigned associated, uint8_t *wantWidth)
{
    if (wantWidth)
        *wantWidth = IWM_PHY_VHT_CHANNEL_MODE20;
    if (!awdlMultiEnabled || awdlRocEnabled || !associated)
        return 0;
    if (!isset(com.sc_enabled_capa, IWM_UCODE_TLV_CAPA_DYNAMIC_QUOTA)) {
        awdlMultiState = "no-dynamic-quota";
        return 0;
    }
    if (awdlMultiPhyUncertainGen == com.sc_generation) {
        awdlMultiState = "phy-uncertain";
        return 0;
    }
    if (awdlMultiBindFailedGen == com.sc_generation) {
        awdlMultiState = "bind-failed";
        return 0;
    }
    static const unsigned candidates[] = {149, 44, 6};
    unsigned picked = 0;
    for (unsigned i = 0; i < nitems(candidates); ++i) {
        const unsigned ch = candidates[i];
        if (ch < nitems(com.sc_awdl_nvm_flags) && iwm_awdl_channel_permitted(ch)) {
            picked = ch;
            break;
        }
    }
    if (!picked) {
        awdlMultiState = "fallback-same";
        return 0;
    }
    if (picked == associated) {
        // Station is already on the preferred AWDL social channel: share its PHY.
        awdlMultiState = "same-as-station";
        return 0;
    }
    if (wantWidth) {
        const bool stationIs160 = com.sc_ic.ic_bss != nullptr &&
            com.sc_ic.ic_bss->ni_chw == IEEE80211_CHAN_WIDTH_160;
        const bool use80 = ItlIwmAWDL::multiPickWidth80(
            picked, associated, stationIs160,
            awdlVht80 && awdlMimo2x2, awdlMultiForce20,
            awdlMultiWide80FailedGen == com.sc_generation);
        *wantWidth = use80 ? IWM_PHY_VHT_CHANNEL_MODE80 : IWM_PHY_VHT_CHANNEL_MODE20;
    }
    return picked;
}

bool ItlIwm::iwm_awdl_multi_phy_setup(unsigned channel, uint8_t wantWidth)
{
    if (!channel || channel >= nitems(com.sc_ic.ic_channels))
        return false;
    struct ieee80211_channel *target = &com.sc_ic.ic_channels[channel];
    if (!target->ic_freq)
        return false;
    struct iwm_phy_ctxt *phy = &com.sc_phyctxt[kIwmAwdlMultiPhyId];
    struct ieee80211_channel *before = phy->channel;
    const int gen = com.sc_generation;
    const uint8_t chains = awdlMimo2x2 ? 2 : 1;

    uint8_t width = wantWidth;
    awdlMultiPhyWidth = int(width);
    int err = iwm_phy_ctxt_update(&com, phy, target, chains, chains, 0);
    awdlMultiPhyWidth = -1;
    awdlMultiPhyResult = err;
    if (err && width == IWM_PHY_VHT_CHANNEL_MODE80 &&
        gen == com.sc_generation && !awdlBlocked && !dmaDetaching) {
        awdlMultiWide80FailedGen = gen;
        width = IWM_PHY_VHT_CHANNEL_MODE20;
        awdlMultiPhyWidth = int(width);
        err = iwm_phy_ctxt_update(&com, phy, target, chains, chains, 0);
        awdlMultiPhyWidth = -1;
        awdlMultiPhyResult = err;
    }
    if (gen != com.sc_generation)
        return false;
    if (err) {
        phy->channel = before;
        awdlMultiPhyUncertainGen = gen;
        awdlMultiState = "phy-uncertain";
        ++awdlMultiFallbacks;
        return false;
    }
    awdlMultiWidth = (width == IWM_PHY_VHT_CHANNEL_MODE80) ? 80 : 20;
    return true;
}

unsigned ItlIwm::iwm_awdl_station_channel()
{
    const unsigned station = iwm_awdl_associated_channel();
    if (station) {
        if (awdlMultiEnabled && !awdlRocEnabled) {
            const unsigned multi = iwm_awdl_multi_channel(station, nullptr);
            if (multi)
                return multi;
        }
        const bool permitted = iwm_awdl_channel_permitted(station);
        return ItlIwmAWDL::sharedChannel(station, station, permitted) ? station : 0;
    }
    return iwm_awdl_standalone_channel();
}

unsigned ItlIwm::iwm_awdl_rx_channel()
{
    if (awdlRocEnabled && !awdlRocBlocked && awdlRoc.phase == ItlIwmAWDL::RocWindow::Running &&
        awdlRocHome && iwm_awdl_associated_channel() == awdlRocHome &&
        !(com.sc_flags & (IWM_FLAG_SCANNING | IWM_FLAG_BGSCAN)) &&
        iwm_awdl_now_us() < awdlRocDeadline)
        return awdlRocChannel;
    if (iwm_awdl_active(&com))
        return com.sc_awdl_channel;
    return 0;
}

void ItlIwm::iwm_awdl_roc_notify(const struct iwm_time_event_notif &event)
{
    if (!awdlRocEnabled || awdlRocBlocked || le32toh(event.id_and_color) != ItlIwmAWDL::rocAuxMac)
        return;
    awdlRoc.notify({le32toh(event.unique_id), le32toh(event.action), le32toh(event.status),
                    le32toh(event.timestamp)});
    if (awdlRocTxEnabled && (awdlRoc.phase == ItlIwmAWDL::RocWindow::Done ||
        awdlRoc.phase == ItlIwmAWDL::RocWindow::Running)) {
        getMainCommandGate()->commandWakeup(&awdlRoc);
        iwm_awdl_arm(1);
    }
}

bool ItlIwm::iwm_awdl_roc_gp2(uint32_t &gp2)
{
    if (!iwm_nic_lock(&com))
        return false;
    // 9000 uses the peripheral system clock rather than CSR_GP2.
    gp2 = iwm_read_prph(&com, IWM_DEVICE_SYSTEM_TIME_REG);
    iwm_nic_unlock(&com);
    return gp2 != UINT32_MAX;
}

bool ItlIwm::iwm_awdl_roc_may_tx(uint32_t lifetime)
{
    using namespace ItlIwmAWDL;
    const uint64_t now = iwm_awdl_now_us();
    RocTxPreflight preflight{};
    preflight.enabled = awdlRocTxEnabled && !awdlRocBlocked;
    preflight.running = awdlRoc.phase == RocWindow::Running;
    preflight.channelMatches = awdlRocTxChannel && awdlRocTxChannel == awdlRocChannel;
    preflight.channelMapKnown = awdlRocMapKnown;
    preflight.planSlotAllowed = awdlRocTx.planSlotTxAllowed;
    preflight.homeMatches = awdlRocHome && awdlRocHome == iwm_awdl_associated_channel();
    preflight.quiet = !awdlRocTx.scans && !awdlRocTx.draining &&
        !(com.sc_flags & (IWM_FLAG_SCANNING | IWM_FLAG_BGSCAN | IWM_FLAG_TE_ACTIVE));
    preflight.testWindowOpen = rocTxWindowOpen(now, awdlRocTx.stopAt);
    preflight.slotDue = now >= awdlRocTx.slot;
    preflight.scanGuardClear = now >= awdlRocTx.scanGuard;
    const uint32_t gates = rocTxPreflightGateMask(preflight);
    if (gates) {
        awdlRocTx.gateMask |= gates;
        return false;
    }
    if (!rocTxAligned(awdlRocTx.sampleUS, awdlRocTx.requestGp2, awdlRoc.startGp2, awdlRocTx.slot)) {
        awdlRocTx.gateMask |= rocTxGateStartAlignment;
        return false;
    }
    uint32_t gp2;
    if (!iwm_awdl_roc_gp2(gp2)) {
        awdlRocTx.gateMask |= rocTxGateClockRead;
        return false;
    }
    if (!rocTxCanPost(iwm_awdl_now_us(), awdlRocTx.slot, gp2, awdlRoc.startGp2, lifetime)) {
        awdlRocTx.gateMask |= rocTxGateDwell;
        return false;
    }
    return true;
}

void ItlIwm::iwm_awdl_roc_tx_stop()
{
    awdlRocTx.planSlot = 15;
    awdlRocTx.epoch = awdlRocTx.slot = 0;
    awdlRocTx.planInitialized = false;
    awdlRocMapKnown = false;
    awdlRocTxChannel = 0;
    awdlRocTxFirst = awdlRocTxSecond = 0;
    awdlRocTx.planSlotTxAllowed = false;
    awdlRocRxPeers = {};
}

int ItlIwm::iwm_awdl_roc_drain()
{
    if (!awdlRocTx.owned)
        return 0;
    const unsigned epoch = awdlEpoch;
    uint64_t deadline;
    clock_interval_to_deadline(150, kMillisecondScale, &deadline);
    if (awdlRocTx.draining) {
        while (epoch == awdlEpoch && awdlRocTx.owned && awdlRocTx.draining) {
            if (getMainCommandGate()->commandSleep(&awdlRocTx, deadline, THREAD_UNINT) != THREAD_AWAKENED)
                break;
        }
        return epoch != awdlEpoch ? ECANCELED : awdlRocTx.owned ? EBUSY : 0;
    }
    awdlRocTx.draining = true;
    ++awdlRocTx.flushes;
    int error = iwm_flush_tx_path(&com, 1U << IWM_DQA_AUX_QUEUE);
    clock_interval_to_deadline(150, kMillisecondScale, &deadline);
    while (!error && epoch == awdlEpoch && awdlRocTx.owned) {
        if (getMainCommandGate()->commandSleep(&awdlRocTx, deadline, THREAD_UNINT) != THREAD_AWAKENED)
            error = ETIMEDOUT;
    }
    if (epoch != awdlEpoch)
        return ECANCELED;
    awdlRocTx.draining = false;
    getMainCommandGate()->commandWakeup(&awdlRocTx);
    if (error && awdlRocTx.owned) {
        // A flush reply does not return DMA ownership. Only TX completion or
        // the normal hardware reset can release the buffer.
        ++awdlRocTx.lost;
        awdlRocBlocked = true;
        awdlRocResult = error;
        awdlRocStage = "tx-drain-failed-disabled";
        if (!(com.sc_flags & IWM_FLAG_SHUTDOWN))
            task_add(systq, &com.init_task);
        return error;
    }
    return 0;
}

int ItlIwm::iwm_awdl_roc_scan_barrier()
{
    using namespace ItlIwmAWDL;
    awdlRocHome = 0;
    ++awdlRocRevision;
    const unsigned epoch = awdlEpoch;
    uint64_t deadline;
    clock_interval_to_deadline(250, kMillisecondScale, &deadline);
    while (!awdlRocBlocked && awdlRoc.phase != RocWindow::Idle && awdlRoc.phase != RocWindow::Done) {
        const int result = getMainCommandGate()->commandSleep(&awdlRoc, deadline, THREAD_UNINT);
        if (epoch != awdlEpoch || dmaDetaching || (com.sc_flags & IWM_FLAG_SHUTDOWN))
            return ECANCELED;
        if (result != THREAD_AWAKENED) {
            awdlRocBlocked = true;
            awdlRocResult = ETIMEDOUT;
            awdlRocStage = "scan-window-timeout-disabled";
        }
    }
    return iwm_awdl_roc_drain();
}

void ItlIwm::iwm_awdl_roc_tick(unsigned home, const uint8_t *address, uint64_t now)
{
    using namespace ItlIwmAWDL;
    if (!awdlRocEnabled || awdlRocBlocked)
        return;
    if (awdlRoc.phase == RocWindow::Done) {
        if (awdlRocTxEnabled && iwm_awdl_roc_drain())
            return;
        awdlRocStarts += awdlRoc.starts;
        awdlRocEnds += awdlRoc.ends;
        const uint32_t dwell = awdlRoc.dwellUS;
        if (dwell && dwell <= rocNotifyTimeoutUS) {
            if (!awdlRocDwellMin || dwell < awdlRocDwellMin)
                awdlRocDwellMin = dwell;
            if (dwell > awdlRocDwellMax)
                awdlRocDwellMax = dwell;
        }
        if (awdlRocTxEnabled && !awdlRocTx.syncSubmitted && awdlRocTx.planSlotTxAllowed) {
            ++awdlRocTx.missed;
            ++awdlRocTx.missedNoSync;
            awdlRocTx.missedNoSyncPlanSlots |= rocTxPlanSlotBit(awdlRocTx.planSlot);
            awdlRocTx.missedNoSyncGateMask |= awdlRocTx.gateMask;
            awdlRocTx.gateMask |= rocTxGateWindowNoSync;
            if (!awdlRoc.starts) {
                ++awdlRocTx.missedNoStart;
                awdlRocTx.gateMask |= rocTxGateNoStartEvent;
            }
        }
        awdlRocTx.lastGateMask = awdlRocTx.gateMask;
        awdlRocTx.lastPlanSlot = awdlRocTx.planSlot;
        awdlRocTx.lastPlanSlotTxAllowed = awdlRocTx.planSlotTxAllowed;
        awdlRocTx.lastWindowStarts = awdlRoc.starts;
        awdlRocTx.lastWindowEnds = awdlRoc.ends;
        awdlRocTx.lastWindowDwellUS = awdlRoc.dwellUS;
        awdlRoc = {};
        awdlRocHome = 0;
        awdlRocStage = "window-finished";
    }
    if (awdlRoc.phase != RocWindow::Idle) {
        if (awdlRoc.phase == RocWindow::Uncertain || now >= awdlRocDeadline) {
            if (awdlRocTxEnabled && !awdlRocTx.syncSubmitted && awdlRocTx.planSlotTxAllowed) {
                awdlRocTx.gateMask |= rocTxGateWindowNoSync;
                if (!awdlRoc.starts)
                    awdlRocTx.gateMask |= rocTxGateNoStartEvent;
            }
            awdlRocTx.lastGateMask = awdlRocTx.gateMask;
            awdlRocTx.lastPlanSlot = awdlRocTx.planSlot;
            awdlRocTx.lastPlanSlotTxAllowed = awdlRocTx.planSlotTxAllowed;
            awdlRocTx.lastWindowStarts = awdlRoc.starts;
            awdlRocTx.lastWindowEnds = awdlRoc.ends;
            awdlRocTx.lastWindowDwellUS = awdlRoc.dwellUS;
            awdlRocBlocked = true;
            awdlRocStage = "window-unconfirmed-disabled";
            if (!awdlRocResult)
                awdlRocResult = ETIMEDOUT;
            if (awdlRocTxEnabled)
                iwm_awdl_roc_drain();
        } else if (awdlRocTxEnabled && awdlRoc.phase == RocWindow::Running) {
            const bool homeMatches = home && home == awdlRocHome;
            const bool addressMatches = address &&
                !memcmp(com.sc_awdl_addr, address, IEEE80211_ADDR_LEN);
            if (address && homeMatches && addressMatches)
                iwm_awdl_roc_tx_tick(now);
            else {
                awdlRocTx.gateMask |= rocTxContextGateMask(
                    {address != nullptr, homeMatches, addressMatches});
                awdlRocHome = 0;
            }
        }
        return;
    }
    if ((!awdlRocTxEnabled && awdlRocVisits >= rocMaxVisits) ||
        rocTxWindowExpired(now, awdlRocTx.stopAt)) {
        awdlRocStage = "probe-complete";
        if (awdlRocTxEnabled)
            iwm_awdl_roc_tx_stop();
        return;
    }
    if (!home || !address) {
        awdlRocReadyAt = 0;
        return;
    }
    if (!awdlRocReadyAt)
        awdlRocReadyAt = now + settleUS;
    if (now < awdlRocReadyAt || now < awdlRocNext || (awdlBound && !awdlRocPlanEnabled) || awdlBusy ||
        (awdlRocTxEnabled && (awdlRocTx.scans || awdlRocTx.owned || now < awdlRocTx.scanGuard)) ||
        (com.sc_flags & (IWM_FLAG_SCANNING | IWM_FLAG_BGSCAN | IWM_FLAG_TE_ACTIVE)))
        return;
    const auto *node = com.sc_ic.ic_bss;
    const unsigned duration = awdlRocTxEnabled
        ? (rocTxDtim(node->ni_intval, node->ni_dtimperiod) ? rocTxDurationTU : 0)
        : rocDurationTU(node->ni_intval, node->ni_dtimperiod);
    if (!duration) {
        awdlRocStage = "waiting-for-dtim";
        awdlRocNext = now + rocRestUS;
        return;
    }
    const unsigned epoch = awdlEpoch;
    const unsigned revision = awdlRocRevision;
    if (!awdlRocMapKnown) {
        RocMccProfile profile;
        // Linux iwlwifi mvm's read of the current domain. Do not set a country.
        const int error = iwm_send_update_mcc_cmd(&com, "ZZ", &profile);
        if (epoch != awdlEpoch || revision != awdlRocRevision || iwm_awdl_associated_channel() != home ||
            node != com.sc_ic.ic_bss ||
            (com.sc_flags & (IWM_FLAG_SCANNING | IWM_FLAG_BGSCAN | IWM_FLAG_TE_ACTIVE)))
            return;
        if (error) {
            awdlRocResult = error;
            awdlRocStage = "firmware-channel-map-unavailable";
            awdlRocNext = UINT64_MAX; // Retry after a firmware country notice or association.
            return;
        }
        awdlRocMcc = profile;
        awdlRocMapKnown = true;
    }
    awdlRocHostMask = 0;
    awdlRocHostListenMask = 0;
    for (unsigned i = 0; i < nitems(socialChannels); ++i) {
        if (iwm_awdl_channel_permitted(socialChannels[i]))
            awdlRocHostMask |= 1U << i;
        if (iwm_awdl_channel_listen_permitted(socialChannels[i]))
            awdlRocHostListenMask |= 1U << i;
    }
    const uint8_t txMask = awdlRocMcc.mask & awdlRocHostMask;
    awdlRocListenMask = awdlRocMcc.listenMask & awdlRocHostListenMask;
    const uint8_t usableMask = awdlRocPlanEnabled && !awdlRocTxEnabled ? awdlRocListenMask : txMask;
    awdlRocMask = usableMask;
    uint8_t requestedPlan[16] = {};
    uint32_t planVersion = 0;
    awdlRocPlanReady = awdlRocPlanEnabled && itlAWDLIwmChannelPlan(requestedPlan, &planVersion);
    if (awdlRocPlanEnabled && !awdlRocPlanReady) {
        // In plan mode, never roam or transmit on a guessed channel.
        // Keep Wi-Fi associated and retry until macOS supplies a stable plan.
        awdlRocStage = "waiting-for-channel-plan";
        awdlRocNext = now + rocRestUS;
        return;
    }
    ItlIwmAWDL::RocChannelPlan channelPlan;
    if (awdlRocPlanEnabled && awdlRocPlanReady) {
        channelPlan = rocChannelPlan(requestedPlan, nitems(requestedPlan), home, usableMask,
                                     awdlRocTxEnabled ? 0 : awdlRocVisits);
        awdlRocPlanVersion = planVersion;
    } else {
        awdlRocPlanVersion = 0;
        channelPlan.first = rocNextChannel(home, awdlRocTxEnabled ? 0 : awdlRocVisits, usableMask);
    }
    ItlIwmAWDL::RocSyncPlan syncPlan{};
    if (awdlRocPlanEnabled && awdlRocPlanReady && awdlRocTxEnabled)
        syncPlan = rocSyncPlan(requestedPlan, nitems(requestedPlan), home, txMask, awdlRocListenMask);
    awdlRocPlanRequestedMask = channelPlan.requestedMask;
    awdlRocPlanFirst = channelPlan.first;
    awdlRocPlanSecond = channelPlan.second;
    uint8_t channel = awdlRocPlanEnabled && !awdlRocTxEnabled
        ? rocChannelForCycle(channelPlan, awdlRocVisits) : channelPlan.first;
    if (!channel) {
        awdlRocResult = 0;
        awdlRocStage = awdlRocPlanEnabled && !awdlRocTxEnabled
            ? "no-permitted-plan-channel" : "no-permitted-awdl-channel";
        awdlRocNext = UINT64_MAX;
        return;
    }
    uint8_t current[IEEE80211_ADDR_LEN] = {};
    if (!itlAWDLIwmAddress(getController(), current) || memcmp(current, address, sizeof(current)))
        return;
    uint32_t gp2;
    if (!iwm_awdl_roc_gp2(gp2)) {
        awdlRocNext = now + rocRestUS;
        return;
    }
    const uint64_t sample = iwm_awdl_now_us();
    if (awdlRocTxEnabled) {
        const uint8_t txFirst = channelPlan.first;
        const uint8_t txSecond = awdlRocPlanEnabled ? channelPlan.second : 0;
        const bool planChanged = txFirst != awdlRocTxFirst || txSecond != awdlRocTxSecond ||
            (awdlRocPlanEnabled && (memcmp(syncPlan.channels, awdlRocTxPlan, sizeof(awdlRocTxPlan)) ||
                                    syncPlan.txSlots != awdlRocTxPlanSlots));
        if (!awdlRocTx.planInitialized || planChanged ||
            memcmp(com.sc_awdl_addr, current, sizeof(current))) {
            awdlRocRxPeers = {};
            awdlRocTxFirst = txFirst;
            awdlRocTxSecond = txSecond;
            if (awdlRocPlanEnabled) {
                memcpy(awdlRocTxPlan, syncPlan.channels, sizeof(awdlRocTxPlan));
                awdlRocTxPlanSlots = syncPlan.txSlots;
            }
            awdlRocTxChannel = txFirst;
            IEEE80211_ADDR_COPY(com.sc_awdl_addr, current);
            // The macOS native sequence is indexed from its uptime AWDL clock
            // epoch (zero). Reuse that clock for both the advertised sync
            // frame and the ROC slot picker instead of creating a new phase
            // whenever this test starts or its plan changes.
            awdlRocTx.epoch = 0;
            awdlRocTx.planInitialized = true;
            awdlRocTx.planSlot = 15;
            awdlRocTx.planSlotTxAllowed = false;
            const unsigned currentSlot = ItlIwmAWDL::rocTxPlanSlotAt(sample);
            unsigned firstSlot = 16;
            if (awdlRocPlanEnabled) {
                firstSlot = rocSyncNextSlot(syncPlan, home, currentSlot, false, 2);
            } else {
                ItlIwmAWDL::RocSyncPlan legacyPlan{};
                ItlIwmAWDL::rocTxSchedule(txFirst, txSecond, legacyPlan.channels);
                firstSlot = rocSyncNextSlot(legacyPlan, home, currentSlot, false, 2);
            }
            if (firstSlot >= 16) {
                awdlRocTx.planInitialized = false;
                awdlRocResult = 0;
                awdlRocStage = "no-permitted-plan-channel";
                awdlRocNext = UINT64_MAX;
                return;
            }
            const uint64_t firstSlotStart = ItlIwmAWDL::rocTxPlanSlotStartAfter(sample, firstSlot, 2);
            if (!firstSlotStart || firstSlotStart < rocTxLeadUS) {
                awdlRocTx.planInitialized = false;
                awdlRocResult = 0;
                awdlRocStage = "native-plan-slot-unrepresentable";
                awdlRocNext = UINT64_MAX;
                return;
            }
            awdlRocNext = firstSlotStart - rocTxLeadUS;
            if (!awdlRocTx.stopAt)
                awdlRocTx.stopAt = sample + rocTxTestUS;
            awdlRocStage = awdlRocPlanEnabled ? "waiting-for-native-plan-slot" : "waiting-for-slot";
            return;
        }
        // Timer-based requests are best effort. Plan mode selects the next
        // off-home slot in macOS's actual 16-entry sequence and never sends on
        // passive-only entries. Legacy mode retains its two-channel cadence.
        const uint64_t slot = awdlRocNext + rocTxLeadUS;
        unsigned cycle = 0;
        if (awdlRocPlanEnabled) {
            if (slot < awdlRocTx.epoch) {
                awdlRocStage = "native-plan-slot-before-epoch";
                return;
            }
            const unsigned slotIndex = rocTxPlanSlotAt(slot);
            channel = syncPlan.channels[slotIndex];
            awdlRocTx.planSlot = slotIndex;
            awdlRocTx.planSlotTxAllowed = (syncPlan.txSlots & (1U << slotIndex)) != 0;
            const unsigned nextIndex = rocSyncNextSlot(syncPlan, home, slotIndex, false, 2);
            if (nextIndex >= 16) {
                awdlRocResult = 0;
                awdlRocStage = "no-permitted-plan-channel";
                awdlRocNext = UINT64_MAX;
                return;
            }
            uint64_t nextSlot = awdlRocTx.epoch + uint64_t(nextIndex) * rocTxSlotUS;
            while (nextSlot <= slot + uint64_t(rocTxDurationTU) * 1024 + rocTxGuardUS)
                nextSlot += rocTxPlanCycleUS;
            awdlRocNext = nextSlot - rocTxLeadUS;
        } else {
            awdlRocNext += (1 + (sample - awdlRocNext) / rocTxCycleUS) * rocTxCycleUS;
            cycle = slot >= awdlRocTx.epoch
                ? unsigned((slot - awdlRocTx.epoch) / rocTxCycleUS) : 0;
            awdlRocTx.planSlot = rocTxPlanSlotAt(slot);
            ItlIwmAWDL::RocChannelPlan txPlan;
            txPlan.first = awdlRocTxFirst;
            txPlan.second = awdlRocTxSecond;
            channel = rocChannelForCycle(txPlan, cycle);
            awdlRocTx.planSlotTxAllowed = true;
        }
        if (!channel) {
            awdlRocResult = 0;
            awdlRocStage = "no-permitted-plan-channel";
            awdlRocNext = UINT64_MAX;
            return;
        }
        if (channel != awdlRocTxChannel) {
            // The peer cache is channel-scoped: require a fresh action before
            // admitting data after each scheduled channel change.
            awdlRocRxPeers = {};
            awdlRocTxChannel = channel;
        }
        if (sample + rocTxGuardUS >= slot) {
            if (awdlRocTx.planSlotTxAllowed) {
                ++awdlRocTx.missed;
                ++awdlRocTx.missedLate;
                awdlRocTx.missedLatePlanSlots |= rocTxPlanSlotBit(awdlRocTx.planSlot);
                awdlRocTx.missedLastEarlyUS = ItlIwmAWDL::rocTxEarlyUS(sample, slot);
                awdlRocTx.missedLastLateUS = ItlIwmAWDL::rocTxLatenessUS(sample, slot);
                if (awdlRocTx.missedLastLateUS > awdlRocTx.missedMaxLateUS)
                    awdlRocTx.missedMaxLateUS = awdlRocTx.missedLastLateUS;
                awdlRocTx.gateMask |= rocTxGateScheduleLate;
                awdlRocTx.lastGateMask = awdlRocTx.gateMask;
                awdlRocTx.lastPlanSlot = awdlRocTx.planSlot;
                awdlRocTx.lastPlanSlotTxAllowed = true;
                awdlRocTx.lastWindowStarts = awdlRocTx.lastWindowEnds = awdlRocTx.lastWindowDwellUS = 0;
            }
            return;
        }
        awdlRocTx.slot = slot;
        awdlRocTx.requestGp2 = gp2;
        awdlRocTx.sampleUS = sample;
        awdlRocTx.inWindow = 0;
        awdlRocTx.syncSubmitted = false;
        awdlRocTx.gateMask = 0;
    } else {
        awdlRocNext = sample + rocProbePeriodUS;
    }
    IEEE80211_ADDR_COPY(com.sc_awdl_addr, current);
    awdlRocChannel = channel;
    awdlRocHome = home;
    ++awdlRocVisits;
    awdlRocDeadline = iwm_awdl_now_us() + rocNotifyTimeoutUS;
    awdlRocStage = "waiting-for-window";
    awdlRoc.phase = RocWindow::Submitted;
    const auto cmd = rocCommand(channel, IWM_AUX_STA_ID, current, gp2, duration,
                                awdlRocTxEnabled ? rocTxDelayTU : 20);
    struct iwm_host_cmd request = {};
    request.id = IWM_HOT_SPOT_CMD;
    request.flags = IWM_CMD_WANT_RESP;
    request.len[0] = sizeof(cmd);
    request.data[0] = &cmd;
    request.resp_pkt_len = sizeof(struct iwm_rx_packet) + 2 * sizeof(uint32_t);
    const int error = iwm_send_cmd(&com, &request);
    if (epoch == awdlEpoch) {
        const auto *packet = request.resp_pkt;
        if (error || !packet || (packet->hdr.flags & IWM_CMD_FAILED_MSK) ||
            iwm_rx_packet_payload_len(request.resp_pkt) != 2 * sizeof(uint32_t)) {
            awdlRocResult = error ? error : EIO;
            awdlRoc.phase = RocWindow::Uncertain;
        } else {
            uint32_t reply[2];
            memcpy(reply, packet->data, sizeof(reply));
            awdlRocResult = le32toh(reply[1]);
            awdlRoc.reply(le32toh(reply[0]), le32toh(reply[1]));
        }
    }
    iwm_free_resp(&com, &request);
    if (awdlRocTxEnabled)
        getMainCommandGate()->commandWakeup(&awdlRoc);
}

bool ItlIwm::iwm_awdl_active(struct iwm_softc *sc)
{
    return awdlEnabled && awdlBound && !awdlBusy && !awdlBlocked &&
        iwm_awdl_station_channel() == sc->sc_awdl_channel &&
        !(sc->sc_flags & (IWM_FLAG_SCANNING | IWM_FLAG_BGSCAN));
}

int ItlIwm::iwm_awdl_mac(uint32_t action)
{
    struct iwm_mac_ctx_cmd cmd = {};
    cmd.id_and_color = htole32(listenerMac);
    cmd.action = htole32(action);
    if (action == IWM_FW_CTXT_ACTION_ADD) {
        cmd.mac_type = htole32(IWM_FW_MAC_TYPE_LISTENER);
        cmd.tsf_id = htole32(IWM_TSF_ID_B);
        IEEE80211_ADDR_COPY(cmd.node_addr, com.sc_awdl_addr);
        static constexpr uint8_t awdlBssid[] = {0x00, 0x25, 0x00, 0xff, 0x94, 0x73};
        IEEE80211_ADDR_COPY(cmd.bssid_addr, awdlBssid);
        cmd.cck_rates = htole32(com.sc_awdl_channel == 6 ? 0x0f : 0);
        cmd.ofdm_rates = htole32(0x15);
        cmd.short_slot = htole32(IWM_MAC_FLG_SHORT_SLOT);
        // PROMISC is a separate opt-in for AWDL unicast receive. Keep it off
        // by default; the AC 9461 reported a firmware software error with this
        // filter in use. Listener-only infrastructure copies are context-filtered.
        cmd.filter_flags = htole32(IWM_MAC_FILTER_IN_CONTROL_AND_MGMT |
            (awdlDataRxPromiscEnabled ? IWM_MAC_FILTER_IN_PROMISC : IWM_MAC_FILTER_ACCEPT_GRP));

        // The EDCA/FIFO mapping follows the GPL iwm port by watson-a (#37 follow-up).
        constexpr struct { uint8_t ac, fifo, aifsn; uint16_t min, max; } edca[] = {
            {IWM_AC_BE, IWM_TX_FIFO_BE, 3, 15, 1023}, {IWM_AC_BK, IWM_TX_FIFO_BK, 7, 15, 1023},
            {IWM_AC_VI, IWM_TX_FIFO_VI, 2, 7, 15}, {IWM_AC_VO, IWM_TX_FIFO_VO, 2, 3, 7},
        };
        for (const auto &entry : edca) {
            auto &ac = cmd.ac[entry.ac];
            ac.cw_min = htole16(entry.min);
            ac.cw_max = htole16(entry.max);
            ac.aifsn = entry.aifsn;
            ac.fifos_mask = 1U << entry.fifo;
            /* txop 为 0 时行为与原来等价：每帧重新竞争介质。 */
            ac.edca_txop = htole16((uint16_t)awdlTxopUS);
        }
        cmd.qos_flags = htole32(IWM_MAC_QOS_FLG_UPDATE_EDCA);

        // 隔离实验：其余字段与 LISTENER 完全相同，唯一改动是 mac_type 这一个字。
        if (apGoProbe2 && !apGo2Done) {
            cmd.mac_type = htole32(IWM_FW_MAC_TYPE_GO);
            const uint64_t epoch = dmaEpoch;
            const int generation = com.sc_generation;
            apGo2Err = iwm_send_cmd_pdu(&com, IWM_MAC_CONTEXT_CMD, 0, sizeof(cmd), &cmd);
            apGo2Reset = (dmaEpoch != epoch || generation != com.sc_generation) ? 1 : 0;
            if (!apGo2Err && !apGo2Reset) {
                struct iwm_mac_ctx_cmd rm = {};
                rm.id_and_color = htole32(listenerMac);
                rm.action = htole32(IWM_FW_CTXT_ACTION_REMOVE);
                iwm_send_cmd_pdu(&com, IWM_MAC_CONTEXT_CMD, 0, sizeof(rm), &rm);
            }
            apGo2Done = true;
            if (auto *c = getController()) {
                c->setProperty("ITLAWDLAPGo2Err", (uint32_t)apGo2Err, 32);
                c->setProperty("ITLAWDLAPGo2Reset", (uint32_t)apGo2Reset, 32);
                c->setProperty("ITLAWDLAPGo2Done", (uint32_t)1, 32);
            }
            cmd.mac_type = htole32(IWM_FW_MAC_TYPE_LISTENER);
        }
        // v9 决定性实验：GO 保持 + 下发最小 beacon 模板（-itlawdlapgo3）
        if (apGoProbe3 && !apGo3Done) {
            apGo3BcnVer = iwm_lookup_cmd_ver(&com, IWM_LEGACY_GROUP, IWM_BEACON_TEMPLATE_CMD);
            apGo3TxVer = iwm_lookup_cmd_ver(&com, IWM_LEGACY_GROUP, IWM_TX_CMD);
            if (apGo3BcnVer != IWM_FW_CMD_VER_UNKNOWN && apGo3BcnVer < 10) {
                // 固件自报 v6/v7 老布局：本探针只带 v10 布局，宁可不发也不塞错结构。
                apGo3BeaconErr = 1;
            } else {
                const uint32_t bi = 100;
                auto &go = cmd.go;
                go.ap.beacon_time = htole32(iwm_read_prph(&com, IWM_DEVICE_SYSTEM_TIME_REG));
                go.ap.beacon_tsf = 0;
                go.ap.bi = htole32(bi);
                go.ap.bi_reciprocal = htole32(iwm_reciprocal(bi));
                go.ap.dtim_interval = htole32(bi * 2);
                go.ap.dtim_reciprocal = htole32(iwm_reciprocal(bi * 2));
                go.ap.mcast_qid = 0;               /* VER2 起已废弃 */
                go.ap.beacon_template = htole32(listenerMac & IWM_FW_CTXT_ID_MSK);
                go.ctwin = 0;
                go.opp_ps_enabled = 0;
                /* AP 模式组播 FIFO 借用 VO 的 EDCA 参数，与 iwlwifi 一致。 */
                cmd.ac[IWM_AC_VO].fifos_mask |= (uint8_t)(1U << IWM_TX_FIFO_MCAST);
                cmd.filter_flags = htole32(IWM_MAC_FILTER_IN_CONTROL_AND_MGMT |
                    IWM_MAC_FILTER_IN_PROBE_REQUEST | IWM_MAC_FILTER_IN_BEACON |
                    IWM_MAC_FILTER_ACCEPT_GRP);
                cmd.mac_type = htole32(IWM_FW_MAC_TYPE_GO);
                const uint64_t epoch = dmaEpoch;
                const int generation = com.sc_generation;
                apGo3Err = iwm_send_cmd_pdu(&com, IWM_MAC_CONTEXT_CMD, 0, sizeof(cmd), &cmd);
                apGo3Reset = (dmaEpoch != epoch || generation != com.sc_generation) ? 1 : 0;
                if (!apGo3Err && !apGo3Reset)
                    apGo3BeaconErr = iwm_awdl_go_beacon(listenerMac & IWM_FW_CTXT_ID_MSK);
                else
                    apGo3BeaconErr = 2;        /* 上下文没立起来，beacon 未尝试 */
            }
            apGo3Done = true;
            if (auto *c = getController()) {
                c->setProperty("ITLAWDLAPGo3GoErr", (uint32_t)apGo3Err, 32);
                c->setProperty("ITLAWDLAPGo3Reset", (uint32_t)apGo3Reset, 32);
                c->setProperty("ITLAWDLAPGo3BcnErr", (uint32_t)apGo3BeaconErr, 32);
                c->setProperty("ITLAWDLAPGo3BcnVer", (uint32_t)apGo3BcnVer, 32);
                c->setProperty("ITLAWDLAPGo3TxVer", (uint32_t)apGo3TxVer, 32);
                c->setProperty("ITLAWDLAPGo3Done", (uint32_t)1, 32);
            }
            // 与 v8 的关键差异：不 REMOVE、不退回 LISTENER，让 GO 留在固件里，
            // 随后 iwm_awdl_binding() 绑定的就是这个 GO 上下文。
            return apGo3Err;
        }
    }
    return iwm_send_cmd_pdu(&com, IWM_MAC_CONTEXT_CMD, 0, sizeof(cmd), &cmd);
}

int ItlIwm::iwm_awdl_go_beacon(uint32_t macCtx)
{
    // 5 GHz ch149 的最小开放 ESS beacon：header + fixed + SSID/rates/DS/TIM。
    static const char ssid[] = "iwm-go-test";
    static const uint8_t rates[] = {0x8c, 0x12, 0x98, 0x24, 0xb0, 0x48, 0x60, 0x6c};
    uint8_t frame[192] = {};
    size_t n = 0;

    frame[n++] = 0x80;                          /* beacon */
    frame[n++] = 0x00;
    frame[n++] = 0x00;                          /* duration */
    frame[n++] = 0x00;
    for (int i = 0; i < IEEE80211_ADDR_LEN; i++)
        frame[n++] = 0xff;                      /* DA = broadcast */
    memcpy(&frame[n], com.sc_awdl_addr, IEEE80211_ADDR_LEN); n += IEEE80211_ADDR_LEN;
    memcpy(&frame[n], com.sc_awdl_addr, IEEE80211_ADDR_LEN); n += IEEE80211_ADDR_LEN;  /* SA = BSSID */
    frame[n++] = 0x00;                          /* seq ctl */
    frame[n++] = 0x00;
    for (int i = 0; i < 8; i++)                 /* timestamp：由固件按 TSF 填写 */
        frame[n++] = 0x00;
    frame[n++] = 100;                           /* beacon interval = 100 TU */
    frame[n++] = 0x00;
    frame[n++] = 0x01;                          /* capability: ESS */
    frame[n++] = 0x04;                          /*            + short slot */
    frame[n++] = 0;                             /* SSID IE */
    frame[n++] = (uint8_t)(sizeof(ssid) - 1);
    memcpy(&frame[n], ssid, sizeof(ssid) - 1); n += sizeof(ssid) - 1;
    frame[n++] = 1;                             /* supported rates */
    frame[n++] = (uint8_t)sizeof(rates);
    memcpy(&frame[n], rates, sizeof(rates)); n += sizeof(rates);
    frame[n++] = 3;                             /* DS parameter: ch149 */
    frame[n++] = 1;
    frame[n++] = 149;
    const size_t timIdx = n;
    frame[n++] = 5;                             /* TIM IE */
    frame[n++] = 4;
    frame[n++] = 0;                             /* dtim count */
    frame[n++] = 2;                             /* dtim period */
    frame[n++] = 0;                             /* bitmap ctl */
    frame[n++] = 0;                             /* partial virtual bitmap */

    struct iwm_mac_beacon_cmd_v10 beacon = {};
    beacon.byte_cnt = htole16((uint16_t)n);
    beacon.flags = htole16(13);                 /* IWL_RATE_6M_PLCP */
    beacon.link_id = htole32(macCtx);
    beacon.tim_idx = htole32((uint32_t)timIdx);
    beacon.tim_size = htole32(4);

    struct iwm_host_cmd request = {};
    request.id = IWM_BEACON_TEMPLATE_CMD;
    request.len[0] = sizeof(beacon);
    request.data[0] = &beacon;
    request.len[1] = (uint16_t)n;
    request.data[1] = frame;
    const int error = iwm_send_cmd(&com, &request);
    // 固件对这个命令也会回一帧；没有 WANT_RESP 时由 iwm_cmd_done 丢弃。
    // 跑到这里 error 非 0 只有 DMA/超时两类，超时需要和真失败分开记。
    if (error == EWOULDBLOCK)
        return 1000;
    return error;
}

int ItlIwm::iwm_awdl_binding(bool add)
{
    uint32_t status = 0;
    uint32_t action = IWM_FW_CTXT_ACTION_MODIFY;
    uint32_t primary = awdlStationMac;
    uint32_t second = add ? listenerMac : IWM_FW_CTXT_INVALID;
    if (awdlStandaloneBound) {
        // No station MAC exists: bind (or unbind) the listener as the only
        // MAC on the PHY. A normal join later rebuilds the two-MAC binding.
        primary = listenerMac;
        second = IWM_FW_CTXT_INVALID;
        action = add ? IWM_FW_CTXT_ACTION_ADD : IWM_FW_CTXT_ACTION_REMOVE;
    } else if (awdlMultiActive) {
        // Dual-PHY (-itlawdliwmmulti): own binding on sc_phyctxt[1] with only
        // listenerMac, leaving the station's binding on sc_phyctxt[0] untouched.
        primary = add ? listenerMac : IWM_FW_CTXT_INVALID;
        second = IWM_FW_CTXT_INVALID;
        action = add ? IWM_FW_CTXT_ACTION_ADD : IWM_FW_CTXT_ACTION_REMOVE;
    }
    const int result = iwm_send_binding(&com, awdlPhy, com.sc_awdl_channel == 6,
        action, primary, second, &status);
    awdlBindingStatus = status;
    return !result && status ? EIO : result;
}

void ItlIwm::iwm_awdl_fault(int error, bool firmwareInterrupt, const char *reason)
{
    if (firmwareInterrupt && awdlRocEnabled && !awdlRocBlocked &&
        awdlRoc.phase != ItlIwmAWDL::RocWindow::Idle) {
        awdlRocBlocked = true;
        awdlRocResult = error;
        awdlRocStage = "firmware-fault-disabled";
    }
    if (!awdlEnabled || awdlBlocked || dmaDetaching ||
        (firmwareInterrupt && !awdlBusy && !awdlMacAdded && !awdlBound))
        return;
    awdlBlocked = true;
    awdlStandaloneBound = false;
    awdlMultiActive = false;
    awdlMultiWidth = 0;
    awdlMultiPhyWidth = -1;
    awdlPhyBuildingId = -1;
    __atomic_store_n(&awdlMultiOffParked, false, __ATOMIC_RELEASE);
    awdlMultiLinkSettled = false;
    awdlMultiLinkChan = 0;
    awdlMultiLinkGen = -1;
    awdlMultiLinkSeenUS = 0;
    awdlMultiOffSinceUS = 0;
    com.sc_ic.ic_awdl_data_busy = false;
    ++awdlFaults;
    awdlLastError = error;
    awdlFaultReason = reason ? reason : (firmwareInterrupt ? "firmware-error" : "command-error");
    awdlStage = firmwareInterrupt ? "firmware-fault-disabled" : "command-fault-disabled";
    timeout_del(&awdlTimer);
    iwm_awdl_publish();
    // A timed-out command may have reached firmware. Reset the normal Wi-Fi driver
    // once and keep AWDL disabled for this boot; don't guess at partial rollback.
    if (!firmwareInterrupt && !(com.sc_flags & IWM_FLAG_SHUTDOWN))
        task_add(systq, &com.init_task);
}

void ItlIwm::iwm_awdl_reset()
{
    if (!awdlEnabled)
        return;
    ++awdlEpoch;
    timeout_del(&awdlTimer);
    task_del(com.sc_nswq, &awdlTask);
    awdlBusy = awdlBound = awdlMacAdded = false;
    awdlStandaloneBound = false;
    awdlMultiActive = false;
    awdlMultiWidth = 0;
    awdlMultiPhyWidth = -1;
    awdlPhyBuildingId = -1;
    __atomic_store_n(&awdlMultiOffParked, false, __ATOMIC_RELEASE);
    awdlMultiLinkSettled = false;
    awdlMultiLinkChan = 0;
    awdlMultiLinkGen = -1;
    awdlMultiLinkSeenUS = 0;
    awdlMultiOffSinceUS = 0;
    com.sc_ic.ic_awdl_data_busy = false;
    awdlStandalonePhyDirty = false;
    awdlStandaloneChannel = 0;
    awdlReadyAt = awdlPublishAt = 0;
    awdlScanBlockedSince = 0;
    // -itlawdlunassoc: no scan hold across a reset. iwm_init() begins a real
    // firmware scan right after stop_device, and the idle-scan flag pauses the
    // S_SCAN loop afterwards, so the standalone listener is rebuilt by the tick
    // once the scan is over.
    awdlScanHeldUS = 0;
    awdlBigTxUS = awdlBigRxUS = 0;
    if (awdlRocEnabled) {
        awdlRocStarts += awdlRoc.starts;
        awdlRocEnds += awdlRoc.ends;
        awdlRoc = {};
        awdlRocMask = awdlRocChannel = 0;
        awdlRocHostMask = awdlRocHostListenMask = awdlRocListenMask = 0;
        awdlRocPlanReady = false;
        awdlRocPlanFirst = awdlRocPlanSecond = awdlRocPlanRequestedMask = 0;
        memset(awdlRocTxPlan, 0, sizeof(awdlRocTxPlan));
        awdlRocTxPlanSlots = 0;
        awdlRocPlanVersion = 0;
        awdlRocHome = 0;
        awdlRocNext = awdlRocReadyAt = 0;
        iwm_awdl_roc_tx_stop();
        awdlRocTx.stopAt = 0;
        awdlRocTx.owned = awdlRocTx.draining = false;
        awdlRocTx.generation = -1;
        getMainCommandGate()->commandWakeup(&awdlRocTx);
        getMainCommandGate()->commandWakeup(&awdlRoc);
        if (!awdlRocBlocked)
            awdlRocStage = "waiting-for-link";
    }
    com.sc_awdl_channel = 0;
    com.sc_awdl_rx.peers = {};
    iwm_awdl_tx_reset();
    if (!awdlBlocked)
        awdlStage = "waiting-for-link";
    iwm_awdl_publish();
}

int ItlIwm::iwm_awdl_remove()
{
    if (!awdlMacAdded)
        return 0;
    if (awdlBlocked || awdlBusy)
        return EBUSY;
    const unsigned epoch = awdlEpoch;
    awdlBusy = true;
    int result = awdlTxEnabled ? iwm_awdl_tx_teardown(&com) : 0;
    if (!result && epoch == awdlEpoch && !awdlBlocked && awdlBound)
        result = awdlBindResult = iwm_awdl_binding(false);
    if (!result && epoch == awdlEpoch && !awdlBlocked)
        result = awdlMacResult = iwm_awdl_mac(IWM_FW_CTXT_ACTION_REMOVE);
    if (epoch != awdlEpoch)
        return ENXIO;
    if (awdlBlocked)
        return EBUSY;
    awdlBusy = false;
    if (result) {
        iwm_awdl_fault(result);
        return result;
    }
    ++awdlRemoves;
    awdlMacAdded = awdlBound = false;
    awdlStandaloneBound = false;
    if (awdlMultiActive)
        awdlMultiState = "removed";
    awdlMultiActive = false;
    awdlMultiWidth = 0;
    awdlMultiPhyWidth = -1;
    awdlPhyBuildingId = -1;
    com.sc_ic.ic_awdl_data_busy = false;
    awdlStandalonePhyDirty = false;
    com.sc_awdl_channel = 0;
    com.sc_awdl_rx.peers = {};
    iwm_awdl_tx_reset();
    return 0;
}

int ItlIwm::iwm_awdl_leave()
{
    if (!awdlEnabled)
        return 0;
    return getMainCommandGate()->runAction(
        [](OSObject *, void *owner, void *, void *, void *) -> IOReturn {
            auto *that = static_cast<ItlIwm *>(owner);
            that->awdlReadyAt = 0;
            __atomic_store_n(&that->awdlMultiOffParked, false, __ATOMIC_RELEASE);
            that->awdlMultiLinkSettled = false;
            that->awdlMultiLinkChan = 0;
            that->awdlMultiLinkGen = -1;
            that->awdlMultiLinkSeenUS = 0;
            that->awdlMultiOffSinceUS = 0;
            if (that->awdlRocEnabled) {
                ++that->awdlRocRevision;
                that->awdlRocHome = 0;
                that->awdlRocReadyAt = 0;
                if (that->awdlRocNext == UINT64_MAX)
                    that->awdlRocNext = 0;
                that->iwm_awdl_roc_tx_stop();
                that->awdlRocTx.stopAt = 0;
                if (that->awdlRocTxEnabled) {
                    const int drain = that->iwm_awdl_roc_drain();
                    if (drain)
                        return drain;
                }
            }
            timeout_del(&that->awdlTimer);
            const int result = that->iwm_awdl_remove();
            if (!result && !that->awdlBlocked) {
                that->awdlStage = "waiting-for-link";
                that->iwm_awdl_publish();
                // With -itlawdlunassoc the listener must come straight back on the
                // standalone channel after a disconnect (newstate SCAN/INIT).
                if (that->awdlStandaloneEnabled)
                    that->iwm_awdl_arm(250);
            }
            return result;
        }, this);
}

void ItlIwm::iwm_awdl_tick()
{
    if (!awdlEnabled || dmaDetaching || awdlBlocked ||
        (com.sc_flags & (IWM_FLAG_SHUTDOWN | IWM_FLAG_HW_ERR | IWM_FLAG_RFKILL)))
        return;
    const uint64_t now = iwm_awdl_now_us();
    const unsigned associated = iwm_awdl_associated_channel();
#if defined(ITL_AWDL_NATIVE) && defined(AIRPORT_VTD)
    // -itlawdlunassoc: mirror iwx's unassociated AWDL mode (#186). No network
    // joined: the standalone listener parks on its AWDL channel (149) and
    // ic_awdl_unassoc_idle_scan pauses net80211's endless S_SCAN loop in
    // ieee80211_end_scan(), so the radio stays on 149 for offline AirDrop and no
    // ~3 s firmware scan tears the listener down behind its back.
    // Wi-Fi stays on demand: a WCL scan or join makes iwm_newstate_task() tear
    // the listener down and run one real firmware scan; this tick rebuilds the
    // listener after the scan when still unassociated. While AirDrop data is
    // moving, mark the interface busy so WCL defers undirected background scans
    // (startWCLScan) instead of cutting the transfer off; directed SSID scans
    // and joins still go through.
    if (awdlStandaloneEnabled && !associated) {
        const bool txActive = awdlBigTxUS && now - awdlBigTxUS < 3000000ULL;
        const bool rxActive = awdlBigRxUS && now - awdlBigRxUS < 3000000ULL;
        const bool txRecent = awdlTxEnabled && awdlTx.lastData && now - awdlTx.lastData < 3000000ULL;
        com.sc_ic.ic_awdl_data_busy = awdlStandaloneBound && (txActive || rxActive || txRecent);
    } else {
        com.sc_ic.ic_awdl_data_busy = false;
    }
#endif
    uint8_t multiWantWidth = 0;
    const unsigned multiChannel = (associated && awdlMultiEnabled && !awdlRocEnabled)
        ? iwm_awdl_multi_channel(associated, &multiWantWidth) : 0;
    const unsigned channel = iwm_awdl_station_channel();
    const bool wantMulti = multiChannel != 0 && multiChannel == channel;
    const unsigned home = awdlRocEnabled ? associated : channel;
    // WCL has a scan or join waiting for a real firmware scan: do not bind the
    // standalone listener under it (iwx holds the listener off the same way).
    const bool wclPending = com.sc_ic.ic_wcl_scan_requested || com.sc_ic.ic_wcl_join_requested;
    uint8_t address[IEEE80211_ADDR_LEN] = {};
    const bool addressReady = home && itlAWDLIwmAddress(getController(), address) &&
        memcmp(address, etheranyaddr, sizeof(address)) && !IEEE80211_IS_MULTICAST(address) &&
        memcmp(address, com.sc_ic.ic_myaddr, sizeof(address));
    // A real association came up while the standalone listener was bound.
    // iwm_auth() added the station MAC and rebound phyctxt[0] to it, which
    // replaced our listener-only mac list, so drop the listener context only
    // (never send a binding remove that would unbind the station) and rebuild
    // the normal station+listener binding on a later tick.
    if (awdlBound && awdlStandaloneBound && associated) {
        if (awdlBlocked || awdlBusy)
            return;
        awdlBusy = true;
        const unsigned epoch = awdlEpoch;
        int result = awdlTxEnabled ? iwm_awdl_tx_teardown(&com) : 0;
        if (!result && epoch == awdlEpoch && !awdlBlocked)
            result = awdlMacResult = iwm_awdl_mac(IWM_FW_CTXT_ACTION_REMOVE);
        if (epoch != awdlEpoch)
            return;
        awdlBusy = false;
        if (result) {
            iwm_awdl_fault(result);
            return;
        }
        awdlStandaloneBound = false;
        awdlStandalonePhyDirty = false;
        awdlMacAdded = awdlBound = false;
        awdlReadyAt = 0;
        com.sc_awdl_channel = 0;
        com.sc_awdl_rx.peers = {};
        iwm_awdl_tx_reset();
        ++awdlRemoves;
        iwm_awdl_arm(1);
        return;
    }
    if (awdlBound && (!addressReady || channel != com.sc_awdl_channel ||
                      wantMulti != awdlMultiActive ||
                      memcmp(address, com.sc_awdl_addr, sizeof(address)))) {
        if (iwm_awdl_remove())
            return;
        awdlReadyAt = 0;
    }
    // Track the current associated station link so dual-PHY can park binding[1]
    // while macOS has AWDL off (setAWDL_SYNC_ENABLED 0) and fast-wake without
    // repeating the 5 s association settle once the link is already settled.
    if (!associated || associated != awdlMultiLinkChan || com.sc_generation != awdlMultiLinkGen) {
        awdlMultiLinkChan = associated;
        awdlMultiLinkGen = com.sc_generation;
        awdlMultiLinkSeenUS = associated ? now : 0;
        awdlMultiLinkSettled = false;
        awdlMultiOffSinceUS = 0;
        __atomic_store_n(&awdlMultiOffParked, false, __ATOMIC_RELEASE);
    }
    const bool syncOn = __atomic_load_n(&itlAWDLSyncOn, __ATOMIC_ACQUIRE) != 0;
    const bool multiDataRecent =
        (awdlTxEnabled && awdlTx.lastData && now >= awdlTx.lastData &&
         now - awdlTx.lastData < ItlIwmAWDL::multiOffGraceUS) ||
        (awdlBigTxUS && now >= awdlBigTxUS && now - awdlBigTxUS < ItlIwmAWDL::multiOffGraceUS) ||
        (awdlBigRxUS && now >= awdlBigRxUS && now - awdlBigRxUS < ItlIwmAWDL::multiOffGraceUS);
    if (!awdlHonorOff || !wantMulti || syncOn) {
        awdlMultiOffSinceUS = 0;
        if (__atomic_load_n(&awdlMultiOffParked, __ATOMIC_ACQUIRE)) {
            __atomic_store_n(&awdlMultiOffParked, false, __ATOMIC_RELEASE);
            if (wantMulti && syncOn && addressReady) {
                ++awdlMultiOffWakes;
                awdlMultiState = "waking";
                const bool settled = awdlMultiLinkSettled ||
                    (awdlMultiLinkSeenUS && now >= awdlMultiLinkSeenUS &&
                     now - awdlMultiLinkSeenUS >= ItlIwmAWDL::settleUS);
                awdlCandidateChannel = channel;
                IEEE80211_ADDR_COPY(awdlCandidateAddr, address);
                awdlReadyAt = settled
                    ? (now ? now : 1)
                    : (awdlMultiLinkSeenUS ? awdlMultiLinkSeenUS + ItlIwmAWDL::settleUS
                                           : now + ItlIwmAWDL::settleUS);
            }
        }
    } else {
        if (multiDataRecent || !awdlMultiOffSinceUS)
            awdlMultiOffSinceUS = now;
        const auto offAction = ItlIwmAWDL::multiOffDecision(
            awdlHonorOff, wantMulti, syncOn, awdlBound, multiDataRecent,
            now, awdlMultiOffSinceUS);
        if (offAction == ItlIwmAWDL::MultiOffAction::Park) {
            bool justParked = !__atomic_load_n(&awdlMultiOffParked, __ATOMIC_ACQUIRE);
            if (awdlBound) {
                if (iwm_awdl_remove())
                    return;
                ++awdlMultiOffRemoves;
                justParked = true;
            }
            awdlReadyAt = 0;
            awdlStage = "awdl-off";
            awdlMultiState = "awdl-off";
            __atomic_store_n(&awdlMultiOffParked, true, __ATOMIC_RELEASE);
            if (justParked || now >= awdlPublishAt) {
                awdlPublishAt = now + 1000000;
                iwm_awdl_publish();
            }
            iwm_awdl_arm(250);
            return;
        }
    }
    // A scan moves the radio off the standalone channel. Re-assert phyctxt[0]
    // on the AWDL channel once the scan is over so the listener is back on it.
    if (awdlBound && awdlStandaloneBound && !awdlBlocked) {
        if (com.sc_flags & (IWM_FLAG_SCANNING | IWM_FLAG_BGSCAN)) {
            awdlStandalonePhyDirty = true;
        } else if (awdlStandalonePhyDirty) {
            struct ieee80211_channel *chan = &com.sc_ic.ic_channels[com.sc_awdl_channel];
            if (chan->ic_freq) {
                awdlStandalonePhyResult = iwm_phy_ctxt_update(&com,
                    &com.sc_phyctxt[0], chan, awdlMimo2x2 ? 2 : 1, awdlMimo2x2 ? 2 : 1, 0);
                if (awdlStandalonePhyResult) {
                    iwm_awdl_fault(awdlStandalonePhyResult);
                    return;
                }
            }
            awdlStandalonePhyDirty = false;
        }
    }
    // Plan mode keeps the listener bound to the station PHY while the AUX
    // station visits off-channel entries from macOS's sequence.
    if (awdlRocEnabled) {
        const bool rocReady = addressReady && itlAWDLBuildVerified();
        const bool planDrivenRoc = awdlRocPlanEnabled;
        if (!planDrivenRoc || awdlBound)
            iwm_awdl_roc_tick(channel && !planDrivenRoc ? 0 : home, rocReady ? address : nullptr, now);
        else if (awdlRocTxEnabled && awdlRoc.phase == ItlIwmAWDL::RocWindow::Running)
            awdlRocTx.gateMask |= ItlIwmAWDL::rocTxGateListenerUnbound;
        if (!planDrivenRoc && awdlRoc.phase != ItlIwmAWDL::RocWindow::Idle && !awdlRocBlocked) {
            if (now >= awdlPublishAt) {
                awdlPublishAt = now + 1000000;
                iwm_awdl_publish();
            }
            iwm_awdl_arm(awdlRocTxEnabled ? 3 : 75);
            return;
        }
    }
    // M5: a transfer can freeze with the peer's feedback gone. Nothing on our
    // side is dropped (every RX counter stays at zero) and the station link is
    // healthy, but completions stop while frames are still being submitted.
    // Tearing the context down makes the next tick rebuild it, which is exactly
    // what toggling AirDrop by hand does.
    if (awdlStallRecoverEnabled && awdlBound && awdlTxEnabled && !awdlBusy && !awdlBlocked && !dmaDetaching &&
        awdlTx.lastData && now - awdlTx.lastData < 10000000 &&
        awdlLastCompleteUS && now - awdlLastCompleteUS > 3000000 &&
        awdlRecovers < 20) {
        ++awdlRecovers;
        awdlStage = "stall-recover";
        iwm_awdl_remove();
        iwm_awdl_arm(1);
        return;
    }
    if (!channel) {
        awdlReadyAt = 0;
        awdlStage = "waiting-for-eligible-link";
    } else if (!addressReady) {
        awdlReadyAt = 0;
        awdlStage = "waiting-for-awdl-address";
    } else if (!itlAWDLBuildVerified()) {
        awdlStage = "unverified-build";
    } else if (!awdlBound) {
        if (!awdlReadyAt || awdlCandidateChannel != channel ||
            memcmp(address, awdlCandidateAddr, sizeof(address))) {
            // -itlawdlunassoc: after a scan tears the standalone listener down,
            // rebuild it after the short settle iwx uses (500 ms), not the 5 s
            // channel-change settle, so offline AirDrop comes back quickly.
            awdlReadyAt = now + (awdlStandaloneEnabled && associated == 0
                ? kAwdlUnassocIdleSettleUS : ItlIwmAWDL::settleUS);
            awdlCandidateChannel = channel;
            IEEE80211_ADDR_COPY(awdlCandidateAddr, address);
        }
        awdlStage = "settling";
        const bool standalone = associated == 0;
        // A lost scan-complete notification leaves IWM_FLAG_SCANNING set and the
        // station parked in S_SCAN forever when it is unassociated (normal scans
        // finish in ~3 s). That kept the standalone listener in "settling" until
        // the next reboot. Drop the stale flag after 8 s so the listener binds;
        // the scan state machine recovers on its own timeout if it ever wakes.
        if (standalone && (com.sc_flags & (IWM_FLAG_SCANNING | IWM_FLAG_BGSCAN))) {
            if (!awdlScanBlockedSince)
                awdlScanBlockedSince = now;
            else if (now - awdlScanBlockedSince > 8000000ULL) {
                com.sc_flags &= ~(IWM_FLAG_SCANNING | IWM_FLAG_BGSCAN);
                com.sc_ic.ic_wcl_scan_in_progress = false;
                awdlScanHeldUS = 0;
                if (com.sc_ic.ic_state == IEEE80211_S_SCAN)
                    com.sc_ic.ic_state = IEEE80211_S_INIT;
                awdlScanBlockedSince = 0;
                ++awdlStaleScanClears;
            }
        } else {
            awdlScanBlockedSince = 0;
        }
        const bool canBind = now >= awdlReadyAt &&
            !(com.sc_flags & (IWM_FLAG_SCANNING | IWM_FLAG_BGSCAN)) &&
            (!standalone || !wclPending);
        struct ieee80211_channel *standaloneChan = nullptr;
        if (canBind && standalone) {
            standaloneChan = &com.sc_ic.ic_channels[channel];
            if (!standaloneChan->ic_freq) {
                awdlReadyAt = 0;
                awdlStage = "waiting-for-eligible-link";
                standaloneChan = nullptr;
            }
        }
        if (canBind && (!standalone || standaloneChan)) {
            const unsigned epoch = awdlEpoch;
            auto live = [&] { return epoch == awdlEpoch && !awdlBlocked && !dmaDetaching; };
            bool bindingMulti = false;
            if (standalone) {
                // No station MAC exists: put the idle station PHY on the AWDL
                // channel and bind only the listener MAC to it.
                // For channel 149 with VHT80, describe the 80 MHz block
                // (primary 149, center 5775) before updating the PHY context.
                // ni_chan must also point at this channel first, because the
                // PHY command computes ctrl_pos from the channel struct.
                const bool standaloneVht80 = standaloneChan &&
                    ieee80211_chan2ieee(&com.sc_ic, standaloneChan) == 149 &&
                    awdlVht80 && awdlMimo2x2;
                if (standaloneChan) {
                    standaloneChan->ic_center_freq1 = standaloneVht80 ? 5775 : standaloneChan->ic_freq;
                    if (com.sc_ic.ic_bss) {
                        com.sc_ic.ic_bss->ni_chan = standaloneChan;
                        com.sc_ic.ic_bss->ni_chw = standaloneVht80
                            ? IEEE80211_CHAN_WIDTH_80 : IEEE80211_CHAN_WIDTH_20;
                    }
                }
                if (com.sc_phyctxt[0].channel != standaloneChan || awdlVht80) {
                    awdlStandalonePhyResult = iwm_phy_ctxt_update(&com,
                        &com.sc_phyctxt[0], standaloneChan, awdlMimo2x2 ? 2 : 1, awdlMimo2x2 ? 2 : 1, 0);
                    if (awdlStandalonePhyResult) {
                        iwm_awdl_fault(awdlStandalonePhyResult);
                        return;
                    }
                } else {
                    awdlStandalonePhyResult = 0;
                }
                awdlStationMac = IWM_FW_CTXT_INVALID;
                awdlPhy = IWM_FW_CMD_ID_AND_COLOR(com.sc_phyctxt[0].id, com.sc_phyctxt[0].color);
                awdlStandaloneBound = true;
                awdlMultiActive = false;
                awdlMultiWidth = 0;
            } else {
                const auto *bss = reinterpret_cast<const iwm_node *>(com.sc_ic.ic_bss);
                awdlStationMac = IWM_FW_CMD_ID_AND_COLOR(bss->in_id, bss->in_color);
                if (awdlStationMac == listenerMac) {
                    iwm_awdl_fault(EINVAL);
                    return;
                }
                awdlStandaloneBound = false;
                if (wantMulti) {
                    awdlBusy = true;
                    const bool phyOk = iwm_awdl_multi_phy_setup(channel, multiWantWidth);
                    if (!live())
                        return;
                    if (!phyOk) {
                        // Secondary PHY update failed: fall back to shared-PHY
                        // on the station channel on the next tick without faulting.
                        awdlBusy = false;
                        awdlMultiActive = false;
                        awdlMultiWidth = 0;
                        awdlReadyAt = 0;
                        iwm_awdl_arm(1);
                        return;
                    }
                    awdlPhy = IWM_FW_CMD_ID_AND_COLOR(
                        com.sc_phyctxt[kIwmAwdlMultiPhyId].id,
                        com.sc_phyctxt[kIwmAwdlMultiPhyId].color);
                    awdlMultiActive = true;
                    bindingMulti = true;
                } else {
                    awdlPhy = IWM_FW_CMD_ID_AND_COLOR(bss->in_phyctxt->id, bss->in_phyctxt->color);
                    awdlMultiActive = false;
                    awdlMultiWidth = 0;
                }
            }
            IEEE80211_ADDR_COPY(com.sc_awdl_addr, address);
            com.sc_awdl_channel = channel;
            awdlBusy = true;
            int result = awdlMacResult = iwm_awdl_mac(IWM_FW_CTXT_ACTION_ADD);
            if (!live())
                return;
            if (!result) {
                awdlMacAdded = true;
                result = awdlBindResult = iwm_awdl_binding(true);
            }
            if (!live())
                return;
            if (result && bindingMulti && awdlMacAdded) {
                // Binding on phyctxt[1] was rejected: roll back the listener MAC
                // cleanly and fall back to shared-PHY instead of resetting Wi-Fi.
                const int undoErr = iwm_awdl_mac(IWM_FW_CTXT_ACTION_REMOVE);
                if (!live())
                    return;
                awdlBusy = false;
                if (!undoErr) {
                    awdlMacAdded = false;
                    awdlMultiActive = false;
                    awdlMultiWidth = 0;
                    awdlMultiBindFailedGen = com.sc_generation;
                    awdlMultiState = "bind-failed";
                    ++awdlMultiFallbacks;
                    awdlReadyAt = 0;
                    com.sc_awdl_channel = 0;
                    iwm_awdl_arm(1);
                    return;
                }
                iwm_awdl_fault(result);
                return;
            }
            if (!result && awdlTxEnabled)
                result = awdlTxResult = iwm_awdl_tx_setup(&com, listenerMac);
            if (!live())
                return;
            awdlBusy = false;
            if (result) {
                iwm_awdl_fault(result);
                return;
            }
            awdlBound = true;
            ++awdlAdds;
            if (awdlMultiActive) {
                ++awdlMultiAdds;
                awdlMultiState = "own-channel";
                awdlMultiLinkSettled = true;
            }
            awdlStage = standalone
                ? (awdlTxEnabled ? "standalone-tx-rx" : "standalone-rx")
                : (awdlMultiActive
                    ? (awdlTxEnabled ? "multi-phy-tx-rx" : "multi-phy-rx")
                    : (awdlTxEnabled ? "shared-phy-tx-rx" : "shared-phy-rx"));
        }
    }
    if (awdlTxEnabled && iwm_awdl_active(&com)) {
        if (awdlPeerStaSwitchPending && awdlPeerStaCreated && !awdlPeerStaSwitching) {
            const int swResult = iwm_awdl_peer_sta_switch(&com);
            if (swResult && swResult != ECANCELED) {
                iwm_awdl_fault(swResult);
                return;
            }
            if (!iwm_awdl_active(&com))
                return;
        }
        if (awdlBaEnabled && awdlBaTxDelbaPending) {
            const int delbaResult = iwm_awdl_ba_tx_delba_recover(&com);
            if (delbaResult && delbaResult != ECANCELED) {
                iwm_awdl_fault(delbaResult);
                return;
            }
            if (!iwm_awdl_active(&com))
                return;
        }
        const int baResult = awdlBaEnabled ? iwm_awdl_ba_request(&com) : 0;
        (void)baResult;
        if (awdlBaEnabled && awdlBaAccepted && !awdlBaStaApplied)
            iwm_awdl_ba_apply(&com);
        const int result = iwm_awdl_tx_tick(&com, com.sc_awdl_channel, com.sc_awdl_addr);
        if (result) {
            iwm_awdl_fault(result);
            return;
        }
    }
    if (awdlRocPlanEnabled && awdlBound && !awdlRocBlocked) {
        awdlStage = awdlRocTxEnabled && ItlIwmAWDL::rocTxWindowExpired(now, awdlRocTx.stopAt)
            ? "roc-plan-probe-complete-shared-listener" :
            awdlRocTxEnabled ? "roc-plan-tx-rx-shared-listener" :
            "roc-plan-rx-only-shared-listener";
    }
    if (now >= awdlPublishAt) {
        awdlPublishAt = now + 1000000;
        iwm_awdl_publish();
    }
    unsigned delay = awdlRocTxEnabled && awdlRoc.phase != ItlIwmAWDL::RocWindow::Idle ? 3 :
        awdlBound && awdlTxEnabled ? 20 : 250;
    // A 20 ms tick with four frames per tick caps the listener near 300 KB/s.
    // While AirDrop is actually moving data, tick at 2 ms so the queue drains at
    // the rate the peer's windows allow; fall back to 20 ms when it goes quiet.
    if (awdlBound && awdlTxEnabled) {
        const uint64_t lastData = awdlTx.lastData;
        // Holding the fast cadence for 10 s keeps an AirDrop pause from dropping
        // the tick back to the 20 ms / 4 frame crawl, which a pause-then-resume
        // pattern would otherwise pay for on every cycle.
        // 2 ms and 32 frames per tick (D8) is the first point past 8 where the
        // firmware can batch real A-MPDUs; a 1 ms / 48 frame burst starves the
        // peer's feedback and the transfer stalls around 30 MB with both
        // directions idle, so keep the cadence at 2 ms.
        if (lastData && iwm_awdl_now_us() - lastData < 10000000)
            delay = 2;
        // Align with hal_iwx peer-pause cadence: tick at 1 ms during active
        // bulk TX or while hardware-paused so DISABLE_TX pause/resume hits the
        // peer's channel-switch boundary cleanly (ring depth remains hard-capped
        // at aggCap <= 128 so 1 ms cannot flood the firmware queue).
        if (awdlPeerHwPauseEnabled &&
            (awdlPeerTxPaused || (awdlAwSyncGate.bulk.active && awdlAwSyncSched.known())))
            delay = 1;
    }
    const bool waitingForVisit = awdlRocTxEnabled ? awdlRocTx.planInitialized && awdlRocNext != UINT64_MAX :
        awdlRocEnabled && awdlRocVisits < ItlIwmAWDL::rocMaxVisits && awdlRocNext != 0;
    if ((awdlRocPlanEnabled || !channel) && waitingForVisit && !awdlRocBlocked &&
        !awdlRocTx.scans && !(com.sc_flags & (IWM_FLAG_SCANNING | IWM_FLAG_BGSCAN | IWM_FLAG_TE_ACTIVE))) {
        const uint64_t after = iwm_awdl_now_us();
        const uint64_t wait = awdlRocNext > after ? (awdlRocNext - after) / 1000 : 1;
        if (wait < delay)
            delay = wait ? unsigned(wait) : 1;
    }
    iwm_awdl_arm(delay);
}
#endif

void ItlIwm::
free()
{
    XYLog("%s\n", __FUNCTION__);
    super::free();
}

void ItlIwm::
releaseAll()
{
    XYLog("%s\n", __FUNCTION__);
    pci_intr_handle *intrHandler = com.ih;
#if defined(ITL_AWDL_NATIVE) && defined(AIRPORT_VTD)
    iwm_awdl_rx_reorder_reset();
    if (awdlTimer)
        timeout_free(&awdlTimer);
#endif
    if (com.sc_calib_to) {
        timeout_del(&com.sc_calib_to);
        timeout_free(&com.sc_calib_to);
    }
    if (com.sc_led_blink_to) {
        timeout_del(&com.sc_led_blink_to);
        timeout_free(&com.sc_led_blink_to);
    }
    if (intrHandler) {
        if (intrHandler->intr && intrHandler->workloop) {
//            intrHandler->intr->disable();
            intrHandler->workloop->removeEventSource(intrHandler->intr);
            intrHandler->intr->release();
        }
        intrHandler->intr = NULL;
        intrHandler->workloop = NULL;
        intrHandler->arg = NULL;
        intrHandler->dev = NULL;
        intrHandler->func = NULL;
        intrHandler->release();
        com.ih = NULL;
    }
    pci.pa_tag = NULL;
    pci.workloop = NULL;
}

IOReturn ItlIwm::
enable(IONetworkInterface *netif)
{
    XYLog("%s\n", __PRETTY_FUNCTION__);
    struct _ifnet *ifp = &com.sc_ic.ic_ac.ac_if;
    if (ifp->if_flags & IFF_UP) {
        XYLog("%s already in activating state\n", __FUNCTION__);
        return kIOReturnSuccess;
    }
    ifp->if_flags |= IFF_UP;
    iwm_activate(&com, DVACT_RESUME);
    iwm_activate(&com, DVACT_WAKEUP);
    return kIOReturnSuccess;
}

IOReturn ItlIwm::
disable(IONetworkInterface *netif)
{
    struct _ifnet *ifp = &com.sc_ic.ic_ac.ac_if;
    if (!(ifp->if_flags & IFF_UP)) {
        XYLog("%s already in diactivating state\n", __FUNCTION__);
        return kIOReturnSuccess;
    }
    ifp->if_flags &= ~IFF_UP;
    iwm_activate(&com, DVACT_QUIESCE);
    return kIOReturnSuccess;
}

struct ieee80211com *ItlIwm::
get80211Controller()
{
    return &com.sc_ic;
}

ItlDriverInfo *ItlIwm::
getDriverInfo()
{
    return this;
}

ItlDriverController *ItlIwm::
getDriverController()
{
    return this;
}

void ItlIwm::
clearScanningFlags()
{
    com.sc_flags &= ~(IWM_FLAG_SCANNING | IWM_FLAG_BGSCAN);
    com.sc_ic.ic_wcl_scan_in_progress = false;
}

IOReturn ItlIwm::
setMulticastList(IOEthernetAddress *addr, int count)
{
    struct ieee80211com *ic = &com.sc_ic;
    struct iwm_mcast_filter_cmd *cmd;
    int len;
    uint8_t addr_count;
    int err;
    
    if (ic->ic_state != IEEE80211_S_RUN || ic->ic_bss == NULL)
        return kIOReturnError;
    addr_count = count;
    if (count > IWM_MAX_MCAST_FILTERING_ADDRESSES)
        addr_count = 0;
    if (addr == NULL)
        addr_count = 0;
    len = roundup(sizeof(struct iwm_mcast_filter_cmd) + addr_count * ETHER_ADDR_LEN, 4);
    XYLog("%s multicast count=%d bssid=%s\n", __FUNCTION__, count, ether_sprintf(ic->ic_bss->ni_bssid));
    cmd = (struct iwm_mcast_filter_cmd *)malloc(len, 0, 0);
    if (!cmd)
        return kIOReturnError;
    cmd->pass_all = addr_count == 0;
    cmd->count = addr_count;
    cmd->port_id = 0;
    IEEE80211_ADDR_COPY(cmd->bssid, ic->ic_bss->ni_bssid);
    if (addr_count > 0)
        memcpy(cmd->addr_list,
               addr->bytes, ETHER_ADDR_LEN * cmd->count);
    err = iwm_send_cmd_pdu(&com, IWM_MCAST_FILTER_CMD, IWM_CMD_ASYNC, len,
                     cmd);
    ::free(cmd);
    return err ? kIOReturnError : kIOReturnSuccess;
}

const char *ItlIwm::
getFirmwareVersion()
{
    return com.sc_fwver;
}

const char *ItlIwm::
getFirmwareName()
{
    return com.sc_fwname;
}

UInt32 ItlIwm::
supportedFeatures()
{
    return kIONetworkFeatureMultiPages;
}

const char *ItlIwm::
getFirmwareCountryCode()
{
    return com.sc_fw_mcc;
}

uint32_t ItlIwm::
getTxQueueSize()
{
    return IWM_TX_RING_COUNT;
}

int16_t ItlIwm::
getBSSNoise()
{
    return com.sc_noise;
}

bool ItlIwm::
is5GBandSupport()
{
    return com.sc_nvm.sku_cap_band_52GHz_enable;
}

int ItlIwm::
getTxNSS()
{
    return iwm_mimo_enabled(&com) &&
    (com.sc_ic.ic_bss != NULL && com.sc_ic.ic_bss->ni_rx_nss > 1) ?
    2 : 1;
}
