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
/*    $OpenBSD: if_iwm.c,v 1.316 2020/12/07 20:09:24 tobhe Exp $    */

/*
 * Copyright (c) 2014, 2016 genua gmbh <info@genua.de>
 *   Author: Stefan Sperling <stsp@openbsd.org>
 * Copyright (c) 2014 Fixup Software Ltd.
 * Copyright (c) 2017 Stefan Sperling <stsp@openbsd.org>
 *
 * Permission to use, copy, modify, and distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
 * ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 * WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
 * ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
 * OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 */

/*-
 * Based on BSD-licensed source modules in the Linux iwlwifi driver,
 * which were used as the reference documentation for this implementation.
 *
 ***********************************************************************
 *
 * This file is provided under a dual BSD/GPLv2 license.  When using or
 * redistributing this file, you may do so under either license.
 *
 * GPL LICENSE SUMMARY
 *
 * Copyright(c) 2007 - 2013 Intel Corporation. All rights reserved.
 * Copyright(c) 2013 - 2015 Intel Mobile Communications GmbH
 * Copyright(c) 2016 Intel Deutschland GmbH
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of version 2 of the GNU General Public License as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110,
 * USA
 *
 * The full GNU General Public License is included in this distribution
 * in the file called COPYING.
 *
 * Contact Information:
 *  Intel Linux Wireless <ilw@linux.intel.com>
 * Intel Corporation, 5200 N.E. Elam Young Parkway, Hillsboro, OR 97124-6497
 *
 *
 * BSD LICENSE
 *
 * Copyright(c) 2005 - 2013 Intel Corporation. All rights reserved.
 * Copyright(c) 2013 - 2015 Intel Mobile Communications GmbH
 * Copyright(c) 2016 Intel Deutschland GmbH
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 *  * Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 *  * Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in
 *    the documentation and/or other materials provided with the
 *    distribution.
 *  * Neither the name Intel Corporation nor the names of its
 *    contributors may be used to endorse or promote products derived
 *    from this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

/*-
 * Copyright (c) 2007-2010 Damien Bergamini <damien.bergamini@free.fr>
 *
 * Permission to use, copy, modify, and distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
 * ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 * WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
 * ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
 * OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 */

#include "ItlIwm.hpp"
#include <net/ethernet.h>
#include <IOKit/IOCommandGate.h>
#include <net80211/ieee80211_priv.h>
#include "rs.h"
#include <FirmwareStart.hpp>

#if defined(ITL_AWDL_NATIVE)
#include <AWDLIwmTx.hpp>
#endif

#if defined(ITL_AWDL_NATIVE) && defined(AIRPORT_VTD)
extern IOReturn itlAWDLIwmBuildSyncProbe(IOEthernetController *, mbuf_t *, uint64_t, uint8_t);
extern IOReturn itlAWDLIwmBuildRocSync(IOEthernetController *, mbuf_t *, uint64_t, uint8_t, uint64_t,
                                       uint8_t, uint8_t, const uint8_t *);
extern IOReturn itlAWDLBuildTransmit(IOEthernetController *, mbuf_t *);
extern volatile uint32_t itlAWDLSelfMetric, itlAWDLSelfCounter, itlAWDLSelfKnown;
extern volatile uint32_t itlAWDLSelfElectionId, itlAWDLSelfElectionIdKnown;
extern volatile int32_t itlAWDLElectionRssiFromMacOS;
extern ItlAWDL::MacOSElectionChoice itlAWDLMacChoice;
extern volatile uint32_t itlAWDLMacChoiceVersion;
extern volatile uint32_t itlAWDLUmiPending, itlAWDLUmiGo;
extern volatile uint32_t itlAWDLSyncOn;
extern void itlAWDLUmiTxResult(IOEthernetController *, const uint8_t *peer, bool acked);
extern unsigned itlAWDLTransmitQueued(IOEthernetController *);
extern bool itlAWDLServiceTransmit(IOEthernetController *);
#endif

namespace {
// LLuptak PR #729 architecture: AWDL non-aggregated traffic (action/group and
// the normal monitor path) stays on monitor station queue 17. BA aggregation
// moves to a dedicated peer station (sta_id 3) and DQA queue 10 / TID 0, the
// same combination that works on Windows 8086:A370.
constexpr int kAwdlBaTid = 7;
constexpr int kIwmAwdlTxQueue = IWM_FIRST_AGG_TX_QUEUE + 6;
constexpr int kIwmAwdlAggQueue = IWM_FIRST_AGG_TX_QUEUE + kAwdlBaTid;
#if defined(ITL_AWDL_NATIVE) && defined(AIRPORT_VTD)
static_assert(ItlAWDL::kIwmRateMcsHtMsk == RATE_MCS_HT_MSK, "HT mask mismatch");
static_assert(ItlAWDL::kIwmRateMcsVhtMsk == RATE_MCS_VHT_MSK, "VHT mask mismatch");
static_assert(ItlAWDL::kIwmRateMcsChanWidth20 == RATE_MCS_CHAN_WIDTH_20, "BW20 mismatch");
static_assert(ItlAWDL::kIwmRateMcsChanWidth80 == RATE_MCS_CHAN_WIDTH_80, "BW80 mismatch");
static_assert(ItlAWDL::kIwmRateMcsSgiMsk == RATE_MCS_SGI_MSK, "SGI mask mismatch");
static_assert(ItlAWDL::kIwmRateMcsAntPos == IWM_RATE_MCS_ANT_POS, "ANT pos mismatch");
static_assert(ItlAWDL::kIwmRateMcsAntAbMsk == IWM_RATE_MCS_ANT_AB_MSK, "ANT AB mismatch");
static_assert(ItlAWDL::kIwmRateMcsLdpcMsk == RATE_MCS_LDPC_MSK, "LDPC mask mismatch");
static_assert(ItlAWDL::kIwmRateVhtNssPos == RATE_VHT_MCS_NSS_POS, "VHT NSS pos mismatch");
static_assert(ItlAWDL::kIwmStaFlgAggMpduDens2Us == IWM_STA_FLG_AGG_MPDU_DENS_2US, "DENS 2us mismatch");
static_assert(ItlAWDL::kIwmStaFlgAggMpduDens4Us == IWM_STA_FLG_AGG_MPDU_DENS_4US, "DENS 4us mismatch");
static_assert(ItlAWDL::kIwmStaFlgAggMpduDens8Us == IWM_STA_FLG_AGG_MPDU_DENS_8US, "DENS 8us mismatch");
static_assert(ItlAWDL::kIwmStaFlgAggMpduDens16Us == IWM_STA_FLG_AGG_MPDU_DENS_16US, "DENS 16us mismatch");
static_assert(ItlAWDL::kIwmLqSsStbc1ssAllowed == LQ_SS_STBC_1SS_ALLOWED, "LQ STBC 1SS mismatch");
static_assert(ItlAWDL::kIwmLqSsParamsValid == LQ_SS_PARAMS_VALID, "LQ SS params valid mismatch");
#endif
// D8: 64 was starving A-MPDU formation - the firmware sends each frame as soon
// as it arrives, so 8 frames/2 ms never left more than one or two MPDUs queued
// for one aggregate. 192 keeps a real backlog in the ring (ring is 256) so the
// firmware can pack 8-16 MPDUs per A-MPDU instead of per-frame SIFS+ACK overhead.
constexpr int kIwmAwdlTxWindow = 192;
constexpr int kIwmAwdlAggTxWindow = 128;
constexpr uint64_t kIwmAwdlTxTimeoutUS = 2000000;

uint64_t iwmAwdlTxUptimeUS()
{
    uint64_t uptime, ns;
    clock_get_uptime(&uptime);
    absolutetime_to_nanoseconds(uptime, &ns);
    return ns / 1000;
}
}

#ifdef IWM_DEBUG
int iwm_debug = 1;
#endif

int ItlIwm::
iwm_is_valid_channel(uint16_t ch_id)
{
    if (ch_id <= 14 ||
        (36 <= ch_id && ch_id <= 64 && ch_id % 4 == 0) ||
        (100 <= ch_id && ch_id <= 140 && ch_id % 4 == 0) ||
        (145 <= ch_id && ch_id <= 165 && ch_id % 4 == 1))
        return 1;
    return 0;
}

uint8_t ItlIwm::
iwm_ch_id_to_ch_index(uint16_t ch_id)
{
    if (!iwm_is_valid_channel(ch_id))
        return 0xff;
    
    if (ch_id <= 14)
        return ch_id - 1;
    if (ch_id <= 64)
        return (ch_id + 20) / 4;
    if (ch_id <= 140)
        return (ch_id - 12) / 4;
    return (ch_id - 13) / 4;
}


uint16_t ItlIwm::
iwm_channel_id_to_papd(uint16_t ch_id)
{
    if (!iwm_is_valid_channel(ch_id))
        return 0xff;
    
    if (1 <= ch_id && ch_id <= 14)
        return 0;
    if (36 <= ch_id && ch_id <= 64)
        return 1;
    if (100 <= ch_id && ch_id <= 140)
        return 2;
    return 3;
}

uint16_t ItlIwm::
iwm_channel_id_to_txp(struct iwm_softc *sc, uint16_t ch_id)
{
    struct iwm_phy_db *phy_db = &sc->sc_phy_db;
    struct iwm_phy_db_chg_txp *txp_chg;
    int i;
    uint8_t ch_index = iwm_ch_id_to_ch_index(ch_id);
    
    if (ch_index == 0xff)
        return 0xff;
    
    for (i = 0; i < IWM_NUM_TXP_CH_GROUPS; i++) {
        txp_chg = (struct iwm_phy_db_chg_txp *)phy_db->calib_ch_group_txp[i].data;
        if (!txp_chg)
            return 0xff;
        /*
         * Looking for the first channel group the max channel
         * of which is higher than the requested channel.
         */
        if (le16toh(txp_chg->max_channel_idx) >= ch_index)
            return i;
    }
    return 0xff;
}

int ItlIwm::
iwm_mimo_enabled(struct iwm_softc *sc)
{
   struct ieee80211com *ic = &sc->sc_ic;

   return !sc->sc_nvm.sku_cap_mimo_disable &&
       (ic->ic_userflags & IEEE80211_F_NOMIMO) == 0;
}

void ItlIwm::
iwm_init_channel_map(struct iwm_softc *sc, const uint16_t * const nvm_ch_flags,
                     const uint8_t *nvm_channels, size_t nchan)
{
    struct ieee80211com *ic = &sc->sc_ic;
    struct iwm_nvm_data *data = &sc->sc_nvm;
    int ch_idx;
    struct ieee80211_channel *channel;
    uint16_t ch_flags;
    int is_5ghz;
    int flags, hw_value;
    
    for (ch_idx = 0; ch_idx < nchan; ch_idx++) {
        ch_flags = le16_to_cpup(nvm_ch_flags + ch_idx);
        
        if (ch_idx >= IWM_NUM_2GHZ_CHANNELS &&
            !data->sku_cap_band_52GHz_enable)
            ch_flags &= ~IWM_NVM_CHANNEL_VALID;

#if defined(ITL_AWDL_NATIVE) && defined(AIRPORT_VTD)
        sc->sc_awdl_nvm_flags[nvm_channels[ch_idx]] = ch_flags;
#endif
        
        if (!(ch_flags & IWM_NVM_CHANNEL_VALID))
            continue;
        
        if (ch_flags & IWM_NVM_CHANNEL_160MHZ)
            data->vht160_supported = true;
        
        hw_value = nvm_channels[ch_idx];
        channel = &ic->ic_channels[hw_value];
        
        is_5ghz = ch_idx >= IWM_NUM_2GHZ_CHANNELS;
        if (!is_5ghz) {
            flags = IEEE80211_CHAN_2GHZ;
            channel->ic_flags
            = IEEE80211_CHAN_CCK
            | IEEE80211_CHAN_OFDM
            | IEEE80211_CHAN_DYN
            | IEEE80211_CHAN_2GHZ;
        } else {
            flags = IEEE80211_CHAN_5GHZ;
            channel->ic_flags =
            IEEE80211_CHAN_A;
        }
        
        if (!(ch_flags & IWM_NVM_CHANNEL_ACTIVE))
            channel->ic_flags |= IEEE80211_CHAN_PASSIVE;
        
        if (data->sku_cap_11n_enable)
            channel->ic_flags |= IEEE80211_CHAN_HT20;

        if (!is_5ghz && (ch_flags & IWM_NVM_CHANNEL_40MHZ)) {
            if (hw_value <= IWM_LAST_2GHZ_HT_PLUS) {
                channel->ic_flags |= IEEE80211_CHAN_HT40U;
            }
            if (hw_value >= IWM_FIRST_2GHZ_HT_MINUS) {
                channel->ic_flags |= IEEE80211_CHAN_HT40D;
            }
        } else if (ch_flags & IWM_NVM_CHANNEL_40MHZ) {
            if ((ch_idx - IWM_NUM_2GHZ_CHANNELS) % 2 == 0) {
                channel->ic_flags |= IEEE80211_CHAN_HT40U;
            } else {
                channel->ic_flags |= IEEE80211_CHAN_HT40D;
            }
        }

        if (data->sku_cap_11ac_enable) {
            if (ch_flags & IWM_NVM_CHANNEL_80MHZ) {
                channel->ic_flags |= IEEE80211_CHAN_VHT80;
            }
            if (ch_flags & IWM_NVM_CHANNEL_160MHZ) {
                channel->ic_flags |= IEEE80211_CHAN_VHT160;
            }
        }

        if (ch_flags & IWM_NVM_CHANNEL_DFS) {
            channel->ic_flags |= IEEE80211_CHAN_DFS;
        }

        channel->ic_freq = ieee80211_ieee2mhz(hw_value, flags);
    }
}

void ItlIwm::
iwm_setup_ht_rates(struct iwm_softc *sc)
{
    struct ieee80211com *ic = &sc->sc_ic;
    uint8_t rx_ant;
    
    /* TX is supported with the same MCS as RX. */
    ic->ic_tx_mcs_set = IEEE80211_TX_MCS_SET_DEFINED;
    
    memset(ic->ic_sup_mcs, 0, sizeof(ic->ic_sup_mcs));
    ic->ic_sup_mcs[0] = 0xff;        /* MCS 0-7 */
    
    if (sc->support_ldpc)
        ic->ic_htcaps |= IEEE80211_HTCAP_LDPC;
    
    if (!iwm_mimo_enabled(sc))
        return;
    
    rx_ant = iwm_fw_valid_rx_ant(sc);
    if ((rx_ant & IWM_ANT_AB) == IWM_ANT_AB ||
        (rx_ant & IWM_ANT_BC) == IWM_ANT_BC)
        ic->ic_sup_mcs[1] = 0xff;    /* MCS 8-15 */
}

void ItlIwm::
iwm_init_reorder_buffer(struct iwm_reorder_buffer *reorder_buf,
                        uint16_t ssn, uint16_t buf_size)
{
    reorder_buf->head_sn = ssn;
    reorder_buf->num_stored = 0;
    reorder_buf->buf_size = buf_size;
    reorder_buf->last_amsdu = 0;
    reorder_buf->last_sub_index = 0;
    reorder_buf->removed = 0;
    reorder_buf->valid = 0;
    reorder_buf->consec_oldsn_drops = 0;
    reorder_buf->consec_oldsn_ampdu_gp2 = 0;
    reorder_buf->consec_oldsn_prev_drop = 0;
}

void ItlIwm::
iwm_clear_reorder_buffer(struct iwm_softc *sc, struct iwm_rxba_data *rxba)
{
    int i;
    struct iwm_reorder_buffer *reorder_buf = &rxba->reorder_buf;
    struct iwm_reorder_buf_entry *entry;
    
    for (i = 0; i < reorder_buf->buf_size; i++) {
        entry = &rxba->entries[i];
        ml_purge(&entry->frames);
        timerclear(&entry->reorder_time);
    }
    
    reorder_buf->removed = 1;
    timeout_del(&reorder_buf->reorder_timer);
    timeout_free(&reorder_buf->reorder_timer);
    timerclear(&rxba->last_rx);
    timeout_del(&rxba->session_timer);
    timeout_free(&rxba->session_timer);
    rxba->baid = IWM_RX_REORDER_DATA_INVALID_BAID;
}

void ItlIwm::
iwm_rx_ba_session_expired(void *arg)
{
    struct iwm_rxba_data *rxba = (struct iwm_rxba_data *)arg;
    struct iwm_softc *sc = rxba->sc;
    struct ieee80211com *ic = &sc->sc_ic;
    struct ieee80211_node *ni = ic->ic_bss;
    struct timeval now, timeout, expiry;
    int s;
    
    s = splnet();
    if ((sc->sc_flags & IWM_FLAG_SHUTDOWN) == 0 &&
        ic->ic_state == IEEE80211_S_RUN &&
        rxba->baid != IWM_RX_REORDER_DATA_INVALID_BAID) {
        getmicrouptime(&now);
        USEC_TO_TIMEVAL(RX_REORDER_BUF_TIMEOUT_MQ_USEC, &timeout);
        timeradd(&rxba->last_rx, &timeout, &expiry);
        if (timercmp(&now, &expiry, <)) {
            timeout_add_usec(&rxba->session_timer, rxba->timeout);
        } else {
            ic->ic_stats.is_ht_rx_ba_timeout++;
            ieee80211_delba_request(ic, ni,
                                    IEEE80211_REASON_TIMEOUT, 0, rxba->tid);
        }
    }
    splx(s);
}

void ItlIwm::
iwm_reorder_timer_expired(void *arg)
{
    struct mbuf_list ml = MBUF_LIST_INITIALIZER();
    struct iwm_reorder_buffer *buf = (struct iwm_reorder_buffer *)arg;
    struct iwm_rxba_data *rxba = iwm_rxba_data_from_reorder_buf(buf);
    struct iwm_reorder_buf_entry *entries = &rxba->entries[0];
    struct iwm_softc *sc = rxba->sc;
    ItlIwm *that = container_of(sc, ItlIwm, com);
    struct ieee80211com *ic = &sc->sc_ic;
    struct ieee80211_node *ni = ic->ic_bss;
    int i, s;
    uint16_t sn = 0, index = 0;
    int expired = 0;
    int cont = 0;
    struct timeval now, timeout, expiry;
    
    if (!buf->num_stored || buf->removed)
        return;
    
    s = splnet();
    getmicrouptime(&now);
    USEC_TO_TIMEVAL(RX_REORDER_BUF_TIMEOUT_MQ_USEC, &timeout);
    
    for (i = 0; i < buf->buf_size ; i++) {
        index = (buf->head_sn + i) % buf->buf_size;
        
        if (ml_empty(&entries[index].frames)) {
            /*
             * If there is a hole and the next frame didn't expire
             * we want to break and not advance SN.
             */
            cont = 0;
            continue;
        }
        timeradd(&entries[index].reorder_time, &timeout, &expiry);
        if (!cont && timercmp(&now, &expiry, <))
            break;
        
        expired = 1;
        /* continue until next hole after this expired frame */
        cont = 1;
        sn = (buf->head_sn + (i + 1)) & 0xfff;
    }
    
    if (expired) {
        /* SN is set to the last expired frame + 1 */
        that->iwm_release_frames(sc, ni, rxba, buf, sn, &ml);
        if_input(&sc->sc_ic.ic_if, &ml);
        ic->ic_stats.is_ht_rx_ba_window_gap_timeout++;
    } else {
        /*
         * If no frame expired and there are stored frames, index is now
         * pointing to the first unexpired frame - modify reorder timeout
         * accordingly.
         */
        timeout_add_usec(&buf->reorder_timer,
                         RX_REORDER_BUF_TIMEOUT_MQ_USEC);
    }
    
    splx(s);
}

uint8_t ItlIwm::
iwm_num_of_ant(uint8_t mask)
{
    return  !!((mask) & IWM_ANT_A) +
        !!((mask) & IWM_ANT_B) +
        !!((mask) & IWM_ANT_C);
}

void ItlIwm::
iwm_setup_vht_rates(struct iwm_softc *sc)
{
    struct ieee80211com *ic = &sc->sc_ic;
    uint8_t rx_ant, tx_ant;
    unsigned int max_ampdu_exponent = IEEE80211_VHTCAP_MAX_AMPDU_1024K;
    
    if (ic->ic_userflags & IEEE80211_F_NOVHT)
        return;
    
    /* enable 11ac support */
    ic->ic_flags |= IEEE80211_F_VHTON;
    
    rx_ant = iwm_num_of_ant(iwm_fw_valid_rx_ant(sc));
    tx_ant = iwm_num_of_ant(iwm_fw_valid_tx_ant(sc));
    
    ic->ic_vhtcaps = IEEE80211_VHTCAP_SHORT_GI_80 |
    IEEE80211_VHTCAP_RXSTBC_1 |
    IEEE80211_VHTCAP_SU_BEAMFORMEE_CAPABLE |
    3 << IEEE80211_VHTCAP_BEAMFORMEE_STS_SHIFT |
    max_ampdu_exponent <<
    IEEE80211_VHTCAP_MAX_A_MPDU_LENGTH_EXPONENT_SHIFT |
    IEEE80211_VHTCAP_MU_BEAMFORMEE_CAPABLE;
    
    if (sc->sc_nvm.vht160_supported)
    ic->ic_vhtcaps |= IEEE80211_VHTCAP_SUPP_CHAN_WIDTH_160MHZ |
            IEEE80211_VHTCAP_SHORT_GI_160;
    
    if (sc->support_ldpc)
        ic->ic_vhtcaps |= IEEE80211_VHTCAP_RXLDPC;
    if (!iwm_mimo_enabled(sc)) {
        rx_ant = 1;
        tx_ant = 1;
    }
    
    if (tx_ant > 1)
        ic->ic_vhtcaps |= IEEE80211_VHTCAP_TXSTBC;
    else
        ic->ic_vhtcaps |= IEEE80211_VHTCAP_TX_ANTENNA_PATTERN;
    
    ic->ic_vht_rx_mcs_map =
    htole16(IEEE80211_VHT_MCS_SUPPORT_0_9 << 0 |
            IEEE80211_VHT_MCS_SUPPORT_0_9 << 2 |
            IEEE80211_VHT_MCS_NOT_SUPPORTED << 4 |
            IEEE80211_VHT_MCS_NOT_SUPPORTED << 6 |
            IEEE80211_VHT_MCS_NOT_SUPPORTED << 8 |
            IEEE80211_VHT_MCS_NOT_SUPPORTED << 10 |
            IEEE80211_VHT_MCS_NOT_SUPPORTED << 12 |
            IEEE80211_VHT_MCS_NOT_SUPPORTED << 14);
    if (rx_ant == 1) {
        ic->ic_vhtcaps |= IEEE80211_VHTCAP_RX_ANTENNA_PATTERN;
        /* this works because NOT_SUPPORTED == 3 */
        ic->ic_vht_rx_mcs_map |=
            htole16(IEEE80211_VHT_MCS_NOT_SUPPORTED << 2);
    }
    ic->ic_vht_tx_mcs_map = ic->ic_vht_rx_mcs_map;
    ic->ic_vht_tx_highest = ic->ic_vht_rx_highest = 0;

    memset(ic->ic_vht_sup_mcs, 0, sizeof(ic->ic_vht_sup_mcs));
    ic->ic_vht_sup_mcs[0] = 0x03FF;        /* MCS 0-9 */
    
    if (!iwm_mimo_enabled(sc))
        return;
    
    ic->ic_vht_sup_mcs[1] = 0x03FF;         /* MCS 0-9 */
}

#define IWM_MAX_RX_BA_SESSIONS 16

int ItlIwm::
iwm_sta_rx_agg(struct iwm_softc *sc, struct ieee80211_node *ni, uint8_t tid,
               uint16_t ssn, uint16_t winsize, int timeout_val, int start)
{
    struct ieee80211com *ic = &sc->sc_ic;
    struct iwm_add_sta_cmd cmd;
    struct iwm_node *in = (struct iwm_node *)ni;
    int err, s;
    uint32_t status;
    size_t cmdsize;
    struct iwm_rxba_data *rxba = NULL;
    uint8_t baid = 0;
    
    s = splnet();
    
    if (start && sc->sc_rx_ba_sessions >= IWM_MAX_RX_BA_SESSIONS) {
        ieee80211_addba_req_refuse(ic, ni, tid);
        splx(s);
        return 0;
    }
    
    memset(&cmd, 0, sizeof(cmd));
    
    cmd.sta_id = IWM_STATION_ID;
    cmd.mac_id_n_color
    = htole32(IWM_FW_CMD_ID_AND_COLOR(in->in_id, in->in_color));
    cmd.add_modify = IWM_STA_MODE_MODIFY;
    
    if (start) {
        cmd.add_immediate_ba_tid = (uint8_t)tid;
        cmd.add_immediate_ba_ssn = ssn;
        cmd.rx_ba_window = winsize;
    } else {
        cmd.remove_immediate_ba_tid = (uint8_t)tid;
    }
    cmd.modify_mask = start ? IWM_STA_MODIFY_ADD_BA_TID :
    IWM_STA_MODIFY_REMOVE_BA_TID;
    
    status = IWM_ADD_STA_SUCCESS;
    if (isset(sc->sc_ucode_api, IWM_UCODE_TLV_API_STA_TYPE))
        cmdsize = sizeof(cmd);
    else
        cmdsize = sizeof(struct iwm_add_sta_cmd_v7);
    err = iwm_send_cmd_pdu_status(sc, IWM_ADD_STA, cmdsize, &cmd,
                                  &status);
    if (!err && (status & IWM_ADD_STA_STATUS_MASK) != IWM_ADD_STA_SUCCESS)
        err = EIO;
    if (err) {
        if (start)
            ieee80211_addba_req_refuse(ic, ni, tid);
        splx(s);
        return err;
    }
    
    if (sc->sc_mqrx_supported) {
        /* Deaggregation is done in hardware. */
        if (start) {
            if (!(status & IWM_ADD_STA_BAID_VALID_MASK)) {
                ieee80211_addba_req_refuse(ic, ni, tid);
                splx(s);
                return EIO;
            }
            baid = (status & IWM_ADD_STA_BAID_MASK) >>
            IWM_ADD_STA_BAID_SHIFT;
            if (baid == IWM_RX_REORDER_DATA_INVALID_BAID ||
                baid >= nitems(sc->sc_rxba_data)) {
                ieee80211_addba_req_refuse(ic, ni, tid);
                splx(s);
                return EIO;
            }
            rxba = &sc->sc_rxba_data[baid];
            if (rxba->baid != IWM_RX_REORDER_DATA_INVALID_BAID) {
                ieee80211_addba_req_refuse(ic, ni, tid);
                splx(s);
                return 0;
            }
            rxba->sta_id = IWM_STATION_ID;
            rxba->tid = tid;
            rxba->baid = baid;
            rxba->timeout = timeout_val;
            getmicrouptime(&rxba->last_rx);
            iwm_init_reorder_buffer(&rxba->reorder_buf, ssn,
                                    winsize);
            if (timeout_val != 0) {
                struct ieee80211_rx_ba *ba;
                timeout_add_usec(&rxba->session_timer,
                                 timeout_val);
                /* XXX disable net80211's BA timeout handler */
                ba = &ni->ni_rx_ba[tid];
                ba->ba_timeout_val = 0;
            }
        } else {
            int i;
            for (i = 0; i < nitems(sc->sc_rxba_data); i++) {
                rxba = &sc->sc_rxba_data[i];
                if (rxba->baid ==
                    IWM_RX_REORDER_DATA_INVALID_BAID)
                    continue;
                if (rxba->tid != tid)
                    continue;
                iwm_clear_reorder_buffer(sc, rxba);
                break;
            }
        }
    }
    
    if (start) {
        sc->sc_rx_ba_sessions++;
        ieee80211_addba_req_accept(ic, ni, tid);
    } else if (sc->sc_rx_ba_sessions > 0)
        sc->sc_rx_ba_sessions--;
    
    splx(s);
    return 0;
}

int ItlIwm::
iwm_sta_tx_agg(struct iwm_softc *sc, struct ieee80211_node *ni, uint8_t tid, uint8_t qid, uint16_t ssn, int start)
{
    struct iwm_add_sta_cmd cmd;
    struct iwm_node *in = (struct iwm_node *)ni;
    int err = 0;
    uint32_t status;
    size_t cmdsize;

    if (tid >= IWM_MAX_TID_COUNT)
        return EINVAL;
    if (!start) {
        /* Stop admitting frames before waiting for the firmware to drain DMA.
         * The command wait must stay outside the workloop gate. */
        getMainCommandGate()->runAction([](OSObject *, void *arg0, void *arg1,
            void *, void *) -> IOReturn {
            auto sc = static_cast<struct iwm_softc *>(arg0);
            unsigned tid = static_cast<unsigned>(reinterpret_cast<uintptr_t>(arg1));
            sc->agg_tid_disable |= (1 << tid);
            return kIOReturnSuccess;
        }, sc, reinterpret_cast<void *>(static_cast<uintptr_t>(tid)));
        int generation = sc->sc_generation;
        err = iwm_flush_tx_path(sc, 1 << (IWM_FIRST_AGG_TX_QUEUE + tid));
        if (err)
            return err;
        if (generation != sc->sc_generation)
            return ENXIO;
    }

    memset(&cmd, 0, sizeof(cmd));

    cmd.mac_id_n_color = htole32(IWM_FW_CMD_ID_AND_COLOR(in->in_id, in->in_color));
    cmd.sta_id = IWM_STATION_ID;
    cmd.add_modify = IWM_STA_MODE_MODIFY;
    cmd.modify_mask = (IWM_STA_MODIFY_QUEUES | IWM_STA_MODIFY_TID_DISABLE_TX);
    cmd.tfd_queue_msk = htole32(sc->agg_queue_mask);
    cmd.tid_disable_tx = htole16(sc->agg_tid_disable);

    if (isset(sc->sc_ucode_api, IWM_UCODE_TLV_API_STA_TYPE))
        cmdsize = sizeof(cmd);
    else
        cmdsize = sizeof(struct iwm_add_sta_cmd_v7);

    status = IWM_ADD_STA_SUCCESS;
    err = iwm_send_cmd_pdu_status(sc, IWM_ADD_STA, cmdsize, &cmd,
                                  &status);

    XYLog("%s tx agg %s. err=%d status=%d, mask_status=%d\n", __FUNCTION__, err ? "failed" : "done", err, status, (status & IWM_ADD_STA_STATUS_MASK));
    
    return err || ((status & IWM_ADD_STA_STATUS_MASK) != IWM_ADD_STA_SUCCESS);
}

void ItlIwm::
iwm_set_hw_address_8000(struct iwm_softc *sc, struct iwm_nvm_data *data,
                        const uint16_t *mac_override, const uint16_t *nvm_hw)
{
    const uint8_t *hw_addr;
    
    if (mac_override) {
        static const uint8_t reserved_mac[] = {
            0x02, 0xcc, 0xaa, 0xff, 0xee, 0x00
        };
        
        hw_addr = (const uint8_t *)(mac_override +
                                    IWM_MAC_ADDRESS_OVERRIDE_8000);
        
        /*
         * Store the MAC address from MAO section.
         * No byte swapping is required in MAO section
         */
        memcpy(data->hw_addr, hw_addr, ETHER_ADDR_LEN);
        
        /*
         * Force the use of the OTP MAC address in case of reserved MAC
         * address in the NVM, or if address is given but invalid.
         */
        if (memcmp(reserved_mac, hw_addr, ETHER_ADDR_LEN) != 0 &&
            (memcmp(etherbroadcastaddr, data->hw_addr,
                    sizeof(etherbroadcastaddr)) != 0) &&
            (memcmp(etheranyaddr, data->hw_addr,
                    sizeof(etheranyaddr)) != 0) &&
            !ETHER_IS_MULTICAST(data->hw_addr))
            return;
    }
    
    if (nvm_hw) {
        /* Read the mac address from WFMP registers. */
        uint32_t mac_addr0, mac_addr1;
        
        if (!iwm_nic_lock(sc))
            goto out;
        mac_addr0 = htole32(iwm_read_prph(sc, IWM_WFMP_MAC_ADDR_0));
        mac_addr1 = htole32(iwm_read_prph(sc, IWM_WFMP_MAC_ADDR_1));
        iwm_nic_unlock(sc);
        
        hw_addr = (const uint8_t *)&mac_addr0;
        data->hw_addr[0] = hw_addr[3];
        data->hw_addr[1] = hw_addr[2];
        data->hw_addr[2] = hw_addr[1];
        data->hw_addr[3] = hw_addr[0];
        
        hw_addr = (const uint8_t *)&mac_addr1;
        data->hw_addr[4] = hw_addr[1];
        data->hw_addr[5] = hw_addr[0];
        
        return;
    }
out:
    XYLog("%s: mac address not found\n", DEVNAME(sc));
    memset(data->hw_addr, 0, sizeof(data->hw_addr));
}

/*
 * RSSI values are reported by the FW as positive values - need to negate
 * to obtain their dBM.  Account for missing antennas by replacing 0
 * values by -256dBm: practically 0 power and a non-feasible 8 bit value.
 */
int ItlIwm::
iwm_get_signal_strength(struct iwm_softc *sc, struct ieee80211_rx_status *rx_status, struct iwm_rx_phy_info *phy_info)
{
    int energy_a, energy_b, energy_c, max_energy;
    uint32_t val;
    
    val = le32toh(phy_info->non_cfg_phy[IWM_RX_INFO_ENERGY_ANT_ABC_IDX]);
    energy_a = (val & IWM_RX_INFO_ENERGY_ANT_A_MSK) >>
    IWM_RX_INFO_ENERGY_ANT_A_POS;
    energy_a = energy_a ? -energy_a : -256;
    energy_b = (val & IWM_RX_INFO_ENERGY_ANT_B_MSK) >>
    IWM_RX_INFO_ENERGY_ANT_B_POS;
    energy_b = energy_b ? -energy_b : -256;
    energy_c = (val & IWM_RX_INFO_ENERGY_ANT_C_MSK) >>
    IWM_RX_INFO_ENERGY_ANT_C_POS;
    energy_c = energy_c ? -energy_c : -256;
    max_energy = MAX(energy_a, energy_b);
    max_energy = MAX(max_energy, energy_c);
    
    rx_status->signal = max_energy;
    rx_status->chains = (le16toh(phy_info->phy_flags) &
                IWM_RX_RES_PHY_FLAGS_ANTENNA)
                    >> IWM_RX_RES_PHY_FLAGS_ANTENNA_POS;
    rx_status->chain_signal[0] = energy_a;
    rx_status->chain_signal[1] = energy_b;
    rx_status->chain_signal[2] = energy_c;
    
    return max_energy;
}

int ItlIwm::
iwm_rxmq_get_signal_strength(struct iwm_softc *sc, struct ieee80211_rx_status *rx_status, uint32_t rate_n_flags,
                             struct iwm_rx_mpdu_desc *desc)
{
    int energy_a, energy_b;
    
    energy_a = desc->v1.energy_a;
    energy_b = desc->v1.energy_b;
    energy_a = energy_a ? -energy_a : -256;
    energy_b = energy_b ? -energy_b : -256;
    rx_status->signal = MAX(energy_a, energy_b);
    rx_status->chains = (rate_n_flags & RATE_MCS_ANT_AB_MSK) >> RATE_MCS_ANT_POS;
    rx_status->chain_signal[0] = energy_a;
    rx_status->chain_signal[1] = energy_b;
    rx_status->chain_signal[2] = S8_MIN;
    
    return rx_status->signal;
}

/*
 * Retrieve the average noise (in dBm) among receivers.
 */
int ItlIwm::
iwm_get_noise(const struct iwm_statistics_rx_non_phy *stats)
{
    int i, total, nbant, noise;
    
    total = nbant = noise = 0;
    for (i = 0; i < 3; i++) {
        noise = letoh32(stats->beacon_silence_rssi[i]) & 0xff;
        if (noise) {
            total += noise;
            nbant++;
        }
    }
    
    /* There should be at least one antenna but check anyway. */
    return (nbant == 0) ? -127 : (total / nbant) - 107;
}

int ItlIwm::
iwm_ccmp_decap(struct iwm_softc *sc, mbuf_t m, struct ieee80211_node *ni,
               struct ieee80211_rxinfo *rxi)
{
    struct ieee80211com *ic = &sc->sc_ic;
    struct ieee80211_key *k = &ni->ni_pairwise_key;
    struct ieee80211_frame *wh;
    uint64_t pn, *prsc;
    uint8_t *ivp;
    uint8_t tid;
    int hdrlen, hasqos;
    
    wh = mtod(m, struct ieee80211_frame *);
    hdrlen = ieee80211_get_hdrlen(wh);
    ivp = (uint8_t *)wh + hdrlen;
    
    /* Check that ExtIV bit is set. */
    if (!(ivp[3] & IEEE80211_WEP_EXTIV))
        return 1;
    
    hasqos = ieee80211_has_qos(wh);
    tid = hasqos ? ieee80211_get_qos(wh) & IEEE80211_QOS_TID : 0;
    prsc = &k->k_rsc[tid];
    
    /* Extract the 48-bit PN from the CCMP header. */
    pn = (uint64_t)ivp[0]       |
    (uint64_t)ivp[1] <<  8 |
    (uint64_t)ivp[4] << 16 |
    (uint64_t)ivp[5] << 24 |
    (uint64_t)ivp[6] << 32 |
    (uint64_t)ivp[7] << 40;
    if (rxi->rxi_flags & IEEE80211_RXI_HWDEC_SAME_PN) {
        if (pn < *prsc) {
            ic->ic_stats.is_ccmp_replays++;
            return 1;
        }
    } else if (pn <= *prsc) {
        ic->ic_stats.is_ccmp_replays++;
        return 1;
    }
    /* Last seen packet number is updated in ieee80211_inputm(). */
    
    /*
     * Some firmware versions strip the MIC, and some don't. It is not
     * clear which of the capability flags could tell us what to expect.
     * For now, keep things simple and just leave the MIC in place if
     * it is present.
     *
     * The IV will be stripped by ieee80211_inputm().
     */
    return 0;
}

int ItlIwm::
iwm_rx_hwdecrypt(struct iwm_softc *sc, mbuf_t m, uint32_t rx_pkt_status,
                 struct ieee80211_rxinfo *rxi)
{
    struct ieee80211com *ic = &sc->sc_ic;
    struct _ifnet *ifp = IC2IFP(ic);
    struct ieee80211_frame *wh;
    struct ieee80211_node *ni;
    int ret = 0;
    uint8_t type, subtype;
    
    wh = mtod(m, struct ieee80211_frame *);
    
    type = wh->i_fc[0] & IEEE80211_FC0_TYPE_MASK;
    if (type == IEEE80211_FC0_TYPE_CTL)
        return 0;
    
    subtype = wh->i_fc[0] & IEEE80211_FC0_SUBTYPE_MASK;
    if (ieee80211_has_qos(wh) && (subtype & IEEE80211_FC0_SUBTYPE_NODATA))
        return 0;
    
    if (IEEE80211_IS_MULTICAST(wh->i_addr1) ||
        !(wh->i_fc[1] & IEEE80211_FC1_PROTECTED))
        return 0;
    
    ni = ieee80211_find_rxnode(ic, wh);
    /* Handle hardware decryption. */
    if ((ni->ni_flags & IEEE80211_NODE_RXPROT) &&
        ni->ni_pairwise_key.k_cipher == IEEE80211_CIPHER_CCMP) {
        if ((rx_pkt_status & IWM_RX_MPDU_RES_STATUS_SEC_ENC_MSK) !=
            IWM_RX_MPDU_RES_STATUS_SEC_CCM_ENC) {
            ic->ic_stats.is_ccmp_dec_errs++;
            ret = 1;
            goto out;
        }
        /* Check whether decryption was successful or not. */
        if ((rx_pkt_status &
             (IWM_RX_MPDU_RES_STATUS_DEC_DONE |
              IWM_RX_MPDU_RES_STATUS_MIC_OK)) !=
            (IWM_RX_MPDU_RES_STATUS_DEC_DONE |
             IWM_RX_MPDU_RES_STATUS_MIC_OK)) {
            ic->ic_stats.is_ccmp_dec_errs++;
            ret = 1;
            goto out;
        }
        rxi->rxi_flags |= IEEE80211_RXI_HWDEC;
    }
out:
    if (ret)
        ifp->netStat->inputErrors++;
    ieee80211_release_node(ic, ni);
    return ret;
}

void ItlIwm::
iwm_rx_frame(struct iwm_softc *sc, mbuf_t m, int chanidx,
             uint32_t rx_pkt_status, int is_shortpre, int rate_n_flags,
             uint32_t device_timestamp, struct ieee80211_rxinfo *rxi,
             struct mbuf_list *ml)
{
    struct ieee80211com *ic = &sc->sc_ic;
    struct ieee80211_frame *wh;
    struct ieee80211_node *ni;
    struct _ifnet *ifp = IC2IFP(ic);
    
    if (chanidx < 0 || chanidx >= nitems(ic->ic_channels))
        chanidx = ieee80211_chan2ieee(ic, ic->ic_ibss_chan);
    
    wh = mtod(m, struct ieee80211_frame *);
    ni = ieee80211_find_rxnode(ic, wh);
    if ((rxi->rxi_flags & IEEE80211_RXI_HWDEC) &&
        iwm_ccmp_decap(sc, m, ni, rxi) != 0) {
        if (ifp->netStat)
            ifp->netStat->inputErrors++;
        mbuf_freem(m);
        ieee80211_release_node(ic, ni);
        return;
    }
    
#if NBPFILTER > 0
    if (sc->sc_drvbpf != NULL) {
        struct iwm_rx_radiotap_header *tap = &sc->sc_rxtap;
        uint16_t chan_flags;
        
        tap->wr_flags = 0;
        if (is_shortpre)
            tap->wr_flags |= IEEE80211_RADIOTAP_F_SHORTPRE;
        tap->wr_chan_freq =
        htole16(ic->ic_channels[chanidx].ic_freq);
        chan_flags = ic->ic_channels[chanidx].ic_flags;
        if (ic->ic_curmode != IEEE80211_MODE_11N)
            chan_flags &= ~IEEE80211_CHAN_HT;
        tap->wr_chan_flags = htole16(chan_flags);
        tap->wr_dbm_antsignal = (int8_t)rxi->rxi_rssi;
        tap->wr_dbm_antnoise = (int8_t)sc->sc_noise;
        tap->wr_tsft = device_timestamp;
        if (rate_n_flags & IWM_RATE_MCS_HT_MSK) {
            uint8_t mcs = (rate_n_flags &
                           (IWM_RATE_HT_MCS_RATE_CODE_MSK |
                            IWM_RATE_HT_MCS_NSS_MSK));
            tap->wr_rate = (0x80 | mcs);
        } else {
            uint8_t rate = (rate_n_flags &
                            IWM_RATE_LEGACY_RATE_MSK);
            switch (rate) {
                    /* CCK rates. */
                case  10: tap->wr_rate =   2; break;
                case  20: tap->wr_rate =   4; break;
                case  55: tap->wr_rate =  11; break;
                case 110: tap->wr_rate =  22; break;
                    /* OFDM rates. */
                case 0xd: tap->wr_rate =  12; break;
                case 0xf: tap->wr_rate =  18; break;
                case 0x5: tap->wr_rate =  24; break;
                case 0x7: tap->wr_rate =  36; break;
                case 0x9: tap->wr_rate =  48; break;
                case 0xb: tap->wr_rate =  72; break;
                case 0x1: tap->wr_rate =  96; break;
                case 0x3: tap->wr_rate = 108; break;
                    /* Unknown rate: should not happen. */
                default:  tap->wr_rate =   0;
            }
        }
        
        bpf_mtap_hdr(sc->sc_drvbpf, tap, sc->sc_rxtap_len,
                     m, BPF_DIRECTION_IN);
    }
#endif
    ieee80211_inputm(IC2IFP(ic), m, ni, rxi, ml);
    ieee80211_release_node(ic, ni);
}

#define IWM_AGG_TX_STATE_(x) case IWM_AGG_TX_STATE_ ## x: return #x
static const char *iwm_get_agg_tx_status(u16 status)
{
    switch (status & IWM_AGG_TX_STATE_STATUS_MSK) {
    IWM_AGG_TX_STATE_(TRANSMITTED);
    IWM_AGG_TX_STATE_(UNDERRUN);
    IWM_AGG_TX_STATE_(BT_PRIO);
    IWM_AGG_TX_STATE_(FEW_BYTES);
    IWM_AGG_TX_STATE_(ABORT);
    IWM_AGG_TX_STATE_(TX_ON_AIR_DROP);
    IWM_AGG_TX_STATE_(LAST_SENT_TRY_CNT);
    IWM_AGG_TX_STATE_(LAST_SENT_BT_KILL);
    IWM_AGG_TX_STATE_(SCD_QUERY);
    IWM_AGG_TX_STATE_(TEST_BAD_CRC32);
    IWM_AGG_TX_STATE_(RESPONSE);
    IWM_AGG_TX_STATE_(DUMP_TX);
    IWM_AGG_TX_STATE_(DELAY_TX);
    }

    return "UNKNOWN";
}

#define IEEE80211_TX_MAX_RATES    4

static int ieee80211_tx_get_rates(struct iwm_softc *sc,
                  struct ieee80211_tx_info *info,
                  int *retry_count)
{
    int count = -1;
    int i;
    int max_report_rates = 1;

    for (i = 0; i < IEEE80211_TX_MAX_RATES; i++) {
        if ((info->flags & IEEE80211_TX_CTL_AMPDU) &&
            !(info->flags & IEEE80211_TX_STAT_AMPDU)) {
            /* just the first aggr frame carry status info */
            info->status.rates[i].idx = -1;
            info->status.rates[i].count = 0;
            break;
        } else if (info->status.rates[i].idx < 0) {
            break;
        } else if (i >= max_report_rates) {
            /* the HW cannot have attempted that rate */
            info->status.rates[i].idx = -1;
            info->status.rates[i].count = 0;
            break;
        }

        count += info->status.rates[i].count;
    }

    if (count < 0)
        count = 0;

    *retry_count = count;
    return i - 1;
}

void ieee80211_tx_status(struct iwm_softc *sc, struct ieee80211_tx_info *info, int tid, uint16_t fc, int ssn)
{
    struct _ifnet *ifp = &sc->sc_ic.ic_ac.ac_if;
    int rates_idx, retry_count;
    
    if (!info)
        return;
    
    rates_idx = ieee80211_tx_get_rates(sc, info, &retry_count);
    
    rs_drv_mac80211_tx_status(sc, sc->sc_ic.ic_bss, info, tid, fc, ssn);
    if (!(info->flags & IEEE80211_TX_CTL_HW_80211_ENCAP) &&
        (info->flags & IEEE80211_TX_STAT_AMPDU_NO_BACK) &&
        (ieee80211_is_data_qos(fc)))
        ifp->netStat->outputErrors++;
}

/* A delayed completion must not wrap through the ring and reclaim new TX. */
static bool
iwm_txq_advance_valid(const struct iwm_tx_ring *ring, int idx)
{
    if (idx < 0 || idx >= IWM_TX_RING_COUNT)
        return false;
    unsigned pending = (ring->cur - ring->tail + IWM_TX_RING_COUNT) % IWM_TX_RING_COUNT;
    unsigned advance = (idx - ring->tail + IWM_TX_RING_COUNT) % IWM_TX_RING_COUNT;
    return advance <= pending;
}

void ItlIwm::
iwm_ampdu_txq_advance(struct iwm_softc *sc, struct iwm_tx_ring *ring, int idx)
{
    if (!getMainWorkLoop()->inGate()) {
        getMainCommandGate()->runAction([](OSObject *, void *arg0, void *arg1,
            void *arg2, void *) -> IOReturn {
            auto sc = static_cast<struct iwm_softc *>(arg0);
            auto that = container_of(sc, ItlIwm, com);
            that->iwm_ampdu_txq_advance(sc, static_cast<struct iwm_tx_ring *>(arg1), static_cast<int>(reinterpret_cast<intptr_t>(arg2)));
            return kIOReturnSuccess;
        }, sc, ring, reinterpret_cast<void *>(static_cast<intptr_t>(idx)));
        return;
    }
    /* -1 means drain: sample cur after acquiring the gate. */
    if (idx == -1)
        idx = ring->cur;
    if (!iwm_txq_advance_valid(ring, idx))
        return;
    struct iwm_tx_data *txd;

    while (ring->tail != idx) {
        txd = &ring->data[ring->tail];
        if (txd->m != NULL) {
            if (ring->qid < IWM_FIRST_AGG_TX_QUEUE)
                DPRINTF(("%s: missed Tx completion: tail=%d "
                         "idx=%d\n", __func__, ring->tail, idx));
            iwm_reset_sched(sc, ring->qid, ring->tail, IWM_STATION_ID);
            iwm_txd_done(sc, txd);
            ring->queued--;
        }
        ring->tail = (ring->tail + 1) % IWM_TX_RING_COUNT;
    }
}

void ItlIwm::
iwm_ampdu_rate_control(struct iwm_softc *sc, struct ieee80211_node *ni,
    struct iwm_tx_ring *ring, uint16_t seq, uint16_t ssn, struct ieee80211_tx_info *tx_info, int tid, uint32_t rate_n_flags)
{
    int idx, end_idx;
    struct iwm_tx_ba *tid_data = &sc->sc_tx_ba[tid];
    int freed = 0;
    bool rs_update = false;

    /* pack lq color from tid_data along the reduced txp */
    tx_info->status.status_driver_data[0] =
        RS_DRV_DATA_PACK(tid_data->lq_color,
                 tx_info->status.status_driver_data[0]);
    tx_info->status.status_driver_data[1] = (void *)(uintptr_t)rate_n_flags;
    /*
    * Update Tx rate statistics for A-MPDUs before firmware's BA window.
    */
    idx = IWM_AGG_SSN_TO_TXQ_IDX(seq);
    end_idx = IWM_AGG_SSN_TO_TXQ_IDX(ssn);
    while (idx != end_idx) {
        struct iwm_tx_data *txdata = &ring->data[idx];
        struct ieee80211_tx_info *info = &txdata->info;

        if (txdata->m != NULL) {
            rs_update = true;
            
            memset(&info->status, 0, sizeof(info->status));
            /* Packet was transmitted successfully, failures come as single
             * frames because before failing a frame the firmware transmits
             * it without aggregation at least once.
             */
            info->flags |= IEEE80211_TX_STAT_ACK;
            
            if (ieee80211_is_data_qos(txdata->fc))
                freed++;
            else
                WARN_ON_ONCE(tid != IWL_MAX_TID_COUNT);
            
            /* this is the first skb we deliver in this batch */
            /* put the rate scaling data there */
            if (freed == 1) {
                info->flags |= IEEE80211_TX_STAT_AMPDU;
                memcpy(&info->status, &tx_info->status,
                       sizeof(tx_info->status));
                iwl_mvm_hwrate_to_tx_status(rate_n_flags, info);
            }
            
            ieee80211_tx_status(sc, info, tid, txdata->fc, ssn);
        }

        idx = (idx + 1) % IWM_TX_RING_COUNT;
    }
    
    /* We got a BA notif with 0 acked or scd_ssn didn't progress which is
     * possible (i.e. first MPDU in the aggregation wasn't acked)
     * Still it's important to update RS about sent vs. acked.
     */
    if (!rs_update) {
        tx_info->band = IEEE80211_IS_CHAN_2GHZ(sc->sc_ic.ic_bss->ni_chan) ? NL80211_BAND_2GHZ : NL80211_BAND_5GHZ;
        iwl_mvm_hwrate_to_tx_status(rate_n_flags, tx_info);
        DPRINTFN(3, ("No reclaim. Update rs directly\n"));
        iwl_mvm_rs_tx_status(sc, sc->sc_ic.ic_bss, tid, tx_info, false);
    }
}

void ItlIwm::
iwm_rx_tx_ba_notif(struct iwm_softc *sc, struct iwm_rx_packet *pkt, struct iwm_rx_data *data)
{
    struct ieee80211_tx_ba *ba;
    struct ieee80211com *ic = &sc->sc_ic;
    struct iwm_ba_notif *ba_notif = (struct iwm_ba_notif *)pkt->data;
    struct iwm_tx_ring *ring;
    uint16_t ssn;
    int qid;
    struct ieee80211_node *ni = ic->ic_bss;
    struct iwm_node *in = (struct iwm_node *)ni;
    struct iwm_tx_ba *tid_data;
    struct ieee80211_tx_info ba_info = {};
    
    DPRINTFN(3, ("TID = %d, SeqCtl = %d, bitmap = 0x%llx, scd_flow = %d, scd_ssn = %d sent:%d, acked:%d\n",
                 ba_notif->tid, le16_to_cpu(ba_notif->seq_ctl),
                 le64_to_cpu(ba_notif->bitmap), le16_to_cpu(ba_notif->scd_flow), le16_to_cpu(ba_notif->scd_ssn),
                 ba_notif->txed, ba_notif->txed_2_done));
    
    if (iwm_rx_packet_payload_len(pkt) < sizeof(*ba_notif))
        return;

#if defined(ITL_AWDL_NATIVE) && defined(AIRPORT_VTD)
    // D11: the AWDL aggregate queue belongs to the peer station. Standalone
    // mode never reaches IEEE80211_S_RUN, so handle (and reclaim) AWDL BA
    // notifications before the associated-state gate; otherwise aggregates
    // are sent but never reclaimed and the 192-slot ring stalls.
    if (awdlBaEnabled && ba_notif->sta_id == kIwmAwdlPeerStaId &&
        le16toh(ba_notif->scd_flow) == awdlAggQueue) {
        iwm_awdl_ba_notif(sc, ba_notif);
        return;
    }
#endif

    if (ic->ic_state != IEEE80211_S_RUN)
        return;
    
    if (ba_notif->sta_id != IWM_STATION_ID ||
        !IEEE80211_ADDR_EQ(in->in_macaddr, ba_notif->sta_addr))
        return;
    
    qid = le16toh(ba_notif->scd_flow);
    if (qid < IWM_FIRST_AGG_TX_QUEUE || qid > IWM_LAST_AGG_TX_QUEUE)
        return;
    
    /* Protect against a firmware bug where the queue/TID are off. */
    if (qid != IWM_FIRST_AGG_TX_QUEUE + ba_notif->tid)
        return;
    
    sc->sc_tx_timer[qid] = 0;
    
    ba = &ni->ni_tx_ba[ba_notif->tid];
    if (ba->ba_state != IEEE80211_BA_AGREED)
        return;
    
    ring = &sc->txq[qid];
    
    /*
     * The firmware's new BA window starting sequence number
     * corresponds to the first hole in ban->scd_ssn, implying
     * that all frames between 'seq' and 'ssn' (non-inclusive)
     * have been acked.
     */
    ssn = le16toh(ba_notif->scd_ssn);
    
    /* pack lq color from tid_data along the reduced txp */
    tid_data = &sc->sc_tx_ba[ba_notif->tid];
    
    ba_info.flags = IEEE80211_TX_STAT_AMPDU;
    ba_info.status.ampdu_ack_len = ba_notif->txed_2_done;
    ba_info.status.ampdu_len = ba_notif->txed;
    ba_info.status.tx_time = tid_data->tx_time;
    ba_info.status.status_driver_data[0] =
        (void *)(uintptr_t)ba_notif->reduced_txp;
    
    if (SEQ_LT(ssn, ba->ba_winstart))
        return;

    /* Skip rate control if our Tx rate is fixed. */
    if (ic->ic_fixed_mcs == -1)
        iwm_ampdu_rate_control(sc, ni, ring,
                               ba->ba_winstart, ssn, &ba_info, ba_notif->tid, tid_data->rate_n_flags);
    
    /*
     * SSN corresponds to the first (perhaps not yet transmitted) frame
     * in firmware's BA window. Firmware is not going to retransmit any
     * frames before its BA window so mark them all as done.
     */
    ieee80211_output_ba_move_window(ic, ni, ba_notif->tid, ssn);
    iwm_ampdu_txq_advance(sc, ring, IWM_AGG_SSN_TO_TXQ_IDX(ssn));
    iwm_clear_oactive(sc, ring);
}

void ItlIwm::
iwm_ampdu_tx_done(struct iwm_softc *sc, struct iwm_cmd_header *cmd_hdr,
    struct iwm_node *in, struct iwm_tx_ring *txq, uint32_t initial_rate,
    uint8_t nframes, uint8_t failure_frame, uint16_t ssn, int status,
    struct iwm_agg_tx_status *agg_status)
{
    struct ieee80211com *ic = &sc->sc_ic;
    int tid = cmd_hdr->qid - IWM_FIRST_AGG_TX_QUEUE;
    struct iwm_tx_data *txdata = &txq->data[cmd_hdr->idx];
    struct ieee80211_node *ni = &in->in_ni;
    int txfail = (status != IWM_TX_STATUS_SUCCESS &&
                  status != IWM_TX_STATUS_DIRECT_DONE);
    struct ieee80211_tx_ba *ba;
    
    if (ic->ic_state != IEEE80211_S_RUN)
        return;
    
    if (nframes > 1) {
        return;
    }
    
    if (ni == NULL)
        return;
    
    ba = &ni->ni_tx_ba[tid];
    if (ba->ba_state != IEEE80211_BA_AGREED)
        return;
    if (SEQ_LT(ssn, ba->ba_winstart))
        return;
    
    /* This is a final single-frame Tx attempt. */
    DPRINTFN(3, ("%s: final tx status=0x%x qid=%d queued=%d idx=%d ssn=%u "
                 "bitmap=0x%llx\n", __func__, status, cmd_hdr->qid, txq->queued,
                 cmd_hdr->idx, ssn, ba->ba_bitmap));
    
    if (txfail) {
        ieee80211_tx_compressed_bar(ic, ni, tid, ssn);
        XYLog("%s sending bar ssn=%d tid=%d\n", __FUNCTION__, ssn, tid);
    }
    
    /*
     * SSN corresponds to the first (perhaps not yet transmitted) frame
     * in firmware's BA window. Firmware is not going to retransmit any
     * frames before its BA window so mark them all as done.
     */
    ieee80211_output_ba_move_window(ic, ni, tid, ssn);
}

#define IWL_MVM_TX_RES_GET_TID(_ra_tid) ((_ra_tid) & 0x0f)
#define TX_RES_INIT_RATE_INDEX_MSK 0x0f
#define TX_RES_RATE_TABLE_COLOR_POS 4
#define TX_RES_RATE_TABLE_COLOR_MSK 0x70
#define TX_RES_INV_RATE_INDEX_MSK 0x80
#define TX_RES_RATE_TABLE_COL_GET(_f) (((_f) & TX_RES_RATE_TABLE_COLOR_MSK) >>\
                       TX_RES_RATE_TABLE_COLOR_POS)

static inline struct iwm_agg_tx_status *
iwl_mvm_get_agg_status(struct iwm_softc *sc, void *tx_resp)
{
    return (struct iwm_agg_tx_status *)(((struct iwm_tx_resp *)tx_resp)->status);
}

static inline u32 iwl_mvm_get_scd_ssn(struct iwm_softc *sc,
                      struct iwm_tx_resp *tx_resp)
{
    return le32_to_cpup((__le32 *)iwl_mvm_get_agg_status(sc, tx_resp) +
                tx_resp->frame_count) & 0xfff;
}

void ItlIwm::
iwm_rx_tx_cmd_single(struct iwm_softc *sc, struct iwm_tx_resp *tx_resp,
                     int qid, int idx)
{
    u32 status = le16toh(iwl_mvm_get_agg_status(sc, tx_resp)->status);
    u16 ssn = iwl_mvm_get_scd_ssn(sc, tx_resp);
    int tid = IWL_MVM_TX_RES_GET_TID(tx_resp->ra_tid);
    struct iwm_tx_data *txd;
    struct iwm_tx_ring *ring = &sc->txq[qid];
    u8 skb_freed = 0;
    u8 lq_color;
    
    if (!iwm_txq_advance_valid(ring, idx))
        return;

    while (ring->tail != idx) {
        txd = &ring->data[ring->tail];
        struct ieee80211_tx_info *info = &txd->info;
        bool flushed = false;
        if (txd->m != NULL) {
            skb_freed++;

            memset(&info->status, 0, sizeof(info->status));
            info->flags &= ~(IEEE80211_TX_STAT_ACK | IEEE80211_TX_STAT_TX_FILTERED);

            /* inform mac80211 about what happened with the frame */
            switch (status & IWM_TX_STATUS_MSK) {
            case IWM_TX_STATUS_SUCCESS:
            case IWM_TX_STATUS_DIRECT_DONE:
                info->flags |= IEEE80211_TX_STAT_ACK;
                break;
            case IWM_TX_STATUS_FAIL_FIFO_FLUSHED:
            case IWM_TX_STATUS_FAIL_DRAIN_FLOW:
                flushed = true;
                break;
            case IWM_TX_STATUS_FAIL_DEST_PS:
                /* the FW should have stopped the queue and not
                 * return this status
                 */
                WARN_ON(1);
                info->flags |= IEEE80211_TX_STAT_TX_FILTERED;
                break;
            default:
                break;
            }

            if ((status & IWM_TX_STATUS_MSK) != IWM_TX_STATUS_SUCCESS &&
                ieee80211_is_mgmt(txd->fc))
                iwm_toggle_tx_ant(sc, &sc->sc_mgmt_last_antenna_idx);
            
            if ((status & IWM_TX_STATUS_MSK) != IWM_TX_STATUS_SUCCESS &&
                sc->sc_ic.ic_state <= IEEE80211_S_RUN)
                iwm_toggle_tx_ant(sc, &sc->sc_tx_ant);
                

            /*
             * If we are freeing multiple frames, mark all the frames
             * but the first one as acked, since they were acknowledged
             * before
             * */
            if (skb_freed > 1)
                info->flags |= IEEE80211_TX_STAT_ACK;

            info->status.rates[0].count = tx_resp->failure_frame + 1;
            iwl_mvm_hwrate_to_tx_status(le32_to_cpu(tx_resp->initial_rate),
                            info);
            info->status.status_driver_data[1] =
            (void *)(uintptr_t)le32_to_cpu(tx_resp->initial_rate);

            /* Single frame failure in an AMPDU queue => send BAR */
            if (info->flags & IEEE80211_TX_CTL_AMPDU &&
                !(info->flags & IEEE80211_TX_STAT_ACK) &&
                !(info->flags & IEEE80211_TX_STAT_TX_FILTERED) && !flushed)
                info->flags |= IEEE80211_TX_STAT_AMPDU_NO_BACK;
            info->flags &= ~IEEE80211_TX_CTL_AMPDU;

            /*
             * TODO: this is not accurate if we are freeing more than one
             * packet.
             */
            info->status.tx_time =
                le16_to_cpu(tx_resp->wireless_media_time);
            BUILD_BUG_ON(ARRAY_SIZE(info->status.status_driver_data) < 1);
            lq_color = TX_RES_RATE_TABLE_COL_GET(tx_resp->tlc_info);
            info->status.status_driver_data[0] =
                RS_DRV_DATA_PACK(lq_color, tx_resp->reduced_tpc);

            ieee80211_tx_status(sc, info, tid, txd->fc, ssn);

            iwm_reset_sched(sc, ring->qid, ring->tail, IWM_STATION_ID);
            iwm_txd_done(sc, txd);
            ring->queued--;
        }
        ring->tail = (ring->tail + 1) % IWM_TX_RING_COUNT;
    }
}

void ItlIwm::
iwm_txd_done(struct iwm_softc *sc, struct iwm_tx_data *txd)
{
    /* Callers serialize ring ownership with the workloop gate. Detach all
     * ownership before freeing: mbuf release may invoke an external callback. */
    mbuf_t m = txd->m;
    struct iwm_node *in = txd->in;
    txd->m = NULL;
    txd->in = NULL;
    txd->totlen = 0;
    txd->txmcs = 0;
    txd->txrate = 0;
    txd->fc = 0;
    memset(&txd->info, 0, sizeof(struct ieee80211_tx_info));
    if (m)
        mbuf_freem(m);
    if (in)
        ieee80211_release_node(&sc->sc_ic, &in->in_ni);
}

void ItlIwm::
iwm_clear_oactive(struct iwm_softc *sc, struct iwm_tx_ring *ring)
{
    if (!getMainWorkLoop()->inGate()) {
        getMainCommandGate()->runAction([](OSObject *, void *arg0, void *arg1,
            void *arg2, void *) -> IOReturn {
            auto sc = static_cast<struct iwm_softc *>(arg0);
            auto that = container_of(sc, ItlIwm, com);
            that->iwm_clear_oactive(sc, static_cast<struct iwm_tx_ring *>(arg1));
            return kIOReturnSuccess;
        }, sc, ring);
        return;
    }
    struct ieee80211com *ic = &sc->sc_ic;
    struct _ifnet *ifp = &ic->ic_if;

    if (ring->queued < IWM_TX_RING_LOMARK) {
        sc->qfullmsk &= ~(1 << ring->qid);
        if ((sc->sc_flags & IWM_FLAG_SHUTDOWN) ||
            (ic->ic_state == IEEE80211_S_RUN && sc->ns_nstate != IEEE80211_S_RUN))
            return;
        if (sc->qfullmsk == 0 && ifq_is_oactive(&ifp->if_snd)) {
            ifq_clr_oactive(&ifp->if_snd);
            (*ifp->if_start)(ifp);
        }
#ifdef __PRIVATE_SPI__
        ifp->iface->signalOutputThread();
#endif
    }
}

#define TX_RES_INIT_RATE_INDEX_MSK 0x0f
#define TX_RES_RATE_TABLE_COLOR_POS 4
#define TX_RES_RATE_TABLE_COLOR_MSK 0x70
#define TX_RES_INV_RATE_INDEX_MSK 0x80
#define TX_RES_RATE_TABLE_COL_GET(_f) (((_f) & TX_RES_RATE_TABLE_COLOR_MSK) >>\
                       TX_RES_RATE_TABLE_COLOR_POS)

void ItlIwm::
iwm_rx_tx_cmd(struct iwm_softc *sc, struct iwm_rx_packet *pkt,
              struct iwm_rx_data *data)
{
    struct iwm_cmd_header *cmd_hdr = &pkt->hdr;
    int idx = cmd_hdr->idx;
    int qid = cmd_hdr->qid;
    struct iwm_tx_ring *ring;
    struct iwm_tx_data *txd;
    struct iwm_tx_resp *tx_resp = (struct iwm_tx_resp *)pkt->data;
    uint32_t ssn;
    // The payload only: iwm_rx_packet_len also counts the 4-byte command header, which let the checks
    // below pass a response 4 bytes short of what is read (audit HL05, IWM half).
    uint32_t len = iwm_rx_packet_payload_len(pkt);
    struct iwm_tx_ba *tid_data;
    
    bus_dmamap_sync(sc->sc_dmat, data->map, 0, IWM_RBUF_SIZE,
                    BUS_DMASYNC_POSTREAD);
    
    /* Sanity checks. */
    if (sizeof(*tx_resp) > len)
        return;
    if (qid < IWM_FIRST_AGG_TX_QUEUE && tx_resp->frame_count > 1)
        return;
    if (qid > IWM_LAST_AGG_TX_QUEUE)
        return;
    if (sizeof(*tx_resp) + sizeof(ssn) +
        tx_resp->frame_count * sizeof(struct iwm_agg_tx_status) > len)
        return;

#if defined(ITL_AWDL_NATIVE) && defined(AIRPORT_VTD)
    if (qid == IWM_DQA_AUX_QUEUE && awdlRocTxEnabled) {
        if (tx_resp->frame_count == 1)
            iwm_awdl_roc_tx_complete(tx_resp, cmd_hdr->idx);
        return;
    }
    // This queue never updates the AP's watchdog or rate-control state.
    if (qid == kIwmAwdlTxQueue && awdlTx.generation == sc->sc_generation) {
        if (tx_resp->frame_count == 1) {
            iwm_awdl_tx_complete(sc, tx_resp, cmd_hdr->idx, qid, IWM_MONITOR_STA_ID);
        } else {
            // D11: one aggregate tx response covers a whole A-MPDU (iwlwifi
            // only records rate info here too). The ring tail moves when the
            // matching BA notification reports the SCD's new SSN; see
            // iwm_awdl_ba_notif().
            ++awdlTx.aggRuns;
            awdlTx.aggFrames += tx_resp->frame_count;
            if (tx_resp->frame_count > awdlTx.aggMax)
                awdlTx.aggMax = tx_resp->frame_count;
        }
        return;
    }
    if (qid == awdlAggQueue && (awdlBaStaApplied || awdlAggQueueEnabled) &&
        awdlTx.generation == sc->sc_generation) {
        if (tx_resp->frame_count == 1) {
            awdlTx.singleLastRate = le32toh(tx_resp->initial_rate);
            awdlTx.singleLastFail = tx_resp->failure_frame;
            iwm_awdl_tx_complete(sc, tx_resp, cmd_hdr->idx, qid, kIwmAwdlPeerStaId);
        } else {
            awdlTx.aggLastRate = le32toh(tx_resp->initial_rate);
            awdlTx.aggLastFail = tx_resp->failure_frame;
            ++awdlTx.aggRuns;
            awdlTx.aggFrames += tx_resp->frame_count;
            if (tx_resp->frame_count > awdlTx.aggMax)
                awdlTx.aggMax = tx_resp->frame_count;
        }
        return;
    }
#endif
    
    sc->sc_tx_timer[qid] = 0;
    
    ring = &sc->txq[qid];
    txd = &ring->data[idx];
    
    if (tx_resp->frame_count > 1) {
        for (int i = 0; i < tx_resp->frame_count; i++) {
            struct iwm_agg_tx_status *frame_status = iwl_mvm_get_agg_status(sc, tx_resp);
            u16 fstatus = le16_to_cpu(frame_status[i].status);

            DPRINTFN(3, ("status %s (0x%04x), try-count (%d) qid (%d) seq (0x%x)\n",
                         iwm_get_agg_tx_status(fstatus),
                         fstatus & IWM_AGG_TX_STATE_STATUS_MSK,
                         (fstatus & IWM_AGG_TX_STATE_TRY_CNT_MSK) >>
                         IWM_AGG_TX_STATE_TRY_CNT_POS,
                         qid,
                         le16_to_cpu(frame_status[i].idx)));
        }
        int tid = cmd_hdr->qid - IWM_FIRST_AGG_TX_QUEUE;
        if (tid < 0)
            return;
        tid_data = &sc->sc_tx_ba[tid];
        tid_data->lq_color = TX_RES_RATE_TABLE_COL_GET(tx_resp->tlc_info);
        tid_data->tx_time = le16toh(tx_resp->wireless_media_time);
        tid_data->rate_n_flags = le32toh(tx_resp->initial_rate);
        return;
    }
    
    DPRINTFN(2, ("%s idx=%d qid=%d txd->txmcs=%d txd->txrate=%d, frame_count=%d len=%d\n", __FUNCTION__, idx, qid, txd->txmcs, txd->txrate, ((struct           iwm_tx_resp *)pkt->data)->frame_count, ((struct iwm_tx_resp *)pkt->data)->byte_cnt));

    ssn = iwm_get_scd_ssn(tx_resp);
    iwm_rx_tx_cmd_single(sc, tx_resp, qid, IWM_AGG_SSN_TO_TXQ_IDX(ssn));
    if (qid >= IWM_FIRST_AGG_TX_QUEUE) {
        int status;
        
        status = le16toh(iwl_mvm_get_agg_status(sc, tx_resp)->status) & IWM_TX_STATUS_MSK;
        iwm_ampdu_tx_done(sc, cmd_hdr, txd->in, ring,
                          le32toh(tx_resp->initial_rate), tx_resp->frame_count,
                          tx_resp->failure_frame, ssn, status, iwl_mvm_get_agg_status(sc, tx_resp));
    }

    iwm_clear_oactive(sc, ring);
}

void ItlIwm::
iwm_rx_bmiss(struct iwm_softc *sc, struct iwm_rx_packet *pkt,
             struct iwm_rx_data *data)
{
    struct ieee80211com *ic = &sc->sc_ic;
    struct iwm_missed_beacons_notif *mbn = (struct iwm_missed_beacons_notif *)pkt->data;
    uint32_t missed;
    
    if ((ic->ic_opmode != IEEE80211_M_STA) ||
        (ic->ic_state != IEEE80211_S_RUN))
        return;
    /*
     * A firmware scan - in particular the background scan WCL asks for while
     * associated (every macOS scan request) - keeps the radio off the serving
     * channel for seconds, so missed beacons are expected and say nothing
     * about the AP. The liveness probe below arms net80211's ic_mgt_timer, and
     * if no probe response arrives within IEEE80211_TRANS_WAIT the watchdog
     * forces RUN -> SCAN: the driver deauthenticates, the link goes down and
     * airportd tears the association apart. That was the "Wi-Fi disconnects
     * whenever Clash Verge is toggled" report (the toggle makes WiFiAgent ask
     * for a live scan).
     */
    if (sc->sc_flags & (IWM_FLAG_SCANNING | IWM_FLAG_BGSCAN))
        return;
    
    //        bus_dmamap_sync(sc->sc_dmat, data->map, sizeof(*pkt),
    //            sizeof(*mbn), BUS_DMASYNC_POSTREAD);
    
    missed = le32toh(mbn->consec_missed_beacons_since_last_rx);
    if (missed > ic->ic_bmissthres && ic->ic_mgt_timer == 0) {
        if (ic->ic_if.if_flags & IFF_DEBUG)
            XYLog("%s: receiving no beacons from %s; checking if "
                  "this AP is still responding to probe requests\n",
                  DEVNAME(sc), ether_sprintf(ic->ic_bss->ni_macaddr));
        /*
         * Rather than go directly to scan state, try to send a
         * directed probe request first. If that fails then the
         * state machine will drop us into scanning after timing
         * out waiting for a probe response.
         */
        IEEE80211_SEND_MGMT(ic, ic->ic_bss,
                            IEEE80211_FC0_SUBTYPE_PROBE_REQ, 0);
    }
    
}

static int
iwm_rate2ridx(struct iwm_softc *sc, int rate)
{
    struct ieee80211com *ic = &sc->sc_ic;
    struct ieee80211_node *ni = ic->ic_bss;
    int ridx = -1, i;
    
    int min_ridx = (IEEE80211_IS_CHAN_5GHZ(ni->ni_chan)) ?
        IWL_FIRST_OFDM_RATE : IWL_FIRST_CCK_RATE;
    
    for (i = 0; i < ieee80211_std_rateset_11g.rs_nrates; i++) {
        if (ieee80211_std_rateset_11g.rs_rates[i] == rate) {
            ridx = i;
            break;
        }
    }
    return ridx == -1 ? min_ridx : ridx;
}

/*
 * Fill in various bit for management frames, and leave them
 * unfilled for data frames (firmware takes care of that).
 * Return the selected TX rate.
 */
const struct iwl_rs_rate_info *ItlIwm::
iwm_tx_fill_cmd(struct iwm_softc *sc, struct iwm_node *in,
                struct ieee80211_frame *wh, struct iwm_tx_cmd *tx)
{
    struct ieee80211com *ic = &sc->sc_ic;
    struct ieee80211_node *ni = &in->in_ni;
    int type = wh->i_fc[0] & IEEE80211_FC0_TYPE_MASK;
    int subtype = wh->i_fc[0] & IEEE80211_FC0_SUBTYPE_MASK;
    int ridx = -1, rate_flags;
    int min_ridx = iwm_rate2ridx(sc, ieee80211_min_basic_rate(ic));
    
    tx->rts_retry_limit = IWM_RTS_DFAULT_RETRY_LIMIT;
    
    if (type == IEEE80211_FC0_TYPE_CTL &&
        subtype == IEEE80211_FC0_SUBTYPE_BAR)
        tx->data_retry_limit = IWM_BAR_DFAULT_RETRY_LIMIT;
    else
        tx->data_retry_limit = IWM_DEFAULT_TX_RETRY;
    
    if (IEEE80211_IS_MULTICAST(wh->i_addr1) ||
        type != IEEE80211_FC0_TYPE_DATA) {
        /* for non-data, use the lowest supported rate */
        ridx = min_ridx;
        tx->data_retry_limit = IWM_MGMT_DFAULT_RETRY_LIMIT;
    } else if (ic->ic_fixed_mcs != -1) {
        if (ni->ni_flags & IEEE80211_NODE_VHT)
            ridx = IWL_FIRST_OFDM_RATE;
        else
            ridx = sc->sc_fixed_ridx;
    } else if (ic->ic_fixed_rate != -1) {
        ridx = sc->sc_fixed_ridx;
     } else {
        /* Use firmware rateset retry table. */
        tx->initial_rate_index = 0;
        tx->tx_flags |= htole32(IWM_TX_CMD_FLG_STA_RATE);
        if (ni->ni_flags & IEEE80211_NODE_HT) /* VHT implies HT */
            return 0;
        return &iwl_rates[iwm_rate2ridx(sc, ni->ni_txrate)];
    }
    
    if (ridx == -1 || ridx >= IWL_RATE_COUNT_LEGACY)
        ridx = min_ridx;
    
    rate_flags = iwm_get_tx_ant(sc, ni, type, wh);
    XYLog("%s ridx=%d ant=%d\n", __FUNCTION__, ridx, (rate_flags >> RATE_MCS_ANT_POS));
    /* Set CCK flag as needed */
    if ((ridx >= IWL_FIRST_CCK_RATE) && (ridx <= IWL_LAST_CCK_RATE))
        rate_flags |= RATE_MCS_CCK_MSK;
    tx->rate_n_flags = htole32(rate_flags | iwl_mvm_mac80211_idx_to_hwrate(ridx));

    return &iwl_rates[ridx];
}

#define TB0_SIZE 20
int ItlIwm::
iwm_tx(struct iwm_softc *sc, mbuf_t m, struct ieee80211_node *ni, int ac,
       int awdlRateIndex, uint8_t awdlAntenna, uint32_t rocLifetime, bool awdlAmpdu,
       bool awdlHt)
{
    struct ieee80211com *ic = &sc->sc_ic;
    struct iwm_node *in = (struct iwm_node *)ni;
    struct iwm_tx_ring *ring;
    struct iwm_tx_data *data;
    struct iwm_tfd *desc;
    struct iwm_device_cmd *cmd;
    struct iwm_tx_cmd *tx;
    struct ieee80211_frame *wh;
    struct ieee80211_key *k = NULL;
    const struct iwl_rs_rate_info *rinfo;
    uint8_t *ivp;
    uint32_t flags;
    u_int hdrlen;
    IOPhysicalSegment *seg;
    IOPhysicalSegment segs[IWM_NUM_OF_TBS - 2];
    int nsegs = 0;
    uint8_t tid, type, subtype;
    int i, totlen, hasqos;
    int rtsthres = ic->ic_rtsthreshold;
    int qid;
    uint16_t len, tb1_len;
    const bool awdl = awdlRateIndex >= 0;
    
    wh = mtod(m, struct ieee80211_frame *);
    type = wh->i_fc[0] & IEEE80211_FC0_TYPE_MASK;
    subtype = wh->i_fc[0] & IEEE80211_FC0_SUBTYPE_MASK;
#ifdef AIRPORT_WCL
    const int trafficAC = ieee80211_has_qos(wh) ?
        ieee80211_wcl_ac(ieee80211_get_qos(wh) & IEEE80211_QOS_TID) : EDCA_AC_BE;
#endif
    
    if (type == IEEE80211_FC0_TYPE_CTL)
        hdrlen = sizeof(struct ieee80211_frame_min);
    else
        hdrlen = ieee80211_get_hdrlen(wh);
    
    hasqos = ieee80211_has_qos(wh);
    if (type == IEEE80211_FC0_TYPE_DATA)
        tid = IWM_TID_NON_QOS;
    else
        tid = IWM_MAX_TID_COUNT;
    // Only the dedicated peer-station queue carries BA aggregation. Action,
    // group and any fallback traffic stays on the monitor station queue.
#if defined(ITL_AWDL_NATIVE) && defined(AIRPORT_VTD)
    const bool awdlAgg = awdl && awdlAmpdu && hasqos &&
        awdlBaEnabled && awdlBaAccepted && awdlBaStaApplied &&
        awdlPeerStaCreated && IEEE80211_ADDR_EQ(wh->i_addr1, awdlPeerStaAddr) &&
        !awdlBaTxDelbaPending && !awdlPeerStaSwitchPending && !awdlPeerStaSwitching &&
        type == IEEE80211_FC0_TYPE_DATA;
#else
    const bool awdlAgg = false;
#endif
    
    /*
     * Map EDCA categories to Tx data queues.
     *
     * We use static data queue assignments even in DQA mode. We do not
     * need to share Tx queues between stations because we only implement
     * client mode; the firmware's station table contains only one entry
     * which represents our access point.
     */
    if (rocLifetime)
        qid = IWM_DQA_AUX_QUEUE;
    else if (awdl) {
#if defined(ITL_AWDL_NATIVE) && defined(AIRPORT_VTD)
        qid = awdlAgg ? awdlAggQueue : kIwmAwdlTxQueue;
#else
        qid = kIwmAwdlTxQueue;
#endif
    }
    else if (isset(sc->sc_enabled_capa, IWM_UCODE_TLV_CAPA_DQA_SUPPORT))
        qid = IWM_DQA_MIN_MGMT_QUEUE + ac;
    else
        qid = ac;
    
    // A QoS data frame on the AWDL queue names its own TID; without this the
    // command always says "no QoS" and the firmware has no TID to aggregate.
    if (awdl && hasqos && type == IEEE80211_FC0_TYPE_DATA)
        tid = ieee80211_get_qos(wh) & IEEE80211_QOS_TID;

    if (!awdl && hasqos) {
        struct ieee80211_tx_ba *ba;
        uint16_t qos = ieee80211_get_qos(wh);
        int qostid = qos & IEEE80211_QOS_TID;
        int agg_qid = IWM_FIRST_AGG_TX_QUEUE + qostid;
        
        ba = &ni->ni_tx_ba[qostid];
        if (!IEEE80211_IS_MULTICAST(wh->i_addr1) &&
            type == IEEE80211_FC0_TYPE_DATA &&
            subtype != IEEE80211_FC0_SUBTYPE_NODATA &&
            sc->sc_tx_ba[qostid].wn == in &&
            !(sc->agg_tid_disable & (1 << qostid)) &&
            ba->ba_state == IEEE80211_BA_AGREED) {
            qid = agg_qid;
            tid = qostid;
            ac = ieee80211_up_to_ac(ic, qostid);
        }
    }
    
#ifdef AIRPORT_VTD
    if (dmaDetaching || qid < 0 || qid >= nitems(sc->txq)) {
        mbuf_freem(m);
        return ENXIO;
    }
#endif
    ring = &sc->txq[qid];
#ifdef AIRPORT_VTD
    if (!ring->desc || ring->data[ring->cur].m || ring->queued >= IWM_TX_RING_COUNT - 1) {
        mbuf_freem(m);
        return ENOBUFS;
    }
#endif
    desc = &ring->desc[ring->cur];
    memset(desc, 0, sizeof(*desc));
    data = &ring->data[ring->cur];
    
    cmd = &ring->cmd[ring->cur];
    cmd->hdr.code = IWM_TX_CMD;
    cmd->hdr.flags = 0;
    cmd->hdr.qid = ring->qid;
    cmd->hdr.idx = ring->cur;
    
    tx = (struct iwm_tx_cmd *)cmd->data;
    memset(tx, 0, sizeof(*tx));
    
    if (awdl) {
        rinfo = &iwl_rates[awdlRateIndex];
        if (awdlHt) {
            // 11n MCS7, single stream, 20 MHz: the station is already configured
            // FAT_EN_20MHZ | MIMO_EN_SISO, so only the rate field changes. HT is
            // bit 8, the MCS index lives in the low three bits.
            // S2: with the 2x2 station flag the same bits carry MCS15 (NSS2 is
            // the 0x8 bit of the HT MCS index) and antenna bits A+B.
#if defined(ITL_AWDL_NATIVE) && defined(AIRPORT_VTD)
            const bool mimo2 = awdlMimo2x2 && awdlAntenna == IWM_ANT_AB;
#else
            const bool mimo2 = false;
#endif
#if defined(ITL_AWDL_NATIVE) && defined(AIRPORT_VTD)
            const bool awdlVhtRate = awdlVht80Active && mimo2;
#else
            const bool awdlVhtRate = false;
#endif
            if (awdlVhtRate) {
                // VHT 80 MHz, 2 spatial streams, MCS9, short GI (+ LDPC unless -itlv80bcc).
#if defined(ITL_AWDL_NATIVE) && defined(AIRPORT_VTD)
                const uint32_t vhtLdpc = awdlVht80Bcc ? 0U : RATE_MCS_LDPC_MSK;
#else
                const uint32_t vhtLdpc = 0U;
#endif
                tx->rate_n_flags = htole32((uint32_t(awdlAntenna) << IWM_RATE_MCS_ANT_POS) |
                                           RATE_MCS_VHT_MSK | RATE_MCS_CHAN_WIDTH_80 |
                                           RATE_MCS_SGI_MSK | vhtLdpc | IWL_RATE_VHT_MIMO2_MCS_9_PLCP);
            } else {
                tx->rate_n_flags = htole32((uint32_t(awdlAntenna) << IWM_RATE_MCS_ANT_POS) |
                                           RATE_MCS_HT_MSK | (mimo2 ? 15U : 7U));
            }
#if defined(ITL_AWDL_NATIVE) && defined(AIRPORT_VTD)
            awdlTx.rateFlags = le32toh(tx->rate_n_flags);
#endif
        } else {
            tx->rate_n_flags = htole32((uint32_t(awdlAntenna) << IWM_RATE_MCS_ANT_POS) |
                                       iwl_mvm_mac80211_idx_to_hwrate(awdlRateIndex));
        }
        tx->rts_retry_limit = IWM_RTS_DFAULT_RETRY_LIMIT;
        tx->data_retry_limit = type == IEEE80211_FC0_TYPE_DATA ? 10 : IWM_MGMT_DFAULT_RETRY_LIMIT;
        if (rocLifetime) {
            tx->rts_retry_limit = 1;
            tx->data_retry_limit = type == IEEE80211_FC0_TYPE_DATA &&
                !IEEE80211_IS_MULTICAST(wh->i_addr1) ? ItlAWDL::iwmRocUnicastRetryLimit : 1;
        }
    } else {
        rinfo = iwm_tx_fill_cmd(sc, in, wh, tx);
    }
    
#if NBPFILTER > 0
    if (sc->sc_drvbpf != NULL) {
        struct iwm_tx_radiotap_header *tap = &sc->sc_txtap;
        uint16_t chan_flags;
        
        tap->wt_flags = 0;
        tap->wt_chan_freq = htole16(ni->ni_chan->ic_freq);
        chan_flags = ni->ni_chan->ic_flags;
        if (ic->ic_curmode != IEEE80211_MODE_11N)
            chan_flags &= ~IEEE80211_CHAN_HT;
        tap->wt_chan_flags = htole16(chan_flags);
        if ((ni->ni_flags & IEEE80211_NODE_HT) &&
            !IEEE80211_IS_MULTICAST(wh->i_addr1) &&
            type == IEEE80211_FC0_TYPE_DATA &&
            rinfo->ht_plcp != IWM_RATE_HT_SISO_MCS_INV_PLCP) {
            tap->wt_rate = (0x80 | rinfo->ht_plcp);
        } else
            tap->wt_rate = rinfo->rate;
        if ((ic->ic_flags & IEEE80211_F_WEPON) &&
            (wh->i_fc[1] & IEEE80211_FC1_PROTECTED))
            tap->wt_flags |= IEEE80211_RADIOTAP_F_WEP;
        
        bpf_mtap_hdr(sc->sc_drvbpf, tap, sc->sc_txtap_len,
                     m, BPF_DIRECTION_OUT);
    }
#endif
    totlen = mbuf_pkthdr_len(m);
    
    if (wh->i_fc[1] & IEEE80211_FC1_PROTECTED) {
        k = ieee80211_get_txkey(ic, wh, ni);
        if ((k->k_flags & IEEE80211_KEY_GROUP) ||
            (k->k_cipher != IEEE80211_CIPHER_CCMP)) {
            if ((m = ieee80211_encrypt(ic, m, k)) == NULL)
                return ENOBUFS;
            /* 802.11 header may have moved. */
            wh = mtod(m, struct ieee80211_frame *);
            totlen = mbuf_pkthdr_len(m);
            k = NULL; /* skip hardware crypto below */
        } else {
            /* HW appends CCMP MIC */
            totlen += IEEE80211_CCMP_HDRLEN;
        }
    }
    
    flags = 0;
    if (!IEEE80211_IS_MULTICAST(wh->i_addr1))
        flags |= IWM_TX_CMD_FLG_ACK;

    // M2c: the peer has a block ack agreement with us, so allow this frame to
    // start an A-MPDU. Without the hint the firmware keeps sending single
    // MPDUs even on an aggregation queue.
#if defined(ITL_AWDL_NATIVE) && defined(AIRPORT_VTD)
    const bool awdlLqUse = awdlAgg && awdlLqEnabled && awdlLqApplied;
#else
    const bool awdlLqUse = false;
#endif
    if (awdlLqUse)
        ; /* LLuptak sends aggregate frames without AGG_START once LQ is active. */
    else if (awdlAmpdu && hasqos)
        flags |= IWM_TX_CMD_FLG_AGG_START;
    // LLuptak PR #729: aggregated AWDL data uses the peer station LQ table.
    if (awdlLqUse) {
        flags |= IWM_TX_CMD_FLG_STA_RATE;
        tx->initial_rate_index = 0;
    }
    
    if (!awdl && type == IEEE80211_FC0_TYPE_DATA &&
        !IEEE80211_IS_MULTICAST(wh->i_addr1) &&
        (totlen + IEEE80211_CRC_LEN > rtsthres ||
         (ic->ic_flags & IEEE80211_F_USEPROT)))
        flags |= IWM_TX_CMD_FLG_PROT_REQUIRE;

    if (type == IEEE80211_FC0_TYPE_CTL &&
        subtype == IEEE80211_FC0_SUBTYPE_BAR) {
        struct ieee80211_frame_min *mwh;
        uint8_t *barfrm;
        uint16_t ctl;
        mwh = mtod(m, struct ieee80211_frame_min *);
        barfrm = (uint8_t *)&mwh[1];
        ctl = LE_READ_2(barfrm);
        tid = (ctl & IEEE80211_BA_TID_INFO_MASK) >>
            IEEE80211_BA_TID_INFO_SHIFT;
        flags |= (IWM_TX_CMD_FLG_ACK | IWM_TX_CMD_FLG_BAR);
    }
    
    tx->sta_id = rocLifetime ? IWM_AUX_STA_ID : awdlAgg ? kIwmAwdlPeerStaId :
        awdl ? IWM_MONITOR_STA_ID : IWM_STATION_ID;
    
    if (type == IEEE80211_FC0_TYPE_MGT) {
        if (subtype == IEEE80211_FC0_SUBTYPE_ASSOC_REQ ||
            subtype == IEEE80211_FC0_SUBTYPE_REASSOC_REQ)
            tx->pm_frame_timeout = htole16(3);
        else if (subtype == IEEE80211_FC0_SUBTYPE_ACTION)
            tx->pm_frame_timeout = htole16(0);
        else
            tx->pm_frame_timeout = htole16(2);
    } else {
        tx->pm_frame_timeout = htole16(0);
    }
    
    len = sizeof(struct iwm_tx_cmd) + sizeof(struct iwm_cmd_header) + hdrlen - TB0_SIZE;
    
    tb1_len = _ALIGN(len, 4);
    /* Tell NIC about any 2-byte padding after MAC header */
    if (tb1_len != len) {
        flags |= IWM_TX_CMD_FLG_MH_PAD;
        tx->offload_assist |= htole16(IWM_TX_CMD_OFFLD_PAD);
    }
    
    tx->driver_txop = 0;
    
    tx->len = htole16(totlen);
    tx->tid_tspec = tid;
    tx->life_time = htole32(rocLifetime ? rocLifetime : awdlAgg ?
        IWM_TX_CMD_LIFE_TIME_INFINITE :
        awdl ? IWM_TX_CMD_LIFE_TIME_PROBE_RESP : IWM_TX_CMD_LIFE_TIME_INFINITE);
    
    /* Set physical address of "scratch area". */
    tx->dram_lsb_ptr = htole32(data->scratch_paddr);
    tx->dram_msb_ptr = iwm_get_dma_hi_addr(data->scratch_paddr);
    
    /* Copy 802.11 header in TX command. */
    memcpy(((uint8_t *)tx) + sizeof(*tx), wh, hdrlen);
    
    if  (k != NULL && k->k_cipher == IEEE80211_CIPHER_CCMP) {
        /* Trim 802.11 header and prepend CCMP IV. */
        mbuf_adj(m, hdrlen - IEEE80211_CCMP_HDRLEN);
        ivp = mtod(m, u_int8_t *);
        k->k_tsc++;    /* increment the 48-bit PN */
        ivp[0] = k->k_tsc; /* PN0 */
        ivp[1] = k->k_tsc >> 8; /* PN1 */
        ivp[2] = 0;        /* Rsvd */
        ivp[3] = k->k_id << 6 | IEEE80211_WEP_EXTIV;
        ivp[4] = k->k_tsc >> 16; /* PN2 */
        ivp[5] = k->k_tsc >> 24; /* PN3 */
        ivp[6] = k->k_tsc >> 32; /* PN4 */
        ivp[7] = k->k_tsc >> 40; /* PN5 */
        
        tx->sec_ctl = IWM_TX_CMD_SEC_CCM;
        memcpy(tx->key, k->k_key, MIN(sizeof(tx->key), k->k_len));
    } else {
        /* Trim 802.11 header. */
        mbuf_adj(m, hdrlen);
        tx->sec_ctl = 0;
    }
    
    flags |= (iwm_coex_tx_prio(sc, wh, ac) << IWM_TX_CMD_FLG_BT_PRIO_POS);
    if ((!awdl || rocLifetime) && !hasqos)
        flags |= IWM_TX_CMD_FLG_SEQ_CTL;
    
    tx->tx_flags |= htole32(flags);
    
    nsegs = bus_dmamap_packet(data->map, m, &segs[0], IWM_NUM_OF_TBS - 2, false);
    //    XYLog("map frame dm_nsegs=%d\n", data->map->dm_nsegs);
    if (nsegs == 0) {
        XYLog("%s: can't map mbuf (error %d)\n", DEVNAME(sc), data->map->dm_nsegs);
        mbuf_freem(m);
        return ENOMEM;
    }
#if defined(ITL_AWDL_NATIVE) && defined(AIRPORT_VTD)
    if (rocLifetime && !iwm_awdl_roc_may_tx(rocLifetime)) {
        mbuf_freem(m);
        return EAGAIN;
    }
#endif
    data->m = m;
    data->in = in;
    data->txmcs = ni->ni_txmcs;
    data->txrate = ni->ni_txrate;
    data->totlen = totlen;
    memcpy(&data->fc, &wh->i_fc[0], sizeof(uint16_t));
    data->info.band = IEEE80211_IS_CHAN_2GHZ(ni->ni_chan) ? NL80211_BAND_2GHZ : NL80211_BAND_5GHZ;
    
    DPRINTFN(3, ("sending data: 嘤嘤嘤 qid=%d idx=%d len=%d nsegs=%d txflags=0x%08x rate_n_flags=0x%08x rateidx=%u txmcs=%d ni_txrate=%d\n",
                 ring->qid, ring->cur, totlen, nsegs, le32toh(tx->tx_flags),
                 le32toh(tx->rate_n_flags), tx->initial_rate_index,
                 data->txmcs,
                 data->txrate));
    
    /* Fill TX descriptor. */
    desc->num_tbs = 2 + nsegs;
    
    desc->tbs[0].lo = htole32(data->cmd_paddr);
    desc->tbs[0].hi_n_len = htole16(iwm_get_dma_hi_addr(data->cmd_paddr) |
                                    (TB0_SIZE << 4));
    desc->tbs[1].lo = htole32(data->cmd_paddr + TB0_SIZE);
    desc->tbs[1].hi_n_len = htole16(iwm_get_dma_hi_addr(data->cmd_paddr) |
                                    (tb1_len << 4));
    
    /* Other DMA segments are for data payload. */
    for (i = 0; i < nsegs; i++) {
        seg = &segs[i];
        desc->tbs[i+2].lo = htole32(seg->location);
        desc->tbs[i+2].hi_n_len =
        htole16(iwm_get_dma_hi_addr(seg->location)
                | ((seg->length) << 4));
//        XYLog("DMA segments index=%d location=0x%llx length=%llu", i, seg->location, seg->length);
    }
//    XYLog("----------end sending data------\n");
    
    //        bus_dmamap_sync(sc->sc_dmat, data->map, 0, data->map->dm_mapsize,
    //            BUS_DMASYNC_PREWRITE);
    //        bus_dmamap_sync(sc->sc_dmat, ring->cmd_dma.map,
    //            (char *)(void *)cmd - (char *)(void *)ring->cmd_dma.vaddr,
    //            sizeof (*cmd), BUS_DMASYNC_PREWRITE);
    //        bus_dmamap_sync(sc->sc_dmat, ring->desc_dma.map,
    //            (char *)(void *)desc - (char *)(void *)ring->desc_dma.vaddr,
    //            sizeof (*desc), BUS_DMASYNC_PREWRITE);
    
    iwm_update_sched(sc, ring->qid, ring->cur, tx->sta_id, le16toh(tx->len));
    
    /* Kick TX ring. */
    ring->cur = (ring->cur + 1) % IWM_TX_RING_COUNT;
    if (!rocLifetime)
        IWM_WRITE(sc, IWM_HBUS_TARG_WRPTR, ring->qid << 8 | ring->cur);
    
    /* Mark TX ring as full if we reach a certain threshold. */
    if (++ring->queued > IWM_TX_RING_HIMARK && !awdl) {
//        XYLog("%s qid=%d sc->qfullmsk is FULL ring->cur=%d ring->queued=%d\n", __FUNCTION__, ring->qid, ring->cur, ring->queued);
        sc->qfullmsk |= 1 << ring->qid;
    }
    if (rocLifetime) {
        OSSynchronizeIO();
        IWM_WRITE(sc, IWM_HBUS_TARG_WRPTR, ring->qid << 8 | ring->cur);
    }
    
    if (!awdl && (ic->ic_if.if_flags & IFF_UP))
        sc->sc_tx_timer[ring->qid] = 15;
    
#ifdef AIRPORT_WCL
    if (!awdl && type == IEEE80211_FC0_TYPE_DATA && !(subtype & IEEE80211_FC0_SUBTYPE_NODATA))
        ++ic->ic_wcl_tx_packets[trafficAC];
#endif
    return 0;
}

#define IWM_TX_CRC_SIZE 4
#define IWM_TX_DELIMITER_SIZE 4

void ItlIwm::
iwm_update_sched(struct iwm_softc *sc, int qid, int cur, uint8_t sta_id, uint16_t len)
{
    DPRINTFN(3, ("%s qid=%d cur=%d sta=%d len=%d\n", __FUNCTION__, qid, cur, sta_id, len));

    struct iwm_agn_scd_bc_tbl *scd_bc_tbl;
    uint8_t sec_ctl = 0;
    uint16_t bc_ent;
    if (sta_id != IWM_MONITOR_STA_ID && sta_id != IWM_AUX_STA_ID) {
        struct iwm_tx_ring *txq = &sc->txq[qid];
        iwm_tx_cmd *tx = (struct iwm_tx_cmd *)txq->cmd;
        sec_ctl = tx->sec_ctl;
    }

    scd_bc_tbl = (struct iwm_agn_scd_bc_tbl *)sc->sched_dma.vaddr;
    len += (IWM_TX_CRC_SIZE + IWM_TX_DELIMITER_SIZE);

    switch (sec_ctl & IWM_TX_CMD_SEC_MSK) {
    case IWM_TX_CMD_SEC_CCM:
        len += IEEE80211_CCMP_MICLEN;
        break;
    case IWM_TX_CMD_SEC_TKIP:
        len += IEEE80211_TKIP_ICVLEN;
        break;
    case IWM_TX_CMD_SEC_WEP:
        len += IEEE80211_WEP_IVLEN + IEEE80211_WEP_ICVLEN;
        break;
    }

    len = howmany(len, 4);
    bc_ent = htole16(len | (sta_id << 12));
    scd_bc_tbl[qid].tfd_offset[cur] = bc_ent;
    if (cur < IWM_TFD_QUEUE_SIZE_BC_DUP) {
        scd_bc_tbl[qid].tfd_offset[IWM_TFD_QUEUE_SIZE_MAX + cur] = bc_ent;
    }
}

void ItlIwm::
iwm_reset_sched(struct iwm_softc *sc, int qid, int idx, uint8_t sta_id)
{
    DPRINTFN(3, ("%s qid=%d idx=%d\n", __FUNCTION__, qid, idx));
    
    struct iwm_agn_scd_bc_tbl *scd_bc_tbl;
    uint16_t val;
    
    scd_bc_tbl = (struct iwm_agn_scd_bc_tbl *)sc->sched_dma.vaddr;
    
    val = htole16(1 | (sta_id << 12));
    
    /* Update TX scheduler. */
    scd_bc_tbl[qid].tfd_offset[idx] = val;
    if (idx < IWM_TFD_QUEUE_SIZE_BC_DUP)
        scd_bc_tbl[qid].tfd_offset[IWM_TFD_QUEUE_SIZE_MAX + idx] = val;
}

int ItlIwm::
iwm_flush_tx_path(struct iwm_softc *sc, int tfd_queue_msk)
{
    struct iwm_tx_path_flush_cmd_v1 flush_cmd = {
        .queues_ctl = htole32(tfd_queue_msk),
        .flush_ctl = htole16(IWM_DUMP_TX_FIFO_FLUSH),
    };
    int err;
    
    err = iwm_send_cmd_pdu(sc, IWM_TXPATH_FLUSH, 0,
                           sizeof(flush_cmd), &flush_cmd);
    if (err)
        XYLog("%s: Flushing tx queue failed: %d\n", DEVNAME(sc), err);
    return err;
}

#if defined(ITL_AWDL_NATIVE) && defined(AIRPORT_VTD)
// Queue/station command order and fixed rates tested on AC3168 by watson-a
// (ForbiddenItlwm-3168, iwm-awdl-3168). This path uses iwm's DMA builder.
int ItlIwm::
iwm_awdl_tx_setup(struct iwm_softc *sc, uint32_t macIdAndColor)
{
    const int generation = sc->sc_generation;
    const unsigned epoch = awdlEpoch;
    const auto live = [&] {
        return epoch == awdlEpoch && generation == sc->sc_generation && !awdlBlocked && !dmaDetaching;
    };
    auto &ring = sc->txq[kIwmAwdlTxQueue];
    // -itlawdlunassoc: in standalone mode there is no station link (state is not
    // RUN); the listener MAC is the only MAC on the PHY and TX is independent
    // of the BSS station, so the RUN check only applies to the associated path.
    if (!live() || !isset(sc->sc_enabled_capa, IWM_UCODE_TLV_CAPA_DQA_SUPPORT) ||
        sc->sc_ic.ic_opmode != IEEE80211_M_STA ||
        (sc->sc_ic.ic_state != IEEE80211_S_RUN && !awdlStandaloneBound) ||
        !ring.desc || !ring.cmd || ring.queued || awdlTx.generation == generation)
        return EBUSY;

    awdlTx.staResult = 0;
    // D11: the AP link may already own this aggregate queue for its own TID 7.
    // iwm_enable_txq() would silently return 0 without reconfiguring it, so
    // refuse instead of hijacking a live station queue.
    if (sc->agg_queue_mask & (1 << kIwmAwdlTxQueue)) {
        awdlTx.queueResult = EBUSY;
        ++awdlTx.queueConflict;
        return EBUSY;
    }
    if (!iwm_nic_lock(sc)) {
        awdlTx.queueResult = EBUSY;
        return EBUSY;
    }
    // Queue 17 on the monitor station is the non-aggregated AWDL path for
    // action/group frames and single-frame fallback. BA aggregation uses the
    // dedicated peer station + queue 10 set up by iwm_awdl_ba_apply().
    const int queueTid = IWM_MAX_TID_COUNT;
    const int queueAgg = 0;
    const int queueErr = iwm_enable_txq(sc, IWM_MONITOR_STA_ID, kIwmAwdlTxQueue,
                                       IWM_TX_FIFO_BE, 0, queueTid, queueAgg);
    if (epoch == awdlEpoch && generation == sc->sc_generation && !dmaDetaching)
        iwm_nic_unlock(sc);
    if (!live())
        return ECANCELED;
    awdlTx.queueResult = queueErr;
    if (queueErr)
        return queueErr;

    awdlMacIdColor = macIdAndColor;
    const bool awdl5GHz = sc->sc_awdl_channel && sc->sc_awdl_channel < IEEE80211_CHAN_MAX &&
        !IEEE80211_IS_CHAN_2GHZ(&sc->sc_ic.ic_channels[sc->sc_awdl_channel]);
    const bool wantVht80 = awdlVht80 && awdlMimo2x2 && awdl5GHz &&
        (awdlMultiActive ? (awdlMultiWidth == 80)
         : (awdlStandaloneBound ||
            (sc->sc_ic.ic_bss != nullptr &&
             sc->sc_ic.ic_state >= IEEE80211_S_ASSOC &&
             (sc->sc_ic.ic_bss->ni_chw == IEEE80211_CHAN_WIDTH_80 ||
              sc->sc_ic.ic_bss->ni_chw == IEEE80211_CHAN_WIDTH_160))));
    const bool haveStaType = isset(sc->sc_ucode_api, IWM_UCODE_TLV_API_STA_TYPE);
    bool useVht80 = wantVht80;
    uint32_t status = IWM_ADD_STA_SUCCESS;
    int err;
    for (;;) {
        struct iwm_add_sta_cmd cmd{};
        cmd.sta_id = IWM_MONITOR_STA_ID;
        cmd.mac_id_n_color = htole32(macIdAndColor);
        cmd.tfd_queue_msk = htole32(1U << kIwmAwdlTxQueue);
        cmd.tid_disable_tx = htole16(0xffff);
        cmd.station_flags = htole32((useVht80 ? IWM_STA_FLG_FAT_EN_80MHZ : IWM_STA_FLG_FAT_EN_20MHZ) |
            (awdlMimo2x2 ? IWM_STA_FLG_MIMO_EN_MIMO2 : IWM_STA_FLG_MIMO_EN_SISO));
        cmd.station_flags_msk = htole32(IWM_STA_FLG_FAT_EN_MSK | IWM_STA_FLG_MIMO_EN_MSK);
        if (haveStaType)
            cmd.station_type = IWM_STA_GENERAL_PURPOSE;
        status = IWM_ADD_STA_SUCCESS;
        err = iwm_send_cmd_pdu_status(sc, IWM_ADD_STA,
            haveStaType ? sizeof(cmd) : sizeof(struct iwm_add_sta_cmd_v7), &cmd, &status);
        if (!live())
            return ECANCELED;
        if (!err && (status & IWM_ADD_STA_STATUS_MASK) != IWM_ADD_STA_SUCCESS)
            err = EIO;
        if (!err)
            break;
        if (useVht80) {
            /* Keep AWDL alive if the firmware rejects 80 MHz station flags. */
            useVht80 = false;
            ++awdlVht80Fallbacks;
            continue;
        }
        break;
    }
    awdlVht80Active = useVht80 && !err;
    awdlTx.staResult = err;
    if (err) {
        // The queue already names this station. Recovery resets both if ADD failed.
        return err;
    }
    awdlTx.generation = generation;
    awdlTx.ready = true;
    return 0;
}

int ItlIwm::
iwm_awdl_tx_teardown(struct iwm_softc *sc)
{
    const int generation = sc->sc_generation;
    const unsigned epoch = awdlEpoch;
    const auto live = [&] {
        return epoch == awdlEpoch && generation == sc->sc_generation && !awdlBlocked && !dmaDetaching;
    };
    if (!awdlTx.ready || awdlTx.generation != generation)
        return 0;
    if (!live())
        return ECANCELED;
    awdlTx.ready = false;
    uint32_t awdlFlushMask = 1U << kIwmAwdlTxQueue;
    if (awdlAggQueueEnabled)
        awdlFlushMask |= 1U << awdlAggQueue;
    int err = iwm_flush_tx_path(sc, awdlFlushMask);
    if (!live())
        return ECANCELED;
    if (err)
        return err;

    // Stop the peer station's RX BA / TX TID / queue before removing the station.
    // Same ordering that avoids LMAC assert 0x21A0 on Intel 9000 DQA.
    if (awdlPeerStaCreated) {
        const bool haveStaType = isset(sc->sc_ucode_api, IWM_UCODE_TLV_API_STA_TYPE);
        for (unsigned i = 0; i < kIwmAwdlRxBaMaxSlots; ++i) {
            auto &slot = awdlRxBaSlots[i];
            if (!slot.applied || slot.baid == 0xff)
                continue;
            struct iwm_add_sta_cmd rxRm{};
            rxRm.sta_id = kIwmAwdlPeerStaId;
            rxRm.mac_id_n_color = htole32(awdlMacIdColor);
            rxRm.add_modify = IWM_STA_MODE_MODIFY;
            rxRm.modify_mask = IWM_STA_MODIFY_REMOVE_BA_TID;
            rxRm.remove_immediate_ba_tid = slot.tid;
            if (haveStaType)
                rxRm.station_type = IWM_STA_LINK;
            iwm_send_cmd_pdu(sc, IWM_ADD_STA, 0,
                haveStaType ? sizeof(rxRm) : sizeof(struct iwm_add_sta_cmd_v7), &rxRm);
            if (!live())
                return ECANCELED;
            slot.applied = false;
            slot.baid = 0xff;
            slot.tid = 0;
            slot.ssn = 0;
            slot.lastUsedUS = 0;
            slot.reorder.reset([](mbuf_t drop) { mbuf_freem(drop); });
        }
        awdlRxBaApplied = false;
        awdlRxBaBaid = 0xff;
        awdlRxBaTid = 0;
        awdlRxBaSsn = 0;
        if (awdlAggQueueEnabled) {
            struct iwm_add_sta_cmd peerStop{};
            peerStop.sta_id = kIwmAwdlPeerStaId;
            peerStop.mac_id_n_color = htole32(awdlMacIdColor);
            peerStop.add_modify = IWM_STA_MODE_MODIFY;
            peerStop.modify_mask = IWM_STA_MODIFY_TID_DISABLE_TX;
            peerStop.tid_disable_tx = htole16(0xffff);
            peerStop.station_flags_msk = htole32(IWM_STA_FLG_DISABLE_TX);
            peerStop.station_flags = 0;
            if (haveStaType)
                peerStop.station_type = IWM_STA_LINK;
            iwm_send_cmd_pdu(sc, IWM_ADD_STA, 0,
                haveStaType ? sizeof(peerStop) : sizeof(struct iwm_add_sta_cmd_v7), &peerStop);
            awdlPeerTxPaused = false;
            if (!live())
                return ECANCELED;

            struct iwm_scd_txq_cfg_cmd aggq{};
            aggq.scd_queue = awdlAggQueue;
            aggq.enable = IWM_SCD_CFG_DISABLE_QUEUE;
            aggq.sta_id = kIwmAwdlPeerStaId;
            aggq.tid = awdlBaTidActive;
            err = iwm_send_cmd_pdu(sc, IWM_SCD_QUEUE_CFG, 0, sizeof(aggq), &aggq);
            if (!live())
                return ECANCELED;
            if (err)
                return err;
            awdlAggQueueEnabled = false;
        }
        struct iwm_rm_sta_cmd peerRm{};
        peerRm.sta_id = kIwmAwdlPeerStaId;
        err = iwm_send_cmd_pdu(sc, IWM_REMOVE_STA, 0, sizeof(peerRm), &peerRm);
        if (!live())
            return ECANCELED;
        if (err)
            return err;
        awdlPeerStaCreated = false;
        awdlPeerTxPaused = false;
        awdlBaPeerWindow = 0;
        memset(awdlPeerStaAddr, 0, sizeof(awdlPeerStaAddr));
        iwm_reset_tx_ring(sc, &sc->txq[awdlAggQueue]);
    }

    // Disable the monitor queue while its station still exists. Reversing
    // these two commands caused firmware assert 0x219F in the AC3168 tests.
    struct iwm_scd_txq_cfg_cmd queue{};
    queue.scd_queue = kIwmAwdlTxQueue;
    queue.enable = IWM_SCD_CFG_DISABLE_QUEUE;
    queue.sta_id = IWM_MONITOR_STA_ID;
    queue.tid = IWM_MAX_TID_COUNT;
    err = iwm_send_cmd_pdu(sc, IWM_SCD_QUEUE_CFG, 0, sizeof(queue), &queue);
    if (!live())
        return ECANCELED;
    if (err)
        return err;

    struct iwm_rm_sta_cmd station{};
    station.sta_id = IWM_MONITOR_STA_ID;
    err = iwm_send_cmd_pdu(sc, IWM_REMOVE_STA, 0, sizeof(station), &station);
    if (!live())
        return ECANCELED;
    if (err)
        return err;

    iwm_reset_tx_ring(sc, &sc->txq[kIwmAwdlTxQueue]);
    iwm_awdl_tx_reset();
    return 0;
}

static bool iwmAwdlHasAddr(const uint8_t *addr)
{
    static constexpr uint8_t kZero[ETHER_ADDR_LEN] = {};
    return addr && memcmp(addr, kZero, sizeof(kZero)) != 0;
}

void ItlIwm::
iwm_awdl_election_reset()
{
    awdlElection.reset();
    awdlElectionNow = {};
    awdlElectionRunUS = 0;
    awdlElectionLastMacChoiceVer = 0;
    const uint32_t v = awdlElectSnapVer;
    __atomic_store_n(&awdlElectSnapVer, v + 1U, __ATOMIC_RELEASE);
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    awdlElectSnap = {};
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    __atomic_store_n(&awdlElectSnapVer, v + 2U, __ATOMIC_RELEASE);
}

void ItlIwm::
iwm_awdl_election_run(struct iwm_softc *sc, uint64_t nowUS)
{
    if (!awdlElectionEnabled || !itlAWDLSelfKnown || !iwmAwdlHasAddr(sc->sc_awdl_addr))
        return;
    // Single-channel standalone or dual-PHY iwm cannot visit ch 6, so cap
    // advertised/election selfMetric below real Apple devices (typically 400-540)
    // to follow them as clock master instead of hijacking Master and stalling
    // Slot 8..15 RX.
    static constexpr uint32_t kIwmStandaloneSelfMetricCap = 60U;
    const uint32_t selfMetricCap = (awdlStandaloneBound || awdlMultiActive) ? kIwmStandaloneSelfMetricCap : 0U;
    const uint32_t effectiveSelfMetric = (selfMetricCap && itlAWDLSelfMetric > selfMetricCap)
        ? selfMetricCap : itlAWDLSelfMetric;
    ItlAWDL::AppleElectionInputs in{};
    in.selfMetric = effectiveSelfMetric;
    in.selfCounter = itlAWDLSelfCounter;
    const int32_t fromMacOS = itlAWDLElectionRssiFromMacOS;
    const bool relaxed = fromMacOS && fromMacOS <= -78;
    in.minRssi5Dbm = relaxed ? -78 : -65;
    in.hostEdgeDbm = relaxed ? -58 : -45;
    in.haveElectionId = itlAWDLSelfElectionIdKnown != 0;
    in.electionId = itlAWDLSelfElectionId;
    ItlAWDL::ElectionResult r = awdlElection.runApple(sc->sc_awdl_addr, in, nowUS);

    ItlAWDL::MacOSElectionChoice choice{};
    const uint32_t v = itlAWDLMacChoiceVersion;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    memcpy(&choice, &itlAWDLMacChoice, sizeof(choice));
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    if (v && !(v & 1) && v == itlAWDLMacChoiceVersion) {
        awdlElectionLastMacChoiceVer = v;
        // In standalone mode, do not let macOS override a follower choice back
        // to self-master (hopCount == 0) using its uncapped metric.
        if (!selfMetricCap || choice.hopCount > 0 || !r.following) {
            bool resolved = false;
            const ItlAWDL::ElectionResult m =
                awdlElection.runMacOS(sc->sc_awdl_addr, choice, nowUS, &resolved, itlAWDLSelfCounter);
            if (resolved) {
                ItlAWDL::ElectionResult kept = m;
                kept.weakSkipped = r.weakSkipped;
                kept.legacySkipped = r.legacySkipped;
                kept.idSkipped = r.idSkipped;
                kept.badAwSkipped = r.badAwSkipped;
                kept.olderSkipped = r.olderSkipped;
                kept.loopSkipped = r.loopSkipped;
                if (!kept.following && selfMetricCap && kept.masterMetric > selfMetricCap)
                    kept.masterMetric = selfMetricCap;
                r = kept;
                ++awdlElectionMacOSUsed;
            } else {
                ++awdlElectionMacOSFallback;
            }
        } else {
            ++awdlElectionMacOSFallback;
        }
    } else {
        ++awdlElectionMacOSFallback;
    }

    const bool bulkPeerActive = awdlPeerStaCreated && iwmAwdlHasAddr(awdlPeerStaAddr) &&
        ((awdlPeerStaLastBigUS && nowUS >= awdlPeerStaLastBigUS && nowUS - awdlPeerStaLastBigUS < 3000000ULL) ||
         (awdlBigTxUS && nowUS >= awdlBigTxUS && nowUS - awdlBigTxUS < 3000000ULL) ||
         (awdlBigRxUS && nowUS >= awdlBigRxUS && nowUS - awdlBigRxUS < 3000000ULL));
    if (bulkPeerActive) {
        bool pinnedOk = false;
        const ItlAWDL::ElectionResult pinned = awdlElection.runPinnedPeer(
            sc->sc_awdl_addr, awdlPeerStaAddr, effectiveSelfMetric, itlAWDLSelfCounter, nowUS, &pinnedOk);
        if (pinnedOk && (!r.following || !r.clockValid || memcmp(r.master, pinned.master, 6) != 0)) {
            ItlAWDL::ElectionResult kept = pinned;
            kept.weakSkipped = r.weakSkipped;
            kept.legacySkipped = r.legacySkipped;
            kept.idSkipped = r.idSkipped;
            kept.badAwSkipped = r.badAwSkipped;
            kept.olderSkipped = r.olderSkipped;
            kept.loopSkipped = r.loopSkipped;
            r = kept;
            ++awdlElectionPinned;
        }
    }

    if (awdlElectionRunUS == 0 ||
        memcmp(r.master, awdlElectionNow.master, 6) != 0 ||
        memcmp(r.sync, awdlElectionNow.sync, 6) != 0) {
        if (awdlElectionRunUS != 0)
            ++awdlElectionChanges;
        awdlSyncSched.hasLastSlot = false;
    }
    awdlElectionNow = r;
    awdlElectionRunUS = nowUS;
    if (r.clockValid)
        ++awdlElectionClocked;

    IwmElectionSnapshot snap{};
    snap.active = true;
    snap.following = r.following;
    snap.clockValid = r.clockValid;
    snap.runUS = nowUS;
    memcpy(snap.advert.master, r.master, 6);
    memcpy(snap.advert.sync, r.sync, 6);
    snap.advert.height = r.height;
    snap.advert.masterMetric = r.masterMetric;
    snap.advert.masterCounter = r.masterCounter;
    snap.advert.selfMetric = selfMetricCap;
    snap.clock = r.clockValid ? r.clock : ItlAWDL::ownClock();
    const uint32_t sv = awdlElectSnapVer;
    __atomic_store_n(&awdlElectSnapVer, sv + 1U, __ATOMIC_RELEASE);
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    awdlElectSnap = snap;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    __atomic_store_n(&awdlElectSnapVer, sv + 2U, __ATOMIC_RELEASE);
}

void ItlIwm::
iwm_awdl_umi_done(bool acked)
{
    if (!awdlUmiInFlight)
        return;
    uint8_t peer[6];
    memcpy(peer, awdlUmiInFlightPeer, 6);
    awdlUmiInFlight = false;
    awdlUmiInFlightSlot = -1;
    ++(acked ? awdlUmiAcked : awdlUmiFailed);
    itlAWDLUmiTxResult(getController(), peer, acked);
}

void ItlIwm::
iwm_awdl_tx_reset()
{
    iwm_awdl_umi_done(false);
    awdlSyncSched.reset();
    iwm_awdl_election_reset();
    awdlTx.ready = false;
    awdlTx.halted = false;
    awdlVht80Active = false;
    // A Block Ack agreement belongs to the AWDL session that negotiated it.
    // Keeping awdlBaAccepted across teardown made the next AirDrop skip the
    // ADDBA handshake, enable TID7 and install LQ against a session the peer
    // no longer had: aggregates went out with txed>0 / txed_2_done=0 and
    // the firmware eventually raised firmware-sw-error.
    awdlBaAccepted = false;
    awdlBaTried = false;
    awdlBaAttempts = 0;
    awdlBaNextTryUS = 0;
    awdlBaBlock = 0;
    awdlBaAnswers = 0;
    awdlBaStatus = 0xffff;
    awdlBaStaApplied = false;
    awdlBaTxDelbaPending = false;
    awdlPeerStaCreated = false;
    awdlPeerTxPaused = false;
    awdlBaPeerWindow = 0;
    memset(awdlPeerStaAddr, 0, sizeof(awdlPeerStaAddr));
    awdlPeerStaLastDataUS = 0;
    awdlPeerStaLastBigUS = 0;
    awdlPeerStaSwitchPending = false;
    awdlPeerStaSwitching = false;
    memset(awdlPeerStaSwitchAddr, 0, sizeof(awdlPeerStaSwitchAddr));
    memset(awdlPinCandAddr, 0, sizeof(awdlPinCandAddr));
    awdlPinCandCount = 0;
    awdlAggQueueEnabled = false;
    awdlAggQueueResult = 0;
    awdlBaTidChosen = false;
    awdlRxBaPending = false;
    for (unsigned i = 0; i < kIwmAwdlRxBaMaxSlots; ++i) {
        awdlRxBaSlots[i].applied = false;
        awdlRxBaSlots[i].tid = 0;
        awdlRxBaSlots[i].baid = 0xff;
        awdlRxBaSlots[i].ssn = 0;
        awdlRxBaSlots[i].lastUsedUS = 0;
    }
    awdlRxBaApplied = false;
    awdlRxBaTid = 0;
    awdlRxBaBaid = 0xff;
    awdlRxBaSsn = 0;
    iwm_awdl_rx_reorder_reset();
    iwm_awdl_rate_reset();
    awdlAwSyncGate.resetState();
    awdlDataActivity.clear();
    awdlBaTidActive = uint8_t(kAwdlBaTid);
    awdlAggQueue = kIwmAwdlAggQueue;
    awdlBaSeq = 0;
    awdlBaStartSeq = 0;
    awdlLqArmed = false;
    awdlLqApplied = false;
    awdlDataPeerPinnedUS = 0;
    awdlTx.generation = -1;
    awdlTx.lastProgress = 0;
    awdlTx.lastSync = 0;
    awdlTx.lastData = 0;
    awdlTx.txGapCount = 0;
    awdlTx.txGapOver1ms = 0;
    awdlTx.txGapOver3ms = 0;
    awdlTx.txGapOver5ms = 0;
    awdlTx.txGapMaxUS = 0;
    awdlTx.txGapSumUS = 0;
    awdlTx.txLastSubmitUS = 0;
    // -itlawdlresync: an AP <-> standalone switch tears the whole session down.
    // Only a schedule that had been refuted (known()==false, which blocked the
    // ADDBA request forever until AirDrop was reopened on both ends) is reset.
    if (awdlResyncOnSwitch && !awdlAwSyncSched.known()) {
        awdlAwSyncSched.reset();
        awdlAwSyncHeardUS = 0;
    }
}

int ItlIwm::
iwm_awdl_ensure_peer_sta(struct iwm_softc *sc, const uint8_t *peerAddr)
{
    if (!awdlTx.ready || awdlTx.generation != sc->sc_generation || dmaDetaching)
        return EAGAIN;
    if (!iwmAwdlHasAddr(peerAddr))
        return EINVAL;
    if (awdlPeerStaCreated)
        return memcmp(awdlPeerStaAddr, peerAddr, ETHER_ADDR_LEN) == 0 ? 0 : EBUSY;
    const bool haveStaType = isset(sc->sc_ucode_api, IWM_UCODE_TLV_API_STA_TYPE);
    struct iwm_add_sta_cmd add{};
    add.sta_id = kIwmAwdlPeerStaId;
    add.mac_id_n_color = htole32(awdlMacIdColor);
    memcpy(add.addr, peerAddr, ETHER_ADDR_LEN);
    add.tid_disable_tx = htole16(0xffff);
    add.station_flags = htole32((awdlVht80Active ? IWM_STA_FLG_FAT_EN_80MHZ : IWM_STA_FLG_FAT_EN_20MHZ) |
        (awdlMimo2x2 ? IWM_STA_FLG_MIMO_EN_MIMO2 : IWM_STA_FLG_MIMO_EN_SISO) |
        IWM_STA_FLG_MAX_AGG_SIZE_1024K | ItlAWDL::iwmMpduDensityFlag(awdlBaMpduDensUS));
    add.station_flags_msk = htole32(IWM_STA_FLG_FAT_EN_MSK | IWM_STA_FLG_MIMO_EN_MSK |
        IWM_STA_FLG_MAX_AGG_SIZE_MSK | IWM_STA_FLG_AGG_MPDU_DENS_MSK);
    if (haveStaType)
        add.station_type = IWM_STA_LINK;
    uint32_t st = IWM_ADD_STA_SUCCESS;
    const int err = iwm_send_cmd_pdu_status(sc, IWM_ADD_STA,
        haveStaType ? sizeof(add) : sizeof(struct iwm_add_sta_cmd_v7), &add, &st);
    awdlBaStaResult = err ? uint32_t(err) : st;
    if (err || (st & IWM_ADD_STA_STATUS_MASK) != IWM_ADD_STA_SUCCESS)
        return err ? err : EIO;
    awdlPeerStaCreated = true;
    memcpy(awdlPeerStaAddr, peerAddr, ETHER_ADDR_LEN);
    awdlPeerStaLastDataUS = iwmAwdlTxUptimeUS();
    awdlPeerStaLastBigUS = 0;
    return 0;
}

// M2c probe: ask the peer for a Block Ack session on TID 0. Nothing changes in
// the data path yet; this only proves whether the peer agrees, which decides
// the shape of the aggregation work that follows.
// The firmware only aggregates on a TID it was told to transmit on, and the
// queue setup disables every TID. Once the peer agrees, re-issue ADD_STA with
// TID 0 enabled; the queue, station id and rates stay exactly as they were.
int ItlIwm::
iwm_awdl_ba_apply(struct iwm_softc *sc)
{
    if (awdlBaStaApplied)
        return 0;
    if (!awdlTx.ready || awdlTx.generation != sc->sc_generation)
        return 0;
    if (!iwmAwdlHasAddr(awdlAwSyncAddr))
        return 0;
    const bool haveStaType = isset(sc->sc_ucode_api, IWM_UCODE_TLV_API_STA_TYPE);

    // 1) Dedicated peer station (sta_id 3). Monitor station 2 stays the
    // non-aggregated AWDL injection path.
    const int staErr = iwm_awdl_ensure_peer_sta(sc, awdlAwSyncAddr);
    if (staErr)
        return staErr;

    // 2) Dedicated aggregate queue with chosen TID, as in LLuptak agg_enable().
    if (!awdlAggQueueEnabled) {
        if (sc->agg_queue_mask & (1U << awdlAggQueue)) {
            awdlAggQueueResult = EBUSY;
            return EBUSY;
        }
        if (!iwm_nic_lock(sc)) {
            awdlAggQueueResult = EBUSY;
            return EBUSY;
        }
        // -itlwaggvo puts the aggregate queue on the VO FIFO instead of BE.
        const int err = iwm_enable_txq(sc, kIwmAwdlPeerStaId, awdlAggQueue,
            awdlAggVo ? IWM_TX_FIFO_VO : IWM_TX_FIFO_BE, 0, awdlBaTidActive, 1);
        iwm_nic_unlock(sc);
        awdlAggQueueResult = err ? uint32_t(err) : 0;
        if (err) {
            awdlBaStaResult = uint32_t(err);
            return err;
        }
        awdlAggQueueEnabled = true;
    }

    // 3) Bind queue 10 to the peer station and enable TID 0 TX A-MPDU.
    struct iwm_add_sta_cmd cmd{};
    cmd.sta_id = kIwmAwdlPeerStaId;
    cmd.add_modify = IWM_STA_MODE_MODIFY;
    cmd.modify_mask = IWM_STA_MODIFY_QUEUES | IWM_STA_MODIFY_TID_DISABLE_TX;
    cmd.mac_id_n_color = htole32(awdlMacIdColor);
    cmd.tfd_queue_msk = htole32(1U << awdlAggQueue);
    cmd.tid_disable_tx = htole16(uint16_t(~(1U << awdlBaTidActive)));
    cmd.station_flags = htole32((awdlVht80Active ? IWM_STA_FLG_FAT_EN_80MHZ : IWM_STA_FLG_FAT_EN_20MHZ) |
        (awdlMimo2x2 ? IWM_STA_FLG_MIMO_EN_MIMO2 : IWM_STA_FLG_MIMO_EN_SISO) |
        IWM_STA_FLG_MAX_AGG_SIZE_1024K | ItlAWDL::iwmMpduDensityFlag(awdlBaMpduDensUS));
    cmd.station_flags_msk = htole32(IWM_STA_FLG_FAT_EN_MSK | IWM_STA_FLG_MIMO_EN_MSK |
        IWM_STA_FLG_MAX_AGG_SIZE_MSK | IWM_STA_FLG_AGG_MPDU_DENS_MSK);
    if (haveStaType)
        cmd.station_type = IWM_STA_LINK;
    uint32_t status = IWM_ADD_STA_SUCCESS;
    const int err = iwm_send_cmd_pdu_status(sc, IWM_ADD_STA,
        haveStaType ? sizeof(cmd) : sizeof(struct iwm_add_sta_cmd_v7), &cmd, &status);
    awdlBaStaResult = err ? uint32_t(err) : status;
    if (!err && (status & IWM_ADD_STA_STATUS_MASK) == IWM_ADD_STA_SUCCESS) {
        // Fresh BA window: start the QoS TID0 stream at the SSN we put in the
        // ADDBA Request (0), independent of how far awdlDataSeq ran during the
        // handshake wait. The peer's 64-frame window expects this exact value.
        awdlBaSeq = awdlBaStartSeq;
        awdlBaStaApplied = true;
    }
    return err;
}

// Safely tear down only the AWDL TX aggregation queue/TID after the peer sends
// a TX DELBA, keeping the peer station (sta_id 3) and any inbound RX BA session
// intact, then reset TX BA negotiation state so iwm_awdl_ba_request() re-asks.
// Follows the exact flush -> TID_DISABLE_TX -> SCD_CFG_DISABLE_QUEUE ordering
// from iwm_awdl_tx_teardown() to avoid Intel 9000 DQA LMAC assert 0x21A0.
int ItlIwm::
iwm_awdl_ba_tx_delba_recover(struct iwm_softc *sc)
{
    if (!awdlBaEnabled || !awdlBaTxDelbaPending || dmaDetaching)
        return 0;
    const int generation = sc->sc_generation;
    const unsigned epoch = awdlEpoch;
    const auto live = [&] {
        return epoch == awdlEpoch && generation == sc->sc_generation && !awdlBlocked && !dmaDetaching;
    };
    if (!awdlTx.ready || awdlTx.halted || awdlTx.generation != generation) {
        awdlBaTxDelbaPending = false;
        return 0;
    }
    if (!live())
        return ECANCELED;

    // Stop admitting new frames to awdlAggQueue before yielding on firmware commands.
    awdlBaAccepted = false;
    awdlBaStaApplied = false;

    if (awdlPeerStaCreated && awdlAggQueueEnabled) {
        int err = iwm_flush_tx_path(sc, 1U << awdlAggQueue);
        if (!live())
            return ECANCELED;
        if (err)
            return err;

        const bool haveStaType = isset(sc->sc_ucode_api, IWM_UCODE_TLV_API_STA_TYPE);
        struct iwm_add_sta_cmd peerStop{};
        peerStop.sta_id = kIwmAwdlPeerStaId;
        peerStop.mac_id_n_color = htole32(awdlMacIdColor);
        peerStop.add_modify = IWM_STA_MODE_MODIFY;
        peerStop.modify_mask = IWM_STA_MODIFY_TID_DISABLE_TX;
        peerStop.tid_disable_tx = htole16(0xffff);
        peerStop.station_flags_msk = htole32(IWM_STA_FLG_DISABLE_TX);
        peerStop.station_flags = 0;
        if (haveStaType)
            peerStop.station_type = IWM_STA_LINK;
        err = iwm_send_cmd_pdu(sc, IWM_ADD_STA, 0,
            haveStaType ? sizeof(peerStop) : sizeof(struct iwm_add_sta_cmd_v7), &peerStop);
        if (!live())
            return ECANCELED;
        if (err)
            return err;

        struct iwm_scd_txq_cfg_cmd aggq{};
        aggq.scd_queue = awdlAggQueue;
        aggq.enable = IWM_SCD_CFG_DISABLE_QUEUE;
        aggq.sta_id = kIwmAwdlPeerStaId;
        aggq.tid = awdlBaTidActive;
        err = iwm_send_cmd_pdu(sc, IWM_SCD_QUEUE_CFG, 0, sizeof(aggq), &aggq);
        if (!live())
            return ECANCELED;
        if (err)
            return err;

        awdlAggQueueEnabled = false;
        awdlPeerTxPaused = false;
        iwm_reset_tx_ring(sc, &sc->txq[awdlAggQueue]);
    }

    awdlBaTried = false;
    awdlBaAttempts = 0;
    awdlBaNextTryUS = iwmAwdlTxUptimeUS() + 500000ULL;
    awdlBaBlock = 0;
    awdlBaStatus = 0xffff;
    awdlBaPeerWindow = 0;
    awdlPeerTxPaused = false;
    awdlBaSeq = 0;
    awdlBaStartSeq = 0;
    awdlBaTxDelbaPending = false;
    ++awdlBaTxDelbaRecoveries;
    awdlRateStepper.clearWindow();
    return 0;
}

// Safely migrate sta_id=3 from a quiet peer to a newly active AirDrop peer
// using the exact Intel 9000 DQA teardown order (flush -> REMOVE_BA_TID ->
// TID_DISABLE_TX -> SCD_CFG_DISABLE_QUEUE -> REMOVE_STA), then pin the new peer.
int ItlIwm::
iwm_awdl_peer_sta_switch(struct iwm_softc *sc)
{
    if (!awdlPeerStaSwitchPending || !awdlPeerStaCreated || awdlPeerStaSwitching || dmaDetaching)
        return 0;
    const int generation = sc->sc_generation;
    const unsigned epoch = awdlEpoch;
    const auto live = [&] {
        return epoch == awdlEpoch && generation == sc->sc_generation && !awdlBlocked && !dmaDetaching;
    };
    if (!awdlTx.ready || awdlTx.halted || awdlTx.generation != generation) {
        awdlPeerStaSwitchPending = false;
        return 0;
    }
    if (!live())
        return ECANCELED;
    uint8_t nextPeer[ETHER_ADDR_LEN] = {};
    memcpy(nextPeer, awdlPeerStaSwitchAddr, sizeof(nextPeer));
    if (!iwmAwdlHasAddr(nextPeer) || memcmp(nextPeer, awdlPeerStaAddr, ETHER_ADDR_LEN) == 0) {
        awdlPeerStaSwitchPending = false;
        return 0;
    }

    awdlPeerStaSwitching = true;
    awdlPeerStaSwitchPending = false;
    awdlBaAccepted = false;
    awdlBaStaApplied = false;
    if (awdlRxBaPending && memcmp(awdlRxBaReq.peer, nextPeer, ETHER_ADDR_LEN) != 0)
        awdlRxBaPending = false;

    const bool haveStaType = isset(sc->sc_ucode_api, IWM_UCODE_TLV_API_STA_TYPE);
    int err = 0;

    if (awdlAggQueueEnabled) {
        err = iwm_flush_tx_path(sc, 1U << awdlAggQueue);
        if (!live()) {
            awdlPeerStaSwitching = false;
            return ECANCELED;
        }
        if (err) {
            awdlPeerStaSwitching = false;
            return err;
        }
    }

    for (unsigned i = 0; i < kIwmAwdlRxBaMaxSlots; ++i) {
        auto &slot = awdlRxBaSlots[i];
        if (!slot.applied || slot.baid == 0xff)
            continue;
        struct iwm_add_sta_cmd rxRm{};
        rxRm.sta_id = kIwmAwdlPeerStaId;
        rxRm.mac_id_n_color = htole32(awdlMacIdColor);
        rxRm.add_modify = IWM_STA_MODE_MODIFY;
        rxRm.modify_mask = IWM_STA_MODIFY_REMOVE_BA_TID;
        rxRm.remove_immediate_ba_tid = slot.tid;
        if (haveStaType)
            rxRm.station_type = IWM_STA_LINK;
        err = iwm_send_cmd_pdu(sc, IWM_ADD_STA, 0,
            haveStaType ? sizeof(rxRm) : sizeof(struct iwm_add_sta_cmd_v7), &rxRm);
        if (!live()) {
            awdlPeerStaSwitching = false;
            return ECANCELED;
        }
        if (err) {
            awdlPeerStaSwitching = false;
            return err;
        }
        slot.applied = false;
        slot.baid = 0xff;
        slot.tid = 0;
        slot.ssn = 0;
        slot.lastUsedUS = 0;
        slot.reorder.reset([](mbuf_t drop) { mbuf_freem(drop); });
    }
    awdlRxBaApplied = false;
    awdlRxBaBaid = 0xff;
    awdlRxBaTid = 0;
    awdlRxBaSsn = 0;

    if (awdlAggQueueEnabled) {
        struct iwm_add_sta_cmd peerStop{};
        peerStop.sta_id = kIwmAwdlPeerStaId;
        peerStop.mac_id_n_color = htole32(awdlMacIdColor);
        peerStop.add_modify = IWM_STA_MODE_MODIFY;
        peerStop.modify_mask = IWM_STA_MODIFY_TID_DISABLE_TX;
        peerStop.tid_disable_tx = htole16(0xffff);
        peerStop.station_flags_msk = htole32(IWM_STA_FLG_DISABLE_TX);
        peerStop.station_flags = 0;
        if (haveStaType)
            peerStop.station_type = IWM_STA_LINK;
        err = iwm_send_cmd_pdu(sc, IWM_ADD_STA, 0,
            haveStaType ? sizeof(peerStop) : sizeof(struct iwm_add_sta_cmd_v7), &peerStop);
        if (!live()) {
            awdlPeerStaSwitching = false;
            return ECANCELED;
        }
        if (err) {
            awdlPeerStaSwitching = false;
            return err;
        }

        struct iwm_scd_txq_cfg_cmd aggq{};
        aggq.scd_queue = awdlAggQueue;
        aggq.enable = IWM_SCD_CFG_DISABLE_QUEUE;
        aggq.sta_id = kIwmAwdlPeerStaId;
        aggq.tid = awdlBaTidActive;
        err = iwm_send_cmd_pdu(sc, IWM_SCD_QUEUE_CFG, 0, sizeof(aggq), &aggq);
        if (!live()) {
            awdlPeerStaSwitching = false;
            return ECANCELED;
        }
        if (err) {
            awdlPeerStaSwitching = false;
            return err;
        }

        awdlAggQueueEnabled = false;
        iwm_reset_tx_ring(sc, &sc->txq[awdlAggQueue]);
    }

    struct iwm_rm_sta_cmd peerRm{};
    peerRm.sta_id = kIwmAwdlPeerStaId;
    err = iwm_send_cmd_pdu(sc, IWM_REMOVE_STA, 0, sizeof(peerRm), &peerRm);
    if (!live()) {
        awdlPeerStaSwitching = false;
        return ECANCELED;
    }
    if (err) {
        awdlPeerStaSwitching = false;
        return err;
    }

    awdlPeerStaCreated = false;
    awdlPeerTxPaused = false;
    awdlBaPeerWindow = 0;
    memset(awdlPeerStaAddr, 0, sizeof(awdlPeerStaAddr));
    awdlPeerStaLastDataUS = 0;
    awdlPeerStaLastBigUS = 0;
    memset(awdlPeerStaSwitchAddr, 0, sizeof(awdlPeerStaSwitchAddr));
    awdlBaTidChosen = false;
    awdlBaTidActive = uint8_t(kAwdlBaTid);
    awdlAggQueue = kIwmAwdlAggQueue;
    awdlBaTried = false;
    awdlBaAttempts = 0;
    awdlBaNextTryUS = 0;
    awdlBaBlock = 0;
    awdlBaAnswers = 0;
    awdlBaStatus = 0xffff;
    awdlBaSeq = 0;
    awdlBaStartSeq = 0;
    awdlBaTxDelbaPending = false;
    awdlLqArmed = false;
    awdlLqApplied = false;
    iwm_awdl_rate_reset();
    awdlAwSyncGate.resetState();
    ++awdlPeerStaSwitches;
    awdlPeerStaSwitching = false;
    iwm_aw_sync_pin_peer(nextPeer, iwmAwdlTxUptimeUS(), true);
    return 0;
}

void ItlIwm::
iwm_awdl_rate_reset()
{
    if (awdlRateStepper.hasMeasured())
        awdlRateStepper.formatStats(awdlLqLastStepStats, sizeof(awdlLqLastStepStats));
    awdlLqUpdatePending = false;
    awdlLqColor = 0;
    awdlRateStepper.reset();
}

// Install (or update via BA-driven stepping) the LQ rate table and A-MPDU limit
// on the AWDL peer station. Uses VHT80 2SS MCS9 SGI+LDPC first (-itlv80bcc opts
// back into BCC, -itlawdl1ss / itlawdlstep=N override start step) and probes
// down across 1SS STBC / ANT_B / ANT_A profiles until BA ACK% >= 85% or the
// highest effective-goodput profile is chosen.
int ItlIwm::
iwm_awdl_lq_apply(struct iwm_softc *sc, bool forceUpdate)
{
    if (!awdlLqEnabled || !awdlTx.ready || awdlTx.generation != sc->sc_generation ||
        (awdlLqApplied && !forceUpdate))
        return 0;
    const uint8_t tx_ant = iwm_fw_valid_tx_ant(sc);
    if (!tx_ant)
        return EINVAL;
    const bool has_2ss = awdlMimo2x2 && ((tx_ant & (tx_ant - 1U)) != 0);
    const bool vht80 = awdlVht80Active && awdlVht80 && has_2ss;
    const uint8_t ss_ant_bits = (tx_ant & 1U) ? 1U : 2U;

    if (!awdlLqApplied) {
        const uint8_t maxStep = vht80 ? uint8_t(ItlAWDL::kIwmLqStepCount - 1) : (has_2ss ? 1U : 0U);
        uint8_t startStep = 0;
        if (awdlLqStartStep >= 0)
            startStep = uint8_t(awdlLqStartStep);
        else if (awdlLqStart1ss && vht80)
            startStep = ItlAWDL::kIwmLqFirst1ssStep;
        awdlRateStepper.reset(maxStep, startStep, vht80);
    }

    const auto tbl = ItlAWDL::buildAwdlLqTable(vht80, has_2ss, tx_ant,
                                               awdlVht80Bcc, awdlRateStepper.currentStep,
                                               awdlLqStbcEnabled);
    struct iwm_lq_cmd lq{};
    lq.sta_id = kIwmAwdlPeerStaId;
    lq.flags = uint8_t(LQ_FLAG_COLOR_SET(0, LQ_FLAGS_COLOR_INC(awdlLqColor)));
    if (awdlLqRtsEnabled)
        lq.flags |= LQ_FLAG_USE_RTS_MSK;
    awdlLqColor = uint8_t(LQ_FLAG_COLOR_GET(lq.flags));
    lq.single_stream_ant_msk = tbl.primaryAnt ? tbl.primaryAnt : ss_ant_bits;
    lq.dual_stream_ant_msk = has_2ss ? (tx_ant & 0x3U) : ss_ant_bits;
    lq.agg_time_limit = htole16(4000);
    lq.agg_disable_start_th = 3;
    uint8_t aggLimit = awdlAggFrameLimit;
    if (awdlBaPeerWindow && awdlBaPeerWindow < aggLimit)
        aggLimit = uint8_t(awdlBaPeerWindow);
    if (aggLimit < 2)
        aggLimit = 2;
    lq.agg_frame_cnt_limit = aggLimit;
    lq.mimo_delim = tbl.mimoDelim;
    for (unsigned i = 0; i < IWM_LQ_MAX_RETRY_NUM && i < ItlAWDL::kIwmLqTableSize; ++i)
        lq.rs_table[i] = htole32(tbl.rates[i]);
    if (isset(sc->sc_ucode_api, IWM_UCODE_TLV_API_LQ_SS_PARAMS)) {
        uint32_t ssParams = LQ_SS_PARAMS_VALID;
        if (has_2ss && tbl.allowStbc1ss)
            ssParams |= LQ_SS_STBC_1SS_ALLOWED;
        lq.ss_params = htole32(ssParams);
    }

    awdlLqTopRate = le32toh(lq.rs_table[0]);
    ++awdlLqSends;
    const int err = iwl_mvm_send_lq_cmd(sc, &lq);
    awdlLqResult = uint32_t(err);
    if (err == 0) {
        awdlLqApplied = true;
        awdlLqUpdatePending = false;
    }
    return err;
}

int ItlIwm::
iwm_awdl_ba_request(struct iwm_softc *sc)
{
    if (!awdlBaEnabled)
        return 0;
    ++awdlBaCalls;
    awdlBaBlock = 1;
    // A single attempt can land in the peer's doze window, so retry a bounded
    // number of times instead of giving up after the first submit.
    const uint64_t baNowUS = iwmAwdlTxUptimeUS();
    if (awdlBaAccepted)
        return 0;
    // After a full round of unanswered requests, wait five seconds and try
    // again: in standalone mode the peer may not have been awake for any of
    // the first ten attempts, and giving up permanently leaves AirDrop
    // stuck on single-frame TX for the rest of the session.
    if (awdlBaAttempts >= 10) {
        if (baNowUS < awdlBaNextTryUS + 5000000)
            return 0;
        awdlBaAttempts = 0;
    }
    if (awdlBaNextTryUS > baNowUS)
        return 0;
    awdlBaBlock = 2;
    if (!awdlTx.ready || awdlTx.halted || dmaDetaching)
        return 0;
    awdlBaBlock = 3;
    if (awdlTx.generation != sc->sc_generation)
        return 0;
    awdlBaBlock = 4;
    // Never probe idle passing neighbours that only sent AWDL sync frames,
    // and never re-send ADDBA after an idle TX DELBA until unicast data
    // resumes: require recent active data or inbound ADDBA (<10 s) when
    // -itlawdlresync is on.
    const bool baPeerActive = awdlDataPeerPinnedUS && baNowUS >= awdlDataPeerPinnedUS &&
        baNowUS - awdlDataPeerPinnedUS < 10000000ULL;
    const bool recentBigTx = awdlBigTxUS && baNowUS >= awdlBigTxUS &&
        baNowUS - awdlBigTxUS < 10000000ULL;
    if (awdlPeerStaSwitchPending || awdlPeerStaSwitching ||
        !iwmAwdlHasAddr(awdlAwSyncAddr) ||
        (awdlResyncOnSwitch && (!baPeerActive || !recentBigTx)) ||
        (!awdlAwSyncSched.known() && !(awdlResyncOnSwitch && !awdlBaTried && baPeerActive && recentBigTx)))
        return 0;
    // Send inside the peer's awake window; outside it the request is simply not
    // ACKed, which is what the first probe burned all its attempts on.
    awdlBaBlock = 5;
    uint64_t baHoldUS = 0;
    // -itlawdlresync: after a context switch or active-peer pin, the first
    // request of the fresh session must not wait on a schedule not learned yet.
    if ((awdlBaTried || !awdlResyncOnSwitch) && iwm_aw_sync_wait(baNowUS, &baHoldUS, true, !awdlTxNoPause))
        return 0;
    awdlBaBlock = 0;
    if (!awdlBaTidChosen) {
        // Pick a TID / DQA queue that the AP link is not already using. The
        // AP owns TID 0 -> queue 10 and TID 3 -> queue 13 on this router, so
        // hard-coding queue 10 made iwm_enable_txq() a silent no-op.
        // TID 7 is the TID the iPad actually answers in AWDL; TID 0 is the
        // fallback (it was accepted too), then the remaining TIDs. TID6 was
        // ignored by the peer in the 2026-12-25 test.
        // Without an associated AP, queue 10 (TID 0) is free and the iPad's
        // inbound ADDBA requests in standalone mode ask for TID 0, so prefer
        // TID 0 there. With an AP association, TID 0/queue 10 is usually owned
        // by the AP link, so start at TID 7 as before.
        static constexpr uint8_t kTidOrderStandalone[] = {0, 7, 6, 5, 4, 3, 2, 1};
        static constexpr uint8_t kTidOrder[] = {7, 0, 6, 5, 4, 3, 2, 1};
        const uint8_t *tidOrder = awdlStandaloneBound ? kTidOrderStandalone : kTidOrder;
        for (size_t ti = 0; ti < 8; ++ti) {
            const uint8_t tid = tidOrder[ti];
            const int q = IWM_FIRST_AGG_TX_QUEUE + tid;
            if (q == kIwmAwdlTxQueue)
                continue;
            if (sc->agg_queue_mask & (1U << q))
                continue;
            awdlBaTidActive = tid;
            awdlAggQueue = q;
            awdlBaTidChosen = true;
            break;
        }
        if (!awdlBaTidChosen) {
            ++awdlBaErrors;
            return EBUSY;
        }
    }
    // -itlawdlresync: retry the first few ADDBA requests faster (300 ms) so a
    // fresh session's handshake finishes in about a second instead of 5-10 s.
    awdlBaNextTryUS = baNowUS + (awdlResyncOnSwitch && awdlBaAttempts < 4 ? 300000 : 1000000);
    ++awdlBaToken;
    // Ask the peer to start a fresh BA window at sequence 0. Non-QoS frames
    // sent while the handshake is pending keep their own awdlDataSeq counter;
    // starting the TID0 BA stream at 0 avoids the wait-time gap exceeding the
    // 64-frame BA window (which made every aggregate out-of-window, txed_2_done=0).
    const uint16_t baStartSeq = 0;
    awdlBaStartSeq = baStartSeq;
    uint8_t frame[64] = {};
    // addr3 is the AWDL wildcard BSSID, not the peer's own address: the peer
    // ACKs on addr1 either way, but only a matching BSSID makes it act on the
    // frame. Our own sync frames use this same constant.
    const size_t length = ItlAWDL::buildAddbaRequest(frame, sizeof(frame), awdlAwSyncAddr,
        sc->sc_awdl_addr, ItlAWDL::kIwmRxAwdlBssid, awdlBaToken, awdlBaTidActive, 64, baStartSeq, 0, false);
    if (!length) {
        ++awdlBaErrors;
        return EINVAL;
    }
    mbuf_t packet = nullptr;
    unsigned maxChunks = 1;
    // MBUF_WAITOK cannot be used from the command gate.
    if (mbuf_allocpacket(MBUF_DONTWAIT, length, &maxChunks, &packet) || !packet) {
        ++awdlBaErrors;
        return ENOMEM;
    }
    mbuf_copyback(packet, 0, length, frame, MBUF_WAITOK);
    mbuf_pkthdr_setlen(packet, length);
    const int err = iwm_awdl_tx_submit(sc, packet, sc->sc_awdl_addr);
    awdlBaLastErr = err;
    if (!err) {
        awdlBaTried = true;
        ++awdlBaAttempts;
    }
    return err;
}

int ItlIwm::
iwm_awdl_tx_submit(struct iwm_softc *sc, mbuf_t packet, const uint8_t *address)
{
    auto *bss = sc->sc_ic.ic_bss;
    // Standalone (-itlawdlunassoc) runs without an association, where the default
    // node's ni_chan is IEEE80211_CHAN_ANYC; the channel comes from
    // sc_awdl_channel in that case.
    const bool standalone = awdlStandaloneBound;
    if (dmaDetaching || !bss ||
        (!standalone && (!bss->ni_chan || bss->ni_chan == IEEE80211_CHAN_ANYC)) ||
        mbuf_next(packet) || mbuf_len(packet) > MCLBYTES ||
        mbuf_pkthdr_len(packet) != mbuf_len(packet)) {
        mbuf_freem(packet);
        return ENOBUFS;
    }
    auto *frameBytes = static_cast<uint8_t *>(mbuf_data(packet));
    const auto kind = ItlAWDL::classifyIwmTx(frameBytes, mbuf_len(packet), address);
    const bool matchesPeerSta = awdlPeerStaCreated && mbuf_len(packet) >= 16 &&
        memcmp(frameBytes + 4, awdlPeerStaAddr, ETHER_ADDR_LEN) == 0;
    const uint64_t txPinNowUS = kind == ItlAWDL::IwmTxFrame::UnicastData ? iwmAwdlTxUptimeUS() : 0;
    if (kind == ItlAWDL::IwmTxFrame::UnicastData && awdlResyncOnSwitch && mbuf_len(packet) >= 16) {
        // Do not let unanswered small discovery probes (e.g. sharingd Bonjour
        // DISCOVER TCP SYNs to nearby sleeping devices) thrash awdlAwSyncAddr.
        if (matchesPeerSta || mbuf_len(packet) >= 500 ||
            awdlDataActivity.hasRecentRx(frameBytes + 4, txPinNowUS, 5000000ULL))
            iwm_aw_sync_pin_peer(frameBytes + 4, txPinNowUS, false, mbuf_len(packet) >= 500);
    }
    const bool recentBigTx = awdlBigTxUS && txPinNowUS >= awdlBigTxUS &&
        txPinNowUS - awdlBigTxUS < 2000000ULL;
    const bool smallControlWhenIdle = mbuf_len(packet) < 500 &&
        !recentBigTx && sc->txq[awdlAggQueue].queued == 0;
    const bool useAggQueue = awdlBaEnabled && awdlBaAccepted && awdlBaStaApplied &&
        matchesPeerSta && !awdlBaTxDelbaPending &&
        !awdlPeerStaSwitchPending && !awdlPeerStaSwitching &&
        kind == ItlAWDL::IwmTxFrame::UnicastData &&
        !mbuf_next(packet) && mbuf_len(packet) + 2 <= MCLBYTES &&
        !smallControlWhenIdle;
    auto &ring = sc->txq[useAggQueue ? awdlAggQueue : kIwmAwdlTxQueue];
    const int ringCap = useAggQueue
        ? ((awdlBaPeerWindow && awdlBaPeerWindow < 64) ? int(awdlBaPeerWindow) : kIwmAwdlAggTxWindow)
        : kIwmAwdlTxWindow;
    if (ring.queued >= ringCap) {
        mbuf_freem(packet);
        return ENOBUFS;
    }
    // Delay the monitor station's LQ table until unicast data actually starts.
    // Installing it during setup changes how group/AWDL discovery frames are
    // sent and made AirDrop fail before any unicast exchange.
    if (kind == ItlAWDL::IwmTxFrame::UnicastData && awdlLqEnabled && awdlBaStaApplied &&
        !awdlLqApplied)
        awdlLqArmed = true;
    // Large AWDL data frames mean an AirDrop transfer is actually running;
    // periodic background sync/keepalive frames must not defer Wi-Fi scans.
    if (kind == ItlAWDL::IwmTxFrame::UnicastData && mbuf_len(packet) >= 500) {
        awdlBigTxUS = iwmAwdlTxUptimeUS();
        ++awdlTx.bigData;
    }
    bool baQos = false;
    if (useAggQueue) {
        // A-MPDU requires QoS data. The two QoS bytes go right after the three
        // addresses, so the payload keeps its offset relative to the end.
        const size_t qlen = mbuf_len(packet);
        memmove(frameBytes + 26, frameBytes + 24, qlen - 24);
        frameBytes[0] = 0x88;
        frameBytes[24] = uint8_t(awdlBaTidActive);
        frameBytes[25] = 0x00;
        mbuf_setlen(packet, qlen + 2);
        mbuf_pkthdr_setlen(packet, qlen + 2);
        baQos = true;
    }
    // Sequence control: injected frames reach the device queue without the
    // station path that normally stamps a TID sequence number, so a constant
    // seq in the buffer makes the peer MAC drop everything after the first
    // frame as a duplicate while still ACKing at the radio level. Stamp our own
    // counter and let it wrap inside the 12-bit field.
    if (kind != ItlAWDL::IwmTxFrame::Action && mbuf_len(packet) >= 24) {
        // The BA agreement starts at SSN 0, so QoS/TID7 frames need their own
        // sequence space. Sharing awdlDataSeq with group/AWDL discovery frames
        // started the first aggregate beyond the peer's BA window, producing
        // txed>0 / txed_2_done=0 and eventually firmware-sw-error.
        const unsigned seqNo = baQos ? awdlBaSeq++ : awdlDataSeq++;
        const uint16_t seq = (uint16_t)((seqNo & 0x0fff) << IEEE80211_SEQ_SEQ_SHIFT);
        frameBytes[22] = (uint8_t)(seq & 0xff);
        frameBytes[23] = (uint8_t)(seq >> 8);
    }
    const unsigned awdlChan = sc->sc_awdl_channel;
    const bool awdl2GHz = awdlChan && awdlChan < IEEE80211_CHAN_MAX &&
        IEEE80211_IS_CHAN_2GHZ(&sc->sc_ic.ic_channels[awdlChan]);
    const uint8_t preferred = awdl2GHz && !iwm_coex_is_shared_ant_avail(sc)
        ? sc->non_shared_ant : 0;
    const uint8_t validAnt = iwm_fw_valid_tx_ant(sc);
    // On kIwmAwdlTxQueue (IWM_MONITOR_STA_ID), IWM_TX_CMD_FLG_STA_RATE is not
    // set so the firmware has zero rate fallback. Sending fixed 867 Mbps VHT80
    // 2SS MCS9 SGI there kills pre-BA handshakes (Bonjour DISCOVER / rapportd
    // oneapi.resolve) and post-DELBA frames. When BA+LQ is enabled, keep
    // non-aggregated unicast frames on reliable 24 Mbps legacy OFDM and reserve
    // VHT80/HT fast rates for the LQ-backed aggregate queue.
    const bool singleFastPath = useAggQueue || !(awdlBaEnabled && awdlLqEnabled);
    const bool awdlMimo = awdlMimo2x2 && singleFastPath &&
        kind == ItlAWDL::IwmTxFrame::UnicastData &&
        (validAnt & IWM_ANT_AB) == IWM_ANT_AB;
    const uint8_t antenna = awdlMimo ? uint8_t(IWM_ANT_AB) :
        ItlAWDL::iwmTxAntenna(validAnt, preferred);
    unsigned rate = ItlAWDL::iwmTxLegacyMbps(kind);
    if (awdlRate54 && kind == ItlAWDL::IwmTxFrame::UnicastData)
        rate = 54;
    if (!rate || !antenna) {
        mbuf_freem(packet);
        return EINVAL;
    }

    // Legacy OFDM is single stream. Do not ask the AP's firmware link table
    // to supply an AWDL peer's rate or change the native sequence number.
    const int rateIndex = rate == 54 ? IWL_RATE_54M_INDEX :
        rate == 24 ? IWL_RATE_24M_INDEX : IWL_RATE_6M_INDEX;
    auto *node = ieee80211_ref_node(bss);
    const bool empty = ring.queued == 0;
    // HT/VHT applies to aggregated bulk data (or non-BA/non-LQ test runs);
    // action frames stay at 6 Mbps and BA+LQ non-agg unicast stays at 24 Mbps.
    const bool ht = awdlHtEnabled && singleFastPath &&
        kind == ItlAWDL::IwmTxFrame::UnicastData;
    const bool ampdu = useAggQueue;
    uint8_t unicastDst[ETHER_ADDR_LEN] = {};
    const size_t txFrameLen = mbuf_len(packet);
    const bool trackUnicastDst = kind == ItlAWDL::IwmTxFrame::UnicastData && txFrameLen >= 24;
    if (trackUnicastDst)
        memcpy(unicastDst, frameBytes + 4, ETHER_ADDR_LEN);
    const int err = iwm_tx(sc, packet, node, awdlTxVo && kind != ItlAWDL::IwmTxFrame::Action
        ? EDCA_AC_VO : EDCA_AC_BE, rateIndex, antenna, 0, ampdu, ht);
    if (err) {
        ieee80211_release_node(&sc->sc_ic, node);
        return err;
    }
    awdlTx.antenna = antenna;
    awdlTx.rate = rate;
    if (empty)
        awdlTx.lastProgress = iwmAwdlTxUptimeUS();
    if (kind == ItlAWDL::IwmTxFrame::Action) {
        ++awdlTx.submitted;
    } else {
        ++awdlTx.data;
        const uint64_t nowUS = iwmAwdlTxUptimeUS();
        awdlTx.lastData = nowUS;
        if (trackUnicastDst &&
            (matchesPeerSta || txFrameLen >= 500 ||
             awdlDataActivity.hasRecentRx(unicastDst, nowUS, 10000000ULL)))
            awdlDataActivity.noteTx(unicastDst, nowUS);
        // Gap triage: bulk data frames entering the ring. Uniform ~140us gaps
        // point at QUIC pacing; multi-ms gaps point at AWDL scheduling or
        // channel occupancy. Ignore >200ms as session/menu idle.
        if (txFrameLen >= 500) {
            if (awdlTx.txLastSubmitUS && nowUS > awdlTx.txLastSubmitUS) {
                const uint64_t gap = nowUS - awdlTx.txLastSubmitUS;
                if (gap < 200000) {
                    ++awdlTx.txGapCount;
                    awdlTx.txGapSumUS += gap;
                    if (gap > awdlTx.txGapMaxUS)
                        awdlTx.txGapMaxUS = uint32_t(gap);
                    if (gap >= 1000) ++awdlTx.txGapOver1ms;
                    if (gap >= 3000) ++awdlTx.txGapOver3ms;
                    if (gap >= 5000) ++awdlTx.txGapOver5ms;
                }
            }
            awdlTx.txLastSubmitUS = nowUS;
        }
    }
    return 0;
}

void ItlIwm::
iwm_awdl_tx_complete(struct iwm_softc *sc, struct iwm_tx_resp *response, uint8_t index,
    int qid, uint8_t staId)
{
    auto &ring = sc->txq[qid];
    const int next = IWM_AGG_SSN_TO_TXQ_IDX(iwm_get_scd_ssn(response));
    if (next == ring.tail || !iwm_txq_advance_valid(&ring, next))
        return;

    // D10: one tx response can cover a whole A-MPDU. Count the runs so
    // aggregation (or its absence) is visible without a radio capture.
    const int aggRun = (next - ring.tail + IWM_TX_RING_COUNT) % IWM_TX_RING_COUNT;
    if (aggRun > 1) {
        ++awdlTx.aggRuns;
        awdlTx.aggFrames += (uint32_t)aggRun;
        if ((uint32_t)aggRun > awdlTx.aggMax)
            awdlTx.aggMax = (uint32_t)aggRun;
    }

    const uint32_t status = le16toh(iwl_mvm_get_agg_status(sc, response)->status) & IWM_TX_STATUS_MSK;
    const bool ok = status == IWM_TX_STATUS_SUCCESS || status == IWM_TX_STATUS_DIRECT_DONE;
    awdlTx.lastStatus = status;
    while (ring.tail != next) {
        const int slot = ring.tail;
        auto &entry = ring.data[slot];
        ring.tail = (slot + 1) % IWM_TX_RING_COUNT;
        if (!entry.m)
            continue;
        if (qid == kIwmAwdlTxQueue && awdlUmiInFlight && slot == awdlUmiInFlightSlot)
            iwm_awdl_umi_done(slot == index && ok);
        if (slot != index) {
            // The scheduler reclaimed this entry without its own status.
            ++awdlTx.noStatus;
        } else if (ieee80211_is_data(entry.fc)) {
            ++(ok ? awdlTx.dataOK : awdlTx.dataFailed);
        } else {
            ++(ok ? awdlTx.ok : awdlTx.failed);
        }
        --ring.queued;
        iwm_reset_sched(sc, ring.qid, slot, staId);
        iwm_txd_done(sc, &entry);
    }
    awdlTx.lastProgress = ring.queued ? iwmAwdlTxUptimeUS() : 0;
    awdlLastCompleteUS = iwmAwdlTxUptimeUS();
}

// D11: BA notification for the AWDL aggregate queue. scd_ssn is the first
// frame the firmware's BA window still expects to retransmit, so everything
// before it is done and can be reclaimed, exactly like the AP station path in
// iwm_rx_tx_ba_notif().
void ItlIwm::
iwm_awdl_ba_notif(struct iwm_softc *sc, struct iwm_ba_notif *ba)
{
    auto &ring = sc->txq[awdlAggQueue];
    ++awdlTx.aggBaRuns;
    awdlTx.aggBaTxed += ba->txed;
    awdlTx.aggBaAcked += ba->txed_2_done;
    awdlBaNotifTid = ba->tid;
    awdlBaNotifSeqCtl = le16toh(ba->seq_ctl);
    awdlBaNotifScdSsn = le16toh(ba->scd_ssn);
    awdlBaNotifFlow = le16toh(ba->scd_flow);
    awdlBaNotifTxed = ba->txed;
    awdlBaNotifAcked = ba->txed_2_done;
    const uint64_t bm = le64toh(ba->bitmap);
    awdlBaNotifBmLo = uint32_t(bm);
    awdlBaNotifBmHi = uint32_t(bm >> 32);
    if (ba->txed > awdlTx.aggBaMax)
        awdlTx.aggBaMax = ba->txed;
    const uint64_t baNowUS = iwmAwdlTxUptimeUS();
    if (awdlLqApplied && awdlLqStepEnabled && !awdlLqUpdatePending) {
        if (awdlAwSyncEnabled && awdlAwSyncGate.shouldSkipBaForAway(awdlAwSyncSched, baNowUS)) {
            ++awdlLqBaSkippedAway;
        } else if (awdlRateStepper.noteBa(ba->txed, ba->txed_2_done)) {
            awdlLqUpdatePending = true;
        }
    }
    const int next = IWM_AGG_SSN_TO_TXQ_IDX(le16toh(ba->scd_ssn));
    if (next == ring.tail || !iwm_txq_advance_valid(&ring, next))
        return;
    unsigned reclaimed = 0;
    while (ring.tail != next) {
        const int slot = ring.tail;
        auto &entry = ring.data[slot];
        ring.tail = (slot + 1) % IWM_TX_RING_COUNT;
        if (!entry.m)
            continue;
        if (ieee80211_is_data(entry.fc))
            ++awdlTx.dataOK;
        else
            ++awdlTx.ok;
        --ring.queued;
        ++reclaimed;
        iwm_reset_sched(sc, ring.qid, slot, kIwmAwdlPeerStaId);
        iwm_txd_done(sc, &entry);
    }
    awdlTx.lastProgress = ring.queued ? iwmAwdlTxUptimeUS() : 0;
    awdlLastCompleteUS = iwmAwdlTxUptimeUS();

    // Completion-driven BA refill (aligned with hal_iwx awdlCoexBaRefill):
    // immediately refill awdlAggQueue inside the workloop gate so the firmware
    // starts the next A-MPDU without waiting for the next awdlTimer tick.
    // Never issues synchronous firmware commands from the RX interrupt path.
    if (reclaimed > 0 && getMainWorkLoop() && getMainWorkLoop()->inGate() &&
        awdlTx.ready && !awdlTx.halted && awdlTx.generation == sc->sc_generation &&
        !dmaDetaching && awdlBaAccepted && awdlBaStaApplied && awdlPeerStaCreated &&
        !awdlBaTxDelbaPending && !awdlPeerStaSwitchPending && !awdlPeerStaSwitching) {
        if (ring.queued == 0 && itlAWDLTransmitQueued(getController()) > 0)
            ++awdlBaEmptyWithReady;
        const int aggCap = (awdlBaPeerWindow && awdlBaPeerWindow < 64)
            ? int(awdlBaPeerWindow) : kIwmAwdlAggTxWindow;
        const int refillWatermark = aggCap > 64 ? aggCap - 48 : (aggCap + 1) / 2;
        const bool awayNow = awdlAwSyncEnabled &&
            (awdlAwSyncGate.awayActive ||
             awdlAwSyncGate.inForeignDrain(awdlAwSyncSched, baNowUS));
        if (awdlBaRefillEnabled && !awdlPeerTxPaused && !awayNow &&
            ring.queued < refillWatermark &&
            itlAWDLTransmitQueued(getController()) > 0) {
            const unsigned txBudget = awdlTxBurst64 ? 64 : 32;
            const unsigned pushed = iwm_awdl_tx_pump(sc, sc->sc_awdl_addr, txBudget, false);
            if (pushed > 0) {
                ++awdlBaRefillKicks;
                awdlBaRefillFrames += pushed;
            }
        }
    }
}

void ItlIwm::
iwm_awdl_roc_tx_complete(struct iwm_tx_resp *response, uint8_t index)
{
    auto &ring = com.txq[IWM_DQA_AUX_QUEUE];
    const unsigned next = IWM_AGG_SSN_TO_TXQ_IDX(iwm_get_scd_ssn(response));
    if (!awdlRocTx.owned || awdlRocTx.generation != com.sc_generation ||
        !ItlIwmAWDL::rocTxCompletionMatches(index, awdlRocTx.slotIndex, ring.cur, ring.tail, next, ring.queued) ||
        !ring.data[index].m)
        return;

    const uint16_t rawStatus = le16toh(iwl_mvm_get_agg_status(&com, response)->status);
    const unsigned status = ItlAWDL::iwmTxResponseStatus(rawStatus);
    awdlRocTx.lastRawStatus = rawStatus;
    awdlRocTx.lastTryCount = uint8_t(ItlAWDL::iwmTxResponseTryCount(rawStatus));
    awdlRocTx.lastStatus = status;
    const uint16_t planSlotBit = ItlIwmAWDL::rocTxPlanSlotBit(awdlRocTx.ownedPlanSlot);
    if (status == IWM_TX_STATUS_SUCCESS && awdlRocTx.expectsAck) {
        ++awdlRocTx.acked;
        awdlRocTx.ackedPlanSlots |= planSlotBit;
        if (awdlRocTx.data)
            ++awdlRocTx.dataAcked;
    } else if (status == IWM_TX_STATUS_SUCCESS || status == IWM_TX_STATUS_DIRECT_DONE) {
        ++awdlRocTx.done;
    } else {
        ++awdlRocTx.failed;
        awdlRocTx.failedPlanSlots |= planSlotBit;
    }
    awdlRocTx.owned = false;
    --ring.queued;
    ring.tail = next;
    iwm_reset_sched(&com, ring.qid, index, IWM_AUX_STA_ID);
    iwm_txd_done(&com, &ring.data[index]);
    getMainCommandGate()->commandWakeup(&awdlRocTx);
}

void ItlIwm::
iwm_awdl_roc_tx_tick(uint64_t now)
{
    constexpr uint32_t maxLifetime = ItlAWDL::iwmRocUnicastLifetimeUS;
    constexpr unsigned framesPerSlot = 16;
    auto &ring = com.txq[IWM_DQA_AUX_QUEUE];
    if (!awdlRocTx.planSlotTxAllowed)
        awdlRocTx.gateMask |= ItlIwmAWDL::rocTxGatePlanSlot;
    if (awdlRocTx.owned || ring.queued || awdlRocTx.inWindow >= framesPerSlot ||
        !ring.desc || !ring.cmd) {
        awdlRocTx.gateMask |= ItlIwmAWDL::rocTxGateRingBusy;
        return;
    }
    if (!iwm_awdl_roc_may_tx(maxLifetime))
        return;
    unsigned preferred = 0;
    if (awdlRocTxChannel == 6 && !iwm_coex_is_shared_ant_avail(&com))
        preferred = com.non_shared_ant;
    const uint8_t antenna = ItlAWDL::iwmTxAntenna(iwm_fw_valid_tx_ant(&com), preferred);
    if (!antenna) {
        awdlRocTx.gateMask |= ItlIwmAWDL::rocTxGateAntenna;
        return;
    }

    mbuf_t packet = nullptr;
    IOReturn result;
    if (!awdlRocTx.syncSubmitted) {
        result = itlAWDLIwmBuildRocSync(getController(), &packet, now, awdlRocTxChannel, awdlRocTx.epoch,
                                        awdlRocTxFirst, awdlRocTxSecond,
                                        awdlRocPlanEnabled ? awdlRocTxPlan : nullptr);
    } else {
        (void)itlAWDLServiceTransmit(getController());
        result = itlAWDLBuildTransmit(getController(), &packet);
    }
    if (result != kIOReturnSuccess || !packet) {
        awdlRocTx.gateMask |= ItlIwmAWDL::rocTxGateBuild;
        if (packet)
            mbuf_freem(packet);
        return;
    }
    const size_t length = mbuf_len(packet);
    const auto *frame = static_cast<const uint8_t *>(mbuf_data(packet));
    const auto kind = ItlAWDL::classifyIwmTx(frame, length, com.sc_awdl_addr);
    if (mbuf_next(packet) || length != mbuf_pkthdr_len(packet) || length > MCLBYTES ||
        kind == ItlAWDL::IwmTxFrame::Invalid || (!awdlRocTx.syncSubmitted && kind != ItlAWDL::IwmTxFrame::Action)) {
        ++awdlRocTx.failed;
        awdlRocTx.gateMask |= ItlIwmAWDL::rocTxGateFrame;
        mbuf_freem(packet);
        return;
    }
    const bool data = kind != ItlAWDL::IwmTxFrame::Action;
    const unsigned rateMbps = ItlAWDL::iwmTxLegacyMbps(kind, awdlRocRate24);
    if (!rateMbps) {
        ++awdlRocTx.failed;
        awdlRocTx.gateMask |= ItlIwmAWDL::rocTxGateRate;
        mbuf_freem(packet);
        return;
    }
    const uint32_t lifetime = kind == ItlAWDL::IwmTxFrame::UnicastData
        ? ItlAWDL::iwmRocUnicastLifetimeUS : ItlAWDL::iwmRocOtherLifetimeUS;
    const int rateIndex = rateMbps == 24 ? IWL_RATE_24M_INDEX : IWL_RATE_6M_INDEX;
    awdlRocTx.generation = com.sc_generation;
    awdlRocTx.slotIndex = ring.cur;
    awdlRocTx.data = data;
    awdlRocTx.expectsAck = !(frame[4] & 1);
    awdlRocTx.ownedPlanSlot = awdlRocTx.planSlot;
    awdlRocTx.ownedChannel = awdlRocTxChannel;
    awdlRocTx.ownedKind = uint8_t(kind);
    awdlRocTx.owned = true; // Publish ownership before ringing the device doorbell.
    auto *node = ieee80211_ref_node(com.sc_ic.ic_bss);
    if (iwm_tx(&com, packet, node, EDCA_AC_BE, rateIndex, antenna, lifetime)) {
        awdlRocTx.owned = false;
        ++awdlRocTx.failed;
        awdlRocTx.gateMask |= ItlIwmAWDL::rocTxGateEnqueue;
        ieee80211_release_node(&com.sc_ic, node);
        return;
    }
    awdlRocTx.rateMbps = rateMbps;
    ++awdlRocTx.inWindow;
    ++awdlRocTx.submitted;
    awdlRocTx.lastSubmittedPlanSlot = awdlRocTx.ownedPlanSlot;
    awdlRocTx.lastSubmittedChannel = awdlRocTx.ownedChannel;
    awdlRocTx.lastSubmittedKind = awdlRocTx.ownedKind;
    awdlRocTx.lastSubmittedExpectsAck = awdlRocTx.expectsAck;
    awdlRocTx.submittedPlanSlots |= ItlIwmAWDL::rocTxPlanSlotBit(awdlRocTx.ownedPlanSlot);
    if (data) {
        ++awdlRocTx.dataSubmitted;
        awdlRocTx.dataSubmittedPlanSlots |= ItlIwmAWDL::rocTxPlanSlotBit(awdlRocTx.ownedPlanSlot);
    }
    else
        awdlRocTx.syncSubmitted = true;
}

// Replies to the peer's inbound ADDBA request: ensure the AWDL peer station
// exists, add a receive BA session for that TID (the firmware then knows the
// peer's A-MPDUs belong to a BA agreement) and answer with an ADDBA response.
// Opt-in only: without -itlawdlrxba the driver behaves exactly as before.
int ItlIwm::
iwm_awdl_rxba_tick(struct iwm_softc *sc)
{
    if (!awdlRxBaEnabled || !awdlRxBaPending || awdlPeerStaSwitchPending ||
        awdlPeerStaSwitching || dmaDetaching)
        return 0;
    if (!awdlTx.ready || awdlTx.halted || awdlTx.generation != sc->sc_generation)
        return 0;
    if (!iwmAwdlHasAddr(awdlRxBaReq.peer)) {
        awdlRxBaPending = false;
        return 0;
    }
    const uint8_t tid = awdlRxBaReq.tid;
    if (tid >= 8) {
        awdlRxBaPending = false;
        return 0;
    }
    const int staErr = iwm_awdl_ensure_peer_sta(sc, awdlRxBaReq.peer);
    if (staErr) {
        if (staErr != EAGAIN)
            ++awdlRxBaErrors;
        awdlRxBaPending = false;
        return staErr;
    }
    const bool haveStaType = isset(sc->sc_ucode_api, IWM_UCODE_TLV_API_STA_TYPE);

    // 1) Multi-TID firmware RX BA sessions on the peer station (STA 3).
    const uint64_t nowUS = iwmAwdlTxUptimeUS();
    int slotIdx = -1;
    for (unsigned i = 0; i < kIwmAwdlRxBaMaxSlots; ++i) {
        if (awdlRxBaSlots[i].applied && awdlRxBaSlots[i].tid == tid) {
            slotIdx = int(i);
            break;
        }
    }
    const auto refreshSummary = [&] {
        bool any = false;
        uint64_t bestUS = 0;
        int best = -1;
        for (unsigned i = 0; i < kIwmAwdlRxBaMaxSlots; ++i) {
            if (awdlRxBaSlots[i].applied && awdlRxBaSlots[i].baid != 0xff) {
                any = true;
                if (best < 0 || awdlRxBaSlots[i].lastUsedUS >= bestUS) {
                    best = int(i);
                    bestUS = awdlRxBaSlots[i].lastUsedUS;
                }
            }
        }
        awdlRxBaApplied = any;
        if (best >= 0) {
            awdlRxBaTid = awdlRxBaSlots[best].tid;
            awdlRxBaBaid = awdlRxBaSlots[best].baid;
            awdlRxBaSsn = awdlRxBaSlots[best].ssn;
        } else {
            awdlRxBaTid = 0;
            awdlRxBaBaid = 0xff;
            awdlRxBaSsn = 0;
        }
    };
    const auto removeSlot = [&](AwdlRxBaSlot &slot) {
        if (!slot.applied || slot.baid == 0xff)
            return;
        struct iwm_add_sta_cmd rm{};
        rm.sta_id = kIwmAwdlPeerStaId;
        rm.mac_id_n_color = htole32(awdlMacIdColor);
        rm.add_modify = IWM_STA_MODE_MODIFY;
        rm.modify_mask = IWM_STA_MODIFY_REMOVE_BA_TID;
        rm.remove_immediate_ba_tid = slot.tid;
        if (haveStaType)
            rm.station_type = IWM_STA_LINK;
        uint32_t rmStatus = IWM_ADD_STA_SUCCESS;
        (void)iwm_send_cmd_pdu_status(sc, IWM_ADD_STA,
            haveStaType ? sizeof(rm) : sizeof(struct iwm_add_sta_cmd_v7), &rm, &rmStatus);
        slot.applied = false;
        slot.tid = 0;
        slot.baid = 0xff;
        slot.ssn = 0;
        slot.lastUsedUS = 0;
        slot.reorder.reset([](mbuf_t drop) { mbuf_freem(drop); });
    };

    if (slotIdx >= 0 && awdlRxBaSlots[slotIdx].ssn == awdlRxBaReq.ssn &&
        (!awdlRxReorderEnabled || awdlRxBaSlots[slotIdx].reorder.active)) {
        // Identical active TID+SSN (and reorder still active, not cleared by DELBA):
        // just answer the ADDBA retry without tearing down BA.
        awdlRxBaSlots[slotIdx].lastUsedUS = nowUS;
        refreshSummary();
    } else {
        if (slotIdx >= 0) {
            // Same TID, new SSN: replace only this slot.
            removeSlot(awdlRxBaSlots[slotIdx]);
        } else {
            // New TID: pick a free slot, or evict the least-recently-used slot.
            for (unsigned i = 0; i < kIwmAwdlRxBaMaxSlots; ++i) {
                if (!awdlRxBaSlots[i].applied) {
                    slotIdx = int(i);
                    break;
                }
            }
            if (slotIdx < 0) {
                unsigned oldest = 0;
                for (unsigned i = 1; i < kIwmAwdlRxBaMaxSlots; ++i) {
                    if (awdlRxBaSlots[i].lastUsedUS < awdlRxBaSlots[oldest].lastUsedUS)
                        oldest = i;
                }
                slotIdx = int(oldest);
                removeSlot(awdlRxBaSlots[slotIdx]);
            }
        }
        auto &slot = awdlRxBaSlots[slotIdx];
        struct iwm_add_sta_cmd cmd{};
        cmd.sta_id = kIwmAwdlPeerStaId;
        cmd.mac_id_n_color = htole32(awdlMacIdColor);
        cmd.add_modify = IWM_STA_MODE_MODIFY;
        cmd.modify_mask = IWM_STA_MODIFY_ADD_BA_TID;
        cmd.add_immediate_ba_tid = tid;
        cmd.add_immediate_ba_ssn = htole16(awdlRxBaReq.ssn);
        cmd.rx_ba_window = htole16(awdlRxBaReq.window);
        if (haveStaType)
            cmd.station_type = IWM_STA_LINK;
        uint32_t status = IWM_ADD_STA_SUCCESS;
        const int err = iwm_send_cmd_pdu_status(sc, IWM_ADD_STA,
            haveStaType ? sizeof(cmd) : sizeof(struct iwm_add_sta_cmd_v7), &cmd, &status);
        awdlRxBaResult = err ? (0x80000000U | uint32_t(err)) : status;
        if (err || (status & IWM_ADD_STA_STATUS_MASK) != IWM_ADD_STA_SUCCESS ||
            !(status & IWM_ADD_STA_BAID_VALID_MASK)) {
            ++awdlRxBaErrors;
            awdlRxBaPending = false; // the peer retries; do not answer yet
            refreshSummary();
            return err ? err : EIO;
        }
        slot.applied = true;
        slot.tid = tid;
        slot.ssn = awdlRxBaReq.ssn;
        slot.baid = uint8_t((status & IWM_ADD_STA_BAID_MASK) >> IWM_ADD_STA_BAID_SHIFT);
        slot.lastUsedUS = nowUS;
        if (awdlRxReorderEnabled) {
            slot.reorder.start(slot.baid, slot.tid, slot.ssn, awdlRxBaReq.window,
                               [](mbuf_t drop) { mbuf_freem(drop); });
        }
        refreshSummary();
    }

    // 2) ADDBA response, accepting the session (status 0, no A-MSDU).
    uint8_t frame[ItlAWDL::kAddbaResponseLength] = {};
    const size_t length = ItlAWDL::buildAddbaResponse(frame, sizeof(frame), awdlRxBaReq,
        sc->sc_awdl_addr, ++awdlRxBaSeq, 0, false);
    if (!length) {
        ++awdlRxBaErrors;
        awdlRxBaPending = false;
        return EINVAL;
    }
    mbuf_t packet = nullptr;
    unsigned maxChunks = 1;
    if (mbuf_allocpacket(MBUF_DONTWAIT, length, &maxChunks, &packet) || !packet) {
        ++awdlRxBaErrors;
        return ENOMEM;
    }
    mbuf_copyback(packet, 0, length, frame, MBUF_WAITOK);
    mbuf_pkthdr_setlen(packet, length);
    const int err = iwm_awdl_tx_submit(sc, packet, sc->sc_awdl_addr);
    if (!err) {
        ++awdlRxBaAnswers;
        awdlRxBaPending = false;
    } else {
        ++awdlRxBaErrors;
    }
    return err;
}

// Hardware-level Away TX pause on the AWDL peer station (aligned with hal_iwx
// awdlCoexPeerPauseStep): assert IWM_STA_FLG_DISABLE_TX while the peer is away
// on an explicit foreign channel (e.g. ch 6) so frames already queued on
// awdlAggQueue wait in firmware instead of burning retries and triggering TX
// DELBA, then synchronously confirm resume when the peer returns.
void ItlIwm::
iwm_awdl_peer_tx_pause_step(struct iwm_softc *sc, bool wantPause)
{
    if (!awdlTx.ready || awdlTx.halted || awdlTx.generation != sc->sc_generation || dmaDetaching)
        return;
    if (!awdlPeerStaCreated) {
        awdlPeerTxPaused = false;
        return;
    }
    const bool shouldPause = awdlPeerHwPauseEnabled && wantPause &&
        awdlBaAccepted && awdlBaStaApplied && awdlAggQueueEnabled &&
        !awdlPeerStaSwitching && !awdlPeerStaSwitchPending && !awdlBaTxDelbaPending;
    if (shouldPause == awdlPeerTxPaused)
        return;
    const bool haveStaType = isset(sc->sc_ucode_api, IWM_UCODE_TLV_API_STA_TYPE);
    struct iwm_add_sta_cmd cmd{};
    cmd.sta_id = kIwmAwdlPeerStaId;
    cmd.mac_id_n_color = htole32(awdlMacIdColor);
    cmd.add_modify = IWM_STA_MODE_MODIFY;
    cmd.station_flags = htole32(shouldPause ? IWM_STA_FLG_DISABLE_TX : 0);
    cmd.station_flags_msk = htole32(IWM_STA_FLG_DISABLE_TX);
    if (haveStaType)
        cmd.station_type = IWM_STA_LINK;
    const uint16_t cmdLen = haveStaType ? sizeof(cmd) : sizeof(struct iwm_add_sta_cmd_v7);
    if (shouldPause) {
        if (iwm_send_cmd_pdu(sc, IWM_ADD_STA, IWM_CMD_ASYNC, cmdLen, &cmd) == 0) {
            awdlPeerTxPaused = true;
            ++awdlPeerTxHwPauses;
        } else {
            ++awdlPeerTxHwPauseErrors;
        }
        return;
    }
    const int generation = sc->sc_generation;
    const unsigned epoch = awdlEpoch;
    uint32_t status = IWM_ADD_STA_SUCCESS;
    const int err = iwm_send_cmd_pdu_status(sc, IWM_ADD_STA, cmdLen, &cmd, &status);
    if (epoch != awdlEpoch || generation != sc->sc_generation || dmaDetaching || !awdlPeerStaCreated) {
        awdlPeerTxPaused = false;
        return;
    }
    if (err == 0 && (status & IWM_ADD_STA_STATUS_MASK) == IWM_ADD_STA_SUCCESS) {
        awdlPeerTxPaused = false;
        ++awdlPeerTxHwResumes;
        if (sc->txq[awdlAggQueue].queued > 0)
            awdlTx.lastProgress = iwmAwdlTxUptimeUS();
    } else {
        ++awdlPeerTxHwPauseErrors;
    }
}

unsigned ItlIwm::
iwm_awdl_tx_pump(struct iwm_softc *sc, const uint8_t *address, unsigned budget, bool allowLqInit)
{
    auto &ring = sc->txq[kIwmAwdlTxQueue];
    auto &aggRing = sc->txq[awdlAggQueue];
    const auto queuedTotal = [&] { return ring.queued + aggRing.queued; };
    const int aggCap = (awdlBaPeerWindow && awdlBaPeerWindow < 64)
        ? int(awdlBaPeerWindow) : kIwmAwdlAggTxWindow;
    const bool aggReady = awdlBaEnabled && awdlBaAccepted && awdlBaStaApplied &&
        awdlPeerStaCreated && !awdlBaTxDelbaPending &&
        !awdlPeerStaSwitchPending && !awdlPeerStaSwitching;
    unsigned submitted = 0;
    for (unsigned sent = 0; sent < budget && queuedTotal() < kIwmAwdlTxWindow &&
         (!aggReady || aggRing.queued < aggCap); ++sent) {
        mbuf_t packet = nullptr;
        const auto built = itlAWDLBuildTransmit(getController(), &packet);
        if (built != kIOReturnSuccess || !packet) {
            if (packet)
                mbuf_freem(packet);
            break;
        }
        if (allowLqInit && awdlLqEnabled && awdlBaStaApplied && !awdlLqApplied &&
            ItlAWDL::classifyIwmTx(static_cast<const uint8_t *>(mbuf_data(packet)),
                                   mbuf_len(packet), address) == ItlAWDL::IwmTxFrame::UnicastData)
            iwm_awdl_lq_apply(sc);
        if (iwm_awdl_tx_submit(sc, packet, address)) {
            ++awdlTx.submitErrors;
        } else {
            ++submitted;
            if (awdlAwSyncEnabled) {
                ++awdlAwSyncSent;
                if (!awdlAwSyncSched.known())
                    ++awdlAwSyncUnknown;
            }
        }
    }
    // ItlAWDLInterface::serviceTransmit() returns at most 32 completed Skywalk
    // descriptors per call; drain twice when >32 frames were popped so Skywalk
    // completion recycling never caps 64-frame bursts.
    const unsigned servicePasses = submitted > 32 ? 2U : 1U;
    for (unsigned pass = 0; pass < servicePasses; ++pass)
        (void)itlAWDLServiceTransmit(getController());
    return submitted;
}

int ItlIwm::
iwm_awdl_tx_tick(struct iwm_softc *sc, uint8_t channel, const uint8_t *address)
{
    if (!awdlTx.ready || awdlTx.halted || awdlTx.generation != sc->sc_generation || dmaDetaching)
        return 0;
    auto &ring = sc->txq[kIwmAwdlTxQueue];
    auto &aggRing = sc->txq[awdlAggQueue];
    const auto queuedTotal = [&] { return ring.queued + aggRing.queued; };
    const uint64_t now = iwmAwdlTxUptimeUS();
    if (queuedTotal() && awdlTx.lastProgress &&
        now - awdlTx.lastProgress >= kIwmAwdlTxTimeoutUS) {
        iwm_awdl_umi_done(false);
        awdlTx.halted = true;
        ++awdlTx.stuck;
        return ETIMEDOUT;
    }
    if (!channel || iwm_awdl_station_channel() != channel) {
        ++awdlTx.refusedChannel;
        return 0;
    }
    if (!iwm_awdl_active(sc))
        return 0;

    iwm_awdl_rxba_tick(sc);
    iwm_awdl_rx_reorder_expire(now);
    if (awdlLqUpdatePending && awdlLqEnabled && awdlBaStaApplied)
        iwm_awdl_lq_apply(sc, true);
    if (awdlElectionEnabled &&
        (!awdlElectionRunUS || now < awdlElectionRunUS || now - awdlElectionRunUS >= 100000ULL ||
         itlAWDLMacChoiceVersion != awdlElectionLastMacChoiceVer))
        iwm_awdl_election_run(sc, now);
    const bool dataActive = awdlTx.lastData && now - awdlTx.lastData < 1000000;
    const bool electFresh = awdlElectionEnabled && awdlElectionRunUS &&
        now >= awdlElectionRunUS && now - awdlElectionRunUS <= 1000000ULL;
    const ItlAWDL::Clock syncClock = electFresh && awdlElectionNow.clockValid
        ? awdlElectionNow.clock : ItlAWDL::ownClock();
    const bool syncIsMaster = !electFresh || !awdlElectionNow.following;
    const bool umiPending = awdlUmiEnabled && !awdlUmiInFlight &&
        __atomic_load_n(&itlAWDLUmiPending, __ATOMIC_ACQUIRE) != 0;
    const bool nonSocialChannel = !ItlIwmAWDL::isSocialChannel(channel);
    const uint16_t activeMaskOverride = (nonSocialChannel && awdlAwSyncEnabled &&
        awdlAwSyncSched.known() && awdlAwSyncSched.fresh(now))
        ? ItlAWDL::IwmSyncScheduler::buildPresentSlotMask(
            awdlAwSyncSched.channels, channel, awdlAwSyncSched.entryOffset())
        : uint16_t(0);
    const auto syncDec = awdlSyncSched.decide(now, dataActive, umiPending, syncClock, true,
                                              syncIsMaster, activeMaskOverride);
    const bool syncSuppressed = awdlHonorOff && !awdlStandaloneBound &&
        __atomic_load_n(&itlAWDLSyncOn, __ATOMIC_ACQUIRE) == 0;
    if (syncSuppressed && syncDec.reason != ItlAWDL::IwmSyncReason::None) {
        ++awdlOffSyncSkips;
    } else if (queuedTotal() < kIwmAwdlTxWindow && syncDec.reason != ItlAWDL::IwmSyncReason::None) {
        if (syncDec.isUmi)
            __atomic_store_n(&itlAWDLUmiGo, 1U, __ATOMIC_RELEASE);
        mbuf_t packet = nullptr;
        const auto built = itlAWDLIwmBuildSyncProbe(getController(), &packet, now, channel);
        __atomic_store_n(&itlAWDLUmiGo, 0U, __ATOMIC_RELEASE);
        awdlTx.buildResult = built;
        bool frameIsUmi = false;
        uint8_t frameUmiPeer[6] = {};
        if (built == kIOReturnSuccess && packet) {
            ++awdlTx.built;
            if (syncDec.isUmi && mbuf_len(packet) >= 24) {
                const auto *fb = static_cast<const uint8_t *>(mbuf_data(packet));
                if (!(fb[4] & 1)) {
                    frameIsUmi = true;
                    memcpy(frameUmiPeer, fb + 4, 6);
                }
            }
            const int submitSlot = sc->txq[kIwmAwdlTxQueue].cur;
            const int submitErr = iwm_awdl_tx_submit(sc, packet, address);
            if (!submitErr) {
                awdlTx.lastSync = now;
                awdlSyncSched.noteSent(now, syncDec, syncClock, true);
                if (syncDec.reason == ItlAWDL::IwmSyncReason::AwSlot)
                    ++awdlSyncAwAligned;
                else if (syncDec.reason == ItlAWDL::IwmSyncReason::Fallback)
                    ++awdlSyncFallback;
                if (frameIsUmi) {
                    awdlUmiInFlight = true;
                    awdlUmiInFlightSlot = submitSlot;
                    memcpy(awdlUmiInFlightPeer, frameUmiPeer, 6);
                    ++awdlUmiSubmitted;
                }
            } else {
                ++awdlTx.submitErrors;
                if (frameIsUmi) {
                    ++awdlUmiSubmitFailed;
                    itlAWDLUmiTxResult(getController(), frameUmiPeer, false);
                }
            }
        } else if (packet) {
            mbuf_freem(packet);
        }
    }

    // M1: data only, and only when the peer's window is actually known. Sync
    // frames keep their own cadence so our timing advertisement is unaffected.
    // D9: pass dozing = !dataActive so the 2 ms awake-start gate only applies
    // when the peer is idle. Align Away pauses with hal_iwx PeerBulkState:
    // only pause on explicit foreign-channel slots during sustained bulk TX
    // when the peer is not streaming large data frames to us (never delay
    // RX-side QUIC ACKs or connection setup).
    // Pause on explicit foreign-channel slots (e.g. single 65 ms ch 6 slot)
    // even during setup (aligning with hal_iwx iface161) so rapportd TCP
    // control frames are not fired at a peer that already switched to ch 6;
    // hardware IWM_STA_FLG_DISABLE_TX remains gated on awdlAggQueueEnabled.
    const bool bulkTx = awdlAwSyncGate.noteBulkTx(now, awdlTx.bigData) &&
        awdlBigTxUS && now >= awdlBigTxUS && now - awdlBigTxUS < 500000ULL;
    const bool recentBigRx = awdlBigRxUS && now >= awdlBigRxUS &&
        now - awdlBigRxUS < 500000ULL;
    const bool allowAwayPause = !awdlTxNoPause;
    const bool recentPeerRx = iwmAwdlHasAddr(awdlAwSyncAddr) &&
        awdlDataActivity.hasRecentRx(awdlAwSyncAddr, now, 100000ULL);
    const bool peerDozing = !bulkTx && !recentBigRx && !recentPeerRx &&
        awdlAwSyncSched.presentEntries() <= ItlAWDL::kPeerDozeMaxEntries;
    uint64_t holdUS = 0;
    const uint64_t maxAwayWaitUS = (nonSocialChannel && awdlAwSyncSched.presentEntries() > 0)
        ? ItlAWDL::IwmAwSyncGate::kMultiSlotAwayMaxWaitUS
        : ItlAWDL::IwmAwSyncGate::kAwayMaxWaitUS;
    const bool held = iwm_aw_sync_wait(now, &holdUS, peerDozing, allowAwayPause, maxAwayWaitUS);
    iwm_awdl_peer_tx_pause_step(sc, held && awdlAwSyncGate.awayActive);
    if (held || awdlPeerTxPaused)
        return 0;
    if (awdlBaAccepted && awdlBaStaApplied && awdlAggQueueEnabled && (bulkTx || aggRing.queued > 0) &&
        awdlAwSyncEnabled && awdlAwSyncGate.inForeignDrain(awdlAwSyncSched, now))
        return 0;

    // D8: push up to 32 frames per tick so the firmware always has a batch
    // waiting when it starts an A-MPDU (AGG_START).
    // -itlawdltx64: 64 frames per tick lifts the submission ceiling while
    // BA completion-driven refill feeds the queue continuously.
    const unsigned txBudget = awdlTxBurst64 ? 64 : 32;
    (void)iwm_awdl_tx_pump(sc, address, txBudget, true);
    return 0;
}

void ItlIwm::
iwm_awdl_tx_publish()
{
    auto *root = getController();
    if (!root)
        return;
    // Stall triage: queued frames mean the peer or firmware stopped completing;
    // an old last-progress with an empty queue means nothing was handed to us.
    root->setProperty("ITLAWDLIwmTxQueued", com.txq[kIwmAwdlTxQueue].queued, 32);
    root->setProperty("ITLAWDLIwmTxAggQueued", com.txq[awdlAggQueue].queued, 32);
    root->setProperty("ITLAWDLIwmTxSubmitErrors", awdlTx.submitErrors, 32);
    root->setProperty("ITLAWDLIwmTxNoStatus", awdlTx.noStatus, 32);
    root->setProperty("ITLAWDLIwmTxAggRuns", awdlTx.aggRuns, 32);
    root->setProperty("ITLAWDLIwmTxAggFrames", awdlTx.aggFrames, 32);
    root->setProperty("ITLAWDLIwmTxAggMax", awdlTx.aggMax, 32);
    root->setProperty("ITLAWDLIwmTxAggBaRuns", awdlTx.aggBaRuns, 32);
    root->setProperty("ITLAWDLIwmTxAggBaTxed", awdlTx.aggBaTxed, 32);
    root->setProperty("ITLAWDLIwmTxAggBaAcked", awdlTx.aggBaAcked, 32);
    root->setProperty("ITLAWDLIwmTxAggBaMax", awdlTx.aggBaMax, 32);
    root->setProperty("ITLAWDLIwmTxAggLastRate", awdlTx.aggLastRate, 32);
    root->setProperty("ITLAWDLIwmTxAggLastFail", awdlTx.aggLastFail, 32);
    root->setProperty("ITLAWDLIwmTxSingleLastRate", awdlTx.singleLastRate, 32);
    root->setProperty("ITLAWDLIwmTxSingleLastFail", awdlTx.singleLastFail, 32);
    root->setProperty("ITLAWDLIwmQueueConflict", awdlTx.queueConflict, 32);
    root->setProperty("ITLAWDLIwmStaAggMask", uint32_t(com.agg_queue_mask), 32);
    const uint64_t txNowUS = iwmAwdlTxUptimeUS();
    root->setProperty("ITLAWDLIwmTxAgeMS", awdlTx.lastProgress ?
        uint32_t((txNowUS - awdlTx.lastProgress) / 1000) : 0xffffffff, 32);
    root->setProperty("ITLAWDLIwmTxDataAgeMS", awdlTx.lastData ?
        uint32_t((txNowUS - awdlTx.lastData) / 1000) : 0xffffffff, 32);
    root->setProperty("ITLAWDLIwmTxGapCount", awdlTx.txGapCount, 32);
    root->setProperty("ITLAWDLIwmTxGapAvgUS", awdlTx.txGapCount ?
        uint32_t(awdlTx.txGapSumUS / awdlTx.txGapCount) : 0, 32);
    root->setProperty("ITLAWDLIwmTxGapMaxUS", awdlTx.txGapMaxUS, 32);
    root->setProperty("ITLAWDLIwmTxGapOver1ms", awdlTx.txGapOver1ms, 32);
    root->setProperty("ITLAWDLIwmTxGapOver3ms", awdlTx.txGapOver3ms, 32);
    root->setProperty("ITLAWDLIwmTxGapOver5ms", awdlTx.txGapOver5ms, 32);
    root->setProperty("ITLAWDLIwmBaEnabled", awdlBaEnabled);
    root->setProperty("ITLAWDLIwmBaTried", awdlBaTried);
    root->setProperty("ITLAWDLIwmBaAccepted", awdlBaAccepted);
    root->setProperty("ITLAWDLIwmBaAnswers", awdlBaAnswers, 32);
    root->setProperty("ITLAWDLIwmBaStatus", awdlBaStatus, 32);
    root->setProperty("ITLAWDLIwmBaErrors", awdlBaErrors, 32);
    root->setProperty("ITLAWDLIwmBaBlock", awdlBaBlock, 32);
    root->setProperty("ITLAWDLIwmBaCalls", awdlBaCalls, 32);
    root->setProperty("ITLAWDLIwmBaAttempts", awdlBaAttempts, 32);
    root->setProperty("ITLAWDLIwmBaSeen", awdlBaSeen, 32);
    root->setProperty("ITLAWDLIwmRxBaEnabled", awdlRxBaEnabled);
    root->setProperty("ITLAWDLIwmRxBaSeen", awdlRxBaSeen, 32);
    root->setProperty("ITLAWDLIwmRxBaPending", awdlRxBaPending);
    root->setProperty("ITLAWDLIwmRxBaApplied", awdlRxBaApplied);
    root->setProperty("ITLAWDLIwmRxBaTid", uint32_t(awdlRxBaTid), 32);
    root->setProperty("ITLAWDLIwmRxBaBaid", uint32_t(awdlRxBaBaid), 32);
    root->setProperty("ITLAWDLIwmRxBaResult", awdlRxBaResult, 32);
    root->setProperty("ITLAWDLIwmRxBaAnswers", awdlRxBaAnswers, 32);
    root->setProperty("ITLAWDLIwmRxBaErrors", awdlRxBaErrors, 32);
    root->setProperty("ITLAWDLIwmRxBaIgnored", awdlRxBaIgnored, 32);
    uint32_t rxBaTidMask = 0;
    bool rxReorderAnyActive = false;
    uint32_t rxReorderStored = 0;
    uint32_t rxReorderDirect = 0, rxReorderBuffered = 0, rxReorderReleased = 0;
    uint32_t rxReorderDupDrop = 0, rxReorderTimeouts = 0, rxReorderBarRel = 0, rxReorderWinJumps = 0;
    for (unsigned i = 0; i < kIwmAwdlRxBaMaxSlots; ++i) {
        const auto &slot = awdlRxBaSlots[i];
        if (slot.applied)
            rxBaTidMask |= (1U << slot.tid);
        if (slot.reorder.active)
            rxReorderAnyActive = true;
        rxReorderStored += uint32_t(slot.reorder.numStored);
        rxReorderDirect += slot.reorder.stats.deliveredDirect;
        rxReorderBuffered += slot.reorder.stats.buffered;
        rxReorderReleased += slot.reorder.stats.released;
        rxReorderDupDrop += slot.reorder.stats.dupDropped;
        rxReorderTimeouts += slot.reorder.stats.timeouts;
        rxReorderBarRel += slot.reorder.stats.barReleases;
        rxReorderWinJumps += slot.reorder.stats.winJumps;
    }
    root->setProperty("ITLAWDLIwmRxBaTidMask", rxBaTidMask, 32);
    root->setProperty("ITLAWDLIwmBaDelbaSeen", awdlBaDelbaSeen, 32);
    root->setProperty("ITLAWDLIwmBaTxDelbaSeen", awdlBaTxDelbaSeen, 32);
    root->setProperty("ITLAWDLIwmBaTxDelbaPending", awdlBaTxDelbaPending);
    root->setProperty("ITLAWDLIwmBaTxDelbaRecoveries", awdlBaTxDelbaRecoveries, 32);
    root->setProperty("ITLAWDLIwmBaRxDelbaSeen", awdlBaRxDelbaSeen, 32);
    root->setProperty("ITLAWDLIwmRxReorderEnabled", awdlRxReorderEnabled);
    root->setProperty("ITLAWDLIwmRxReorderActive", rxReorderAnyActive);
    root->setProperty("ITLAWDLIwmRxReorderStored", rxReorderStored, 32);
    root->setProperty("ITLAWDLIwmRxReorderDirect", rxReorderDirect, 32);
    root->setProperty("ITLAWDLIwmRxReorderBuffered", rxReorderBuffered, 32);
    root->setProperty("ITLAWDLIwmRxReorderReleased", rxReorderReleased, 32);
    root->setProperty("ITLAWDLIwmRxReorderDupDrop", rxReorderDupDrop, 32);
    root->setProperty("ITLAWDLIwmRxReorderTimeouts", rxReorderTimeouts, 32);
    root->setProperty("ITLAWDLIwmRxReorderBarRel", rxReorderBarRel, 32);
    root->setProperty("ITLAWDLIwmRxReorderWinJumps", rxReorderWinJumps, 32);
    root->setProperty("ITLAWDLIwmRxDiag", awdlRxDiag);
    root->setProperty("ITLAWDLIwmRxDiagData", awdlRxDiagData, 32);
    root->setProperty("ITLAWDLIwmRxGapLt20", awdlRxGapLt20, 32);
    root->setProperty("ITLAWDLIwmRxGap20to100", awdlRxGap20to100, 32);
    root->setProperty("ITLAWDLIwmRxGap100to500", awdlRxGap100to500, 32);
    root->setProperty("ITLAWDLIwmRxGap500to2k", awdlRxGap500to2k, 32);
    root->setProperty("ITLAWDLIwmRxGapGt2k", awdlRxGapGt2k, 32);
    root->setProperty("ITLAWDLIwmRxBursts", awdlRxBursts, 32);
    root->setProperty("ITLAWDLIwmRxSnContig", awdlRxSnContig, 32);
    root->setProperty("ITLAWDLIwmRxSnGaps", awdlRxSnGaps, 32);
    root->setProperty("ITLAWDLIwmRxNoBa", awdlRxNoBa, 32);
    root->setProperty("ITLAWDLIwmRxRateFlags", awdlRxRateFlags, 32);
    root->setProperty("ITLAWDLIwmRxRateVht", awdlRxRateVht, 32);
    root->setProperty("ITLAWDLIwmRxRateVht2ss", awdlRxRateVht2ss, 32);
    root->setProperty("ITLAWDLIwmRxRateHt", awdlRxRateHt, 32);
    root->setProperty("ITLAWDLIwmRxRateLegacy", awdlRxRateLegacy, 32);
    root->setProperty("ITLAWDLIwmRxMcs", awdlRxMcsLast, 32);
    root->setProperty("ITLAWDLIwmRxNss", awdlRxNssLast, 32);
    root->setProperty("ITLAWDLIwmRxNssMax", awdlRxNssMax, 32);
    root->setProperty("ITLAWDLIwmRxBw", awdlRxBwLast, 32);
    root->setProperty("ITLAWDLIwmRxSgi", awdlRxSgiLast, 32);
    root->setProperty("ITLAWDLIwmBaStaApplied", awdlBaStaApplied);
    root->setProperty("ITLAWDLIwmBaStaResult", awdlBaStaResult, 32);
    root->setProperty("ITLAWDLIwmPeerStaCreated", awdlPeerStaCreated);
    root->setProperty("ITLAWDLIwmPeerStaSwitches", awdlPeerStaSwitches, 32);
    root->setProperty("ITLAWDLIwmPeerHwPauseEnabled", awdlPeerHwPauseEnabled);
    root->setProperty("ITLAWDLIwmPeerTxPaused", awdlPeerTxPaused);
    root->setProperty("ITLAWDLIwmPeerTxHwPauses", awdlPeerTxHwPauses, 32);
    root->setProperty("ITLAWDLIwmPeerTxHwResumes", awdlPeerTxHwResumes, 32);
    root->setProperty("ITLAWDLIwmPeerTxHwPauseErrors", awdlPeerTxHwPauseErrors, 32);
    root->setProperty("ITLAWDLIwmBaRefillEnabled", awdlBaRefillEnabled);
    root->setProperty("ITLAWDLIwmBaRefillKicks", awdlBaRefillKicks, 32);
    root->setProperty("ITLAWDLIwmBaRefillFrames", awdlBaRefillFrames, 32);
    root->setProperty("ITLAWDLIwmBaEmptyWithReady", awdlBaEmptyWithReady, 32);
    root->setProperty("ITLAWDLIwmIntCoalescing", uint32_t(awdlIntCoalescing), 32);
    root->setProperty("ITLAWDLIwmLqRtsEnabled", awdlLqRtsEnabled);
    root->setProperty("ITLAWDLIwmBaPeerWindow", uint32_t(awdlBaPeerWindow), 32);
    if (awdlPeerStaCreated) {
        char peerStaStr[20] = {};
        snprintf(peerStaStr, sizeof(peerStaStr), "%02x:%02x:%02x:%02x:%02x:%02x",
            awdlPeerStaAddr[0], awdlPeerStaAddr[1], awdlPeerStaAddr[2],
            awdlPeerStaAddr[3], awdlPeerStaAddr[4], awdlPeerStaAddr[5]);
        root->setProperty("ITLAWDLIwmPeerStaPeer", peerStaStr);
    } else {
        root->setProperty("ITLAWDLIwmPeerStaPeer", "none");
    }
    root->setProperty("ITLAWDLIwmAggQueueEnabled", awdlAggQueueEnabled);
    root->setProperty("ITLAWDLIwmAggQueueResult", awdlAggQueueResult, 32);
    root->setProperty("ITLAWDLIwmBaTidActive", uint32_t(awdlBaTidActive), 32);
    root->setProperty("ITLAWDLIwmAggQueueId", uint32_t(awdlAggQueue), 32);
    root->setProperty("ITLAWDLIwmLqEnabled", awdlLqEnabled);
    root->setProperty("ITLAWDLIwmLqArmed", awdlLqArmed);
    root->setProperty("ITLAWDLIwmBaStartSeq", awdlBaStartSeq, 32);
    root->setProperty("ITLAWDLIwmBaSeqNext", awdlBaSeq & 0x0fff, 32);
    root->setProperty("ITLAWDLIwmDataSeqNext", awdlDataSeq & 0x0fff, 32);
    root->setProperty("ITLAWDLIwmBaNotifTid", awdlBaNotifTid, 32);
    root->setProperty("ITLAWDLIwmBaNotifSeqCtl", awdlBaNotifSeqCtl, 32);
    root->setProperty("ITLAWDLIwmBaNotifScdSsn", awdlBaNotifScdSsn, 32);
    root->setProperty("ITLAWDLIwmBaNotifFlow", awdlBaNotifFlow, 32);
    root->setProperty("ITLAWDLIwmBaNotifTxed", awdlBaNotifTxed, 32);
    root->setProperty("ITLAWDLIwmBaNotifAcked", awdlBaNotifAcked, 32);
    root->setProperty("ITLAWDLIwmBaNotifBmLo", awdlBaNotifBmLo, 32);
    root->setProperty("ITLAWDLIwmBaNotifBmHi", awdlBaNotifBmHi, 32);
    root->setProperty("ITLAWDLIwmLqApplied", awdlLqApplied);
    root->setProperty("ITLAWDLIwmLqResult", awdlLqResult, 32);
    root->setProperty("ITLAWDLIwmLqSends", awdlLqSends, 32);
    root->setProperty("ITLAWDLIwmLqTopRate", awdlLqTopRate, 32);
    root->setProperty("ITLAWDLIwmLqLdpc", !awdlVht80Bcc);
    root->setProperty("ITLAWDLIwmLqStbc", awdlLqStbcEnabled);
    root->setProperty("ITLAWDLIwmAggFrameLimit", uint32_t(awdlAggFrameLimit), 32);
    root->setProperty("ITLAWDLIwmLqStep", uint32_t(awdlRateStepper.currentStep), 32);
    root->setProperty("ITLAWDLIwmLqStepChanges", awdlRateStepper.stepChanges, 32);
    root->setProperty("ITLAWDLIwmLqBaSkippedAway", awdlLqBaSkippedAway, 32);
    root->setProperty("ITLAWDLIwmBaMpduDensUS", uint32_t(awdlBaMpduDensUS), 32);
    char stepBuf[128] = {};
    awdlRateStepper.formatStats(stepBuf, sizeof(stepBuf));
    root->setProperty("ITLAWDLIwmLqStepStats", stepBuf);
    root->setProperty("ITLAWDLIwmLqLastStepStats", awdlLqLastStepStats);
    root->setProperty("ITLAWDLIwmMimo2x2", awdlMimo2x2);
    root->setProperty("ITLAWDLIwmVht80", awdlVht80);
    root->setProperty("ITLAWDLIwmVht80Active", awdlVht80Active);
    root->setProperty("ITLAWDLIwmVht80Fallbacks", awdlVht80Fallbacks, 32);
    root->setProperty("ITLAWDLIwmTxRateFlags", awdlTx.rateFlags, 32);
    root->setProperty("ITLAWDLIwmValidTxAnt", uint32_t(iwm_fw_valid_tx_ant(&com)), 32);
    char baHex[3 * sizeof(awdlBaSample) + 1] = {};
    for (unsigned i = 0; i < awdlBaSampleLen && i < sizeof(awdlBaSample); ++i)
        snprintf(baHex + i * 3, 4, "%02x ", awdlBaSample[i]);
    root->setProperty("ITLAWDLIwmBaSample", baHex);
    root->setProperty("ITLAWDLIwmBaLastErr", awdlBaLastErr, 32);
    root->setProperty("ITLAWDLIwmBaPeer0", uint32_t(awdlAwSyncAddr[0]), 32);
    root->setProperty("ITLAWDLCoexTxReady", awdlTx.ready);
    root->setProperty("ITLAWDLCoexTxHalted", awdlTx.halted);
    root->setProperty("ITLAWDLCoexQueueResult", awdlTx.queueResult, 32);
    root->setProperty("ITLAWDLCoexStaResult", awdlTx.staResult, 32);
    root->setProperty("ITLAWDLCoexTxBuilt", awdlTx.built, 32);
    root->setProperty("ITLAWDLCoexTxLastBuildResult", awdlTx.buildResult, 32);
    root->setProperty("ITLAWDLCoexTxSubmitted", awdlTx.submitted, 32);
    root->setProperty("ITLAWDLCoexTxSubmitErrors", awdlTx.submitErrors, 32);
    root->setProperty("ITLAWDLCoexTxOK", awdlTx.ok, 32);
    root->setProperty("ITLAWDLCoexTxFailed", awdlTx.failed, 32);
    root->setProperty("ITLAWDLCoexTxNoStatus", awdlTx.noStatus, 32);
    root->setProperty("ITLAWDLCoexTxLastStatus", awdlTx.lastStatus, 32);
    root->setProperty("ITLAWDLCoexTxStuck", awdlTx.stuck, 32);
    root->setProperty("ITLAWDLCoexTxRefusedChannel", awdlTx.refusedChannel, 32);
    root->setProperty("ITLAWDLCoexDataTx", awdlTx.data, 32);
    root->setProperty("ITLAWDLCoexDataOK", awdlTx.dataOK, 32);
    root->setProperty("ITLAWDLCoexDataFailed", awdlTx.dataFailed, 32);
    root->setProperty("ITLAWDLCoexTxRate", awdlTx.rate, 32);
    root->setProperty("ITLAWDLCoexTxAntenna", awdlTx.antenna, 32);
    root->setProperty("ITLAWDLIwmElectionEnabled", awdlElectionEnabled);
    root->setProperty("ITLAWDLIwmElectionFollowing", awdlElectionNow.following);
    root->setProperty("ITLAWDLIwmElectionChanges", awdlElectionChanges, 32);
    root->setProperty("ITLAWDLIwmElectionMacOSUsed", awdlElectionMacOSUsed, 32);
    root->setProperty("ITLAWDLIwmElectionMacOSFallback", awdlElectionMacOSFallback, 32);
    root->setProperty("ITLAWDLIwmElectionPinned", awdlElectionPinned, 32);
    char electMasterStr[80] = {};
    snprintf(electMasterStr, sizeof(electMasterStr),
             "%02x:%02x:%02x:%02x:%02x:%02x hc=%u metric=%u clock=%d",
             awdlElectionNow.master[0], awdlElectionNow.master[1], awdlElectionNow.master[2],
             awdlElectionNow.master[3], awdlElectionNow.master[4], awdlElectionNow.master[5],
             awdlElectionNow.height, awdlElectionNow.masterMetric,
             awdlElectionNow.clockValid ? 1 : 0);
    root->setProperty("ITLAWDLIwmElectionMaster", electMasterStr);
    root->setProperty("ITLAWDLIwmSyncAwAligned", awdlSyncAwAligned, 32);
    root->setProperty("ITLAWDLIwmSyncFallback", awdlSyncFallback, 32);
    root->setProperty("ITLAWDLIwmUmiEnabled", awdlUmiEnabled);
    root->setProperty("ITLAWDLIwmUmiSubmitted", awdlUmiSubmitted, 32);
    root->setProperty("ITLAWDLIwmUmiAcked", awdlUmiAcked, 32);
    root->setProperty("ITLAWDLIwmUmiFailed", awdlUmiFailed, 32);
    root->setProperty("ITLAWDLIwmUmiSubmitFailed", awdlUmiSubmitFailed, 32);
}
#endif

static uint8_t iwm_mvm_mac80211_ac_to_ucode_ac(enum ieee80211_edca_ac ac)
{
   static const uint8_t mac80211_ac_to_ucode_ac[] = {
       IWM_AC_BE,
       IWM_AC_BK,
       IWM_AC_VI,
       IWM_AC_VO,
   };

   return mac80211_ac_to_ucode_ac[ac];
}

void ItlIwm::
iwm_mac_ctxt_cmd_common(struct iwm_softc *sc, struct iwm_node *in,
                        struct iwm_mac_ctx_cmd *cmd, uint32_t action)
{
#define IWM_EXP2(x)    ((1 << (x)) - 1)    /* CWmin = 2^ECWmin - 1 */
    struct ieee80211com *ic = &sc->sc_ic;
    struct ieee80211_node *ni = ic->ic_bss;
    int cck_ack_rates, ofdm_ack_rates;
    int i;
    
    cmd->id_and_color = htole32(IWM_FW_CMD_ID_AND_COLOR(in->in_id,
                                                        in->in_color));
    cmd->action = htole32(action);
    
    if (ic->ic_opmode == IEEE80211_M_MONITOR)
        cmd->mac_type = htole32(IWM_FW_MAC_TYPE_LISTENER);
#if defined(ITL_AWDL_NATIVE) && defined(AIRPORT_VTD)
    else if (apMacType && action == IWM_FW_CTXT_ACTION_ADD)
        cmd->mac_type = htole32((uint32_t)apMacType);   /* AP 探针：临时替换类型 */
#endif
    else if (ic->ic_opmode == IEEE80211_M_STA)
        cmd->mac_type = htole32(IWM_FW_MAC_TYPE_BSS_STA);
    else
        panic("unsupported operating mode %d\n", ic->ic_opmode);
#if defined(ITL_AWDL_NATIVE) && defined(AIRPORT_VTD)
    /* AP/GO 探针用独立 TSF（站点占 A），避免两个上下文抢同一个 TSF 资源。 */
    cmd->tsf_id = htole32(apMacType ? IWM_TSF_ID_B : IWM_TSF_ID_A);
#else
    cmd->tsf_id = htole32(IWM_TSF_ID_A);
#endif
    
    IEEE80211_ADDR_COPY(cmd->node_addr, ic->ic_myaddr);
    if (ic->ic_opmode == IEEE80211_M_MONITOR) {
        IEEE80211_ADDR_COPY(cmd->bssid_addr, etherbroadcastaddr);
        return;
    }
    
    IEEE80211_ADDR_COPY(cmd->bssid_addr, in->in_macaddr);
#if defined(ITL_AWDL_NATIVE) && defined(AIRPORT_VTD)
    if (apMacType && action == IWM_FW_CTXT_ACTION_ADD)
        /* 探针：AP/IBSS/PIBSS 的 BSSID 都是本机地址 */
        IEEE80211_ADDR_COPY(cmd->bssid_addr, ic->ic_myaddr);
#endif
    iwm_ack_rates(sc, in, &cck_ack_rates, &ofdm_ack_rates);
    cmd->cck_rates = htole32(cck_ack_rates);
    cmd->ofdm_rates = htole32(ofdm_ack_rates);
    
    cmd->cck_short_preamble
    = htole32((ic->ic_flags & IEEE80211_F_SHPREAMBLE)
              ? IWM_MAC_FLG_SHORT_PREAMBLE : 0);
    cmd->short_slot
    = htole32((ic->ic_flags & IEEE80211_F_SHSLOT)
              ? IWM_MAC_FLG_SHORT_SLOT : 0);
    
    for (i = 0; i < EDCA_NUM_AC; i++) {
        struct ieee80211_edca_ac_params *ac = &ic->ic_edca_ac[i];
        int txf = iwm_ac_to_tx_fifo[i];
        uint8_t ucode_ac = iwm_mvm_mac80211_ac_to_ucode_ac((enum ieee80211_edca_ac)i);
        
        cmd->ac[ucode_ac].cw_min = htole16(IWM_EXP2(ac->ac_ecwmin));
        cmd->ac[ucode_ac].cw_max = htole16(IWM_EXP2(ac->ac_ecwmax));
        cmd->ac[ucode_ac].aifsn = ac->ac_aifsn;
        cmd->ac[ucode_ac].fifos_mask = (1 << txf);
        cmd->ac[ucode_ac].edca_txop = htole16(ac->ac_txoplimit * 32);
    }
    if (ni->ni_flags & IEEE80211_NODE_QOS)
        cmd->qos_flags |= htole32(IWM_MAC_QOS_FLG_UPDATE_EDCA);
    
    if (ni->ni_flags & IEEE80211_NODE_HT) {
        enum ieee80211_htprot htprot =
        (enum ieee80211_htprot)(ni->ni_htop1 & IEEE80211_HTOP1_PROT_MASK);
        
        /* The fw does not distinguish between ht and fat */
        uint32_t ht_flag = IWM_MAC_PROT_FLG_HT_PROT | IWM_MAC_PROT_FLG_FAT_PROT;
        
        /*
         * See section 9.23.3.1 of IEEE 80211-2012.
         * Nongreenfield HT STAs Present is not supported.
         */
        switch (htprot) {
            case IEEE80211_HTPROT_NONE:
                break;
            case IEEE80211_HTPROT_NONMEMBER:
            case IEEE80211_HTPROT_NONHT_MIXED:
                cmd->protection_flags = htole32(ht_flag);
                break;
            case IEEE80211_HTPROT_20MHZ:
                /* Protect when channel wider than 20MHz */
                if (ni->ni_chw > IEEE80211_CHAN_WIDTH_20)
                    cmd->protection_flags = htole32(ht_flag);
                break;
            default:
                XYLog("Illegal protection mode %d\n", htprot);
                break;
        }
        
        cmd->qos_flags |= htole32(IWM_MAC_QOS_FLG_TGN);
    }
    if (ic->ic_flags & IEEE80211_F_USEPROT)
        cmd->protection_flags |= htole32(IWM_MAC_PROT_FLG_TGG_PROTECT);
    
    cmd->filter_flags = htole32(IWM_MAC_FILTER_ACCEPT_GRP);
#undef IWM_EXP2
}

void ItlIwm::
iwm_mac_ctxt_cmd_fill_sta(struct iwm_softc *sc, struct iwm_node *in,
                          struct iwm_mac_data_sta *sta, int assoc)
{
    struct ieee80211_node *ni = &in->in_ni;
    uint32_t dtim_off;
    uint64_t tsf;
    
    dtim_off = ni->ni_dtimcount * ni->ni_intval * IEEE80211_DUR_TU;
    memcpy(&tsf, ni->ni_tstamp, sizeof(tsf));
    tsf = letoh64(tsf);
    
    sta->is_assoc = htole32(assoc);
    sta->dtim_time = htole32(ni->ni_rstamp + dtim_off);
    sta->dtim_tsf = htole64(tsf + dtim_off);
    sta->bi = htole32(ni->ni_intval);
    sta->bi_reciprocal = htole32(iwm_reciprocal(ni->ni_intval));
    sta->dtim_interval = htole32(ni->ni_intval * ni->ni_dtimperiod);
    sta->dtim_reciprocal = htole32(iwm_reciprocal(sta->dtim_interval));
    sta->listen_interval = htole32(10);
    sta->assoc_id = htole32(ni->ni_associd);
    sta->assoc_beacon_arrive_time = htole32(ni->ni_rstamp);
}

int ItlIwm::
iwm_mac_ctxt_cmd(struct iwm_softc *sc, struct iwm_node *in, uint32_t action,
                 int assoc)
{
    struct ieee80211com *ic = &sc->sc_ic;
    struct ieee80211_node *ni = &in->in_ni;
    struct iwm_mac_ctx_cmd cmd;
    int active = (sc->sc_flags & IWM_FLAG_MAC_ACTIVE);
    
    if (action == IWM_FW_CTXT_ACTION_ADD && active) {
        XYLog("MAC already added");
        return 0;
    }
    if (action == IWM_FW_CTXT_ACTION_REMOVE && !active) {
        XYLog("MAC already removed");
        return 0;
    }
    
    memset(&cmd, 0, sizeof(cmd));
    
    iwm_mac_ctxt_cmd_common(sc, in, &cmd, action);
    
    if (ic->ic_opmode == IEEE80211_M_MONITOR) {
        cmd.filter_flags |= htole32(IWM_MAC_FILTER_IN_PROMISC |
                                    IWM_MAC_FILTER_IN_CONTROL_AND_MGMT |
                                    IWM_MAC_FILTER_ACCEPT_GRP |
                                    IWM_MAC_FILTER_IN_BEACON |
                                    IWM_MAC_FILTER_IN_PROBE_REQUEST |
                                    IWM_MAC_FILTER_IN_CRC32);
    }
#if defined(ITL_AWDL_NATIVE) && defined(AIRPORT_VTD)
    else if (apMacType && action == IWM_FW_CTXT_ACTION_ADD) {
        /*
         * 探针：GO 按 iwlwifi iwl_mvm_mac_ctxt_cmd_fill_ap() 填 ap 分支；
         * IBSS/PIBSS 的 union 布局不同，保持全零即可。
         * 过滤标志对三种类型都开 PROBE_REQUEST/BEACON，与 AP 语义一致。
         */
        cmd.filter_flags |= htole32(IWM_MAC_FILTER_IN_PROBE_REQUEST |
                                    IWM_MAC_FILTER_IN_BEACON);
        cmd.ac[IWM_TX_FIFO_VO].fifos_mask |= (1 << IWM_TX_FIFO_MCAST);
        if (apMacType == IWM_FW_MAC_TYPE_GO) {
            /* Linux 只在 ADD 时给 beacon_time 填当前系统时间；填 0 会让固件
             * 拿 TBTT 相对 0 去算，是典型的 assert 来源。 */
            cmd.ap.beacon_time = htole32((uint32_t)iwmAwdlTxUptimeUS());
            cmd.ap.beacon_tsf = 0;
            cmd.ap.bi = htole32(100);
            cmd.ap.bi_reciprocal = htole32(iwm_reciprocal(100));
            cmd.ap.dtim_interval = htole32(100 * 2);
            cmd.ap.dtim_reciprocal = htole32(iwm_reciprocal(100 * 2));
            cmd.ap.mcast_qid = htole32(0);
            cmd.ap.beacon_template = htole32(in->in_id);
        }
    }
#endif
    else if (!assoc || !ni->ni_associd || !ni->ni_dtimperiod)
    /*
     * Allow beacons to pass through as long as we are not
     * associated or we do not have dtim period information.
     */
        cmd.filter_flags |= htole32(IWM_MAC_FILTER_IN_BEACON);
    else
        iwm_mac_ctxt_cmd_fill_sta(sc, in, &cmd.sta, assoc);
    
    return iwm_send_cmd_pdu(sc, IWM_MAC_CONTEXT_CMD, 0, sizeof(cmd), &cmd);
}

int ItlIwm::
iwm_update_quotas(struct iwm_softc *sc, struct iwm_node *in, int running)
{
    struct iwm_time_quota_cmd_v1 cmd;
    int i, idx, num_active_macs, quota, quota_rem;
    int colors[IWM_MAX_BINDINGS] = { -1, -1, -1, -1, };
    int n_ifs[IWM_MAX_BINDINGS] = {0, };
    uint16_t id;
    
    memset(&cmd, 0, sizeof(cmd));
    
    /* currently, PHY ID == binding ID */
    if (in && in->in_phyctxt) {
        id = in->in_phyctxt->id;
        KASSERT(id < IWM_MAX_BINDINGS, "id < IWM_MAX_BINDINGS");
        colors[id] = in->in_phyctxt->color;
        if (running)
            n_ifs[id] = 1;
    }
    
    /*
     * The FW's scheduling session consists of
     * IWM_MAX_QUOTA fragments. Divide these fragments
     * equally between all the bindings that require quota
     */
    num_active_macs = 0;
    for (i = 0; i < IWM_MAX_BINDINGS; i++) {
        cmd.quotas[i].id_and_color = htole32(IWM_FW_CTXT_INVALID);
        num_active_macs += n_ifs[i];
    }
    
    quota = 0;
    quota_rem = 0;
    if (num_active_macs) {
        quota = IWM_MAX_QUOTA / num_active_macs;
        quota_rem = IWM_MAX_QUOTA % num_active_macs;
    }
    
    for (idx = 0, i = 0; i < IWM_MAX_BINDINGS; i++) {
        if (colors[i] < 0)
            continue;
        
        cmd.quotas[idx].id_and_color =
        htole32(IWM_FW_CMD_ID_AND_COLOR(i, colors[i]));
        
        if (n_ifs[i] <= 0) {
            cmd.quotas[idx].quota = htole32(0);
            cmd.quotas[idx].max_duration = htole32(0);
        } else {
            cmd.quotas[idx].quota = htole32(quota * n_ifs[i]);
            cmd.quotas[idx].max_duration = htole32(0);
        }
        idx++;
    }
    
    /* Give the remainder of the session to the first binding */
    cmd.quotas[0].quota = htole32(le32toh(cmd.quotas[0].quota) + quota_rem);
    
    if (isset(sc->sc_ucode_api, IWM_UCODE_TLV_API_QUOTA_LOW_LATENCY)) {
        struct iwm_time_quota_cmd cmd_v2;
        
        memset(&cmd_v2, 0, sizeof(cmd_v2));
        for (i = 0; i < IWM_MAX_BINDINGS; i++) {
            cmd_v2.quotas[i].id_and_color =
            cmd.quotas[i].id_and_color;
            cmd_v2.quotas[i].quota = cmd.quotas[i].quota;
            cmd_v2.quotas[i].max_duration =
            cmd.quotas[i].max_duration;
        }
        return iwm_send_cmd_pdu(sc, IWM_TIME_QUOTA_CMD, 0,
                                sizeof(cmd_v2), &cmd_v2);
    }
    
    return iwm_send_cmd_pdu(sc, IWM_TIME_QUOTA_CMD, 0, sizeof(cmd), &cmd);
}

int ItlIwm::
iwm_auth(struct iwm_softc *sc)
{
    XYLog("%s\n", __FUNCTION__);
    struct ieee80211com *ic = &sc->sc_ic;
    struct iwm_node *in = (struct iwm_node *)ic->ic_bss;
    uint32_t duration;
    int generation = sc->sc_generation, err;
    
    splassert(IPL_NET);
    
    // As in iwx_auth: the new access point's sequence numbers start fresh, and 0 is a valid one.
    memset(in->dup_data.last_seq, 0xff, sizeof(in->dup_data.last_seq));
    memset(in->dup_data.last_sub_frame, 0, sizeof(in->dup_data.last_sub_frame));
    
    in->in_ni.ni_chw = IEEE80211_CHAN_WIDTH_20_NOHT;
    in->in_ni.ni_flags &= ~(IEEE80211_NODE_HT |
                            IEEE80211_NODE_QOS |
                            IEEE80211_NODE_HT_SGI20 |
                            IEEE80211_NODE_HT_SGI40 |
                            IEEE80211_NODE_VHT |
                            IEEE80211_NODE_VHT_SGI80 |
                            IEEE80211_NODE_VHT_SGI160);
    if (ic->ic_opmode == IEEE80211_M_MONITOR) {
        err = iwm_phy_ctxt_update(sc, &sc->sc_phyctxt[0],
                                  ic->ic_ibss_chan, 1, 1, 0);
        if (err)
            return err;
    } else {
        err = iwm_phy_ctxt_update(sc, &sc->sc_phyctxt[0],
                                  in->in_ni.ni_chan, 1, 1, 0);
        if (err)
            return err;
    }
    in->in_phyctxt = &sc->sc_phyctxt[0];
    IEEE80211_ADDR_COPY(in->in_macaddr, in->in_ni.ni_macaddr);
    
    err = iwm_mac_ctxt_cmd(sc, in, IWM_FW_CTXT_ACTION_ADD, 0);
#if defined(ITL_AWDL_NATIVE) && defined(AIRPORT_VTD)
    if (apMacType) {
        /*
         * v5：只问 GO，不再趟 IBSS。
         *
         * 两个此前的错误被修掉：
         *  1) 上一版三类循环在 IBSS 就 break，GO 其实一次都没发出去过；
         *  2) 上一版复用 in 的 in_id/in_color 再 ADD 一个 MAC 上下文，等于给
         *     固件两个 id 相同的上下文——这在 iwlwifi 里是经典的 assert 触发
         *     条件（每个 vif 有独立 mvmvif->id）。这里改用独立的 id=1/color=1
         *     和独立 phy 上下文槽 1。
         */
        apMacType = IWM_FW_MAC_TYPE_GO;
        struct iwm_phy_ctxt *pphy = &sc->sc_phyctxt[1];
        const uint64_t epoch = dmaEpoch;
        const int generation = sc->sc_generation;
        /*
         * v6：不再 MODIFY phy 上下文槽 1——实测那一条 PHY_CONTEXT_CMD 就会让
         * 固件复位（CapBoundCDB=0 走的是 MODIFY 分支）。槽 1 在 init 里已经
         * ADD 过并挂在默认信道上，这里直接引用它，只测 MAC 上下文本身。
         */
        const int phyErr = 0;
        int goErr = -1;
        if (!phyErr) {
            const uint16_t saveId = in->in_id;
            const uint16_t saveColor = in->in_color;
            struct iwm_phy_ctxt *savePhy = in->in_phyctxt;
            in->in_id = 1;
            in->in_color = 1;
            in->in_phyctxt = pphy;
            goErr = iwm_mac_ctxt_cmd(sc, in, IWM_FW_CTXT_ACTION_ADD, 0);
            if (!goErr)
                iwm_mac_ctxt_cmd(sc, in, IWM_FW_CTXT_ACTION_REMOVE, 0);
            in->in_id = saveId;
            in->in_color = saveColor;
            in->in_phyctxt = savePhy;
        }
        const int reset = (dmaEpoch != epoch || generation != sc->sc_generation) ? 1 : 0;
        apMacType = 0;
        XYLog("%s: GO probe phy=%d go=%d reset=%d\n",
              DEVNAME(sc), phyErr, goErr, reset);
        err = iwm_mac_ctxt_cmd(sc, in, IWM_FW_CTXT_ACTION_ADD, 0);
        XYLog("%s: STA mac ctxt rebuild after GO probe: err=%d\n", DEVNAME(sc), err);

        auto *ctl = getController();
        ctl->setProperty("ITLAWDLAPGoPhyErr", (uint32_t)phyErr, 32);
        ctl->setProperty("ITLAWDLAPGoErr", (uint32_t)goErr, 32);
        ctl->setProperty("ITLAWDLAPGoReset", (uint32_t)reset, 32);
        ctl->setProperty("ITLAWDLAPMacRebuildErr", (uint32_t)err, 32);
        ctl->setProperty("ITLAWDLAPMacDone", (uint32_t)1, 32);
    }
#endif
    if (err) {
        XYLog("%s: could not add MAC context (error %d)\n",
              DEVNAME(sc), err);
        return err;
    }
    sc->sc_flags |= IWM_FLAG_MAC_ACTIVE;
    
    err = iwm_binding_cmd(sc, in, IWM_FW_CTXT_ACTION_ADD);
    if (err) {
        XYLog("%s: could not add binding (error %d)\n",
              DEVNAME(sc), err);
        goto rm_mac_ctxt;
    }
    sc->sc_flags |= IWM_FLAG_BINDING_ACTIVE;
    
    err = iwm_add_sta_cmd(sc, in, 0, 0);
    if (err) {
        XYLog("%s: could not add sta (error %d)\n",
              DEVNAME(sc), err);
        goto rm_binding;
    }
    
    iwm_toggle_tx_ant(sc, &sc->sc_tx_ant);
    
    if (ic->ic_opmode == IEEE80211_M_MONITOR)
        return 0;
    
    /*
     * Prevent the FW from wandering off channel during association
     * by "protecting" the session with a time event.
     */
    if (in->in_ni.ni_intval)
        duration = in->in_ni.ni_intval * 2;
    else
        duration = IEEE80211_DUR_TU;
    iwm_protect_session(sc, in, duration, in->in_ni.ni_intval / 2);
    
    rs_drv_alloc_sta(sc, &in->in_ni);
    
    iwl_mvm_rs_rate_init(sc, ic->ic_bss,
                         IEEE80211_IS_CHAN_2GHZ(ic->ic_bss->ni_chan) ? NL80211_BAND_2GHZ : NL80211_BAND_5GHZ,
                         false);
    
    return 0;
    
rm_binding:
    if (generation == sc->sc_generation) {
        iwm_binding_cmd(sc, in, IWM_FW_CTXT_ACTION_REMOVE);
        sc->sc_flags &= ~IWM_FLAG_BINDING_ACTIVE;
    }
rm_mac_ctxt:
    if (generation == sc->sc_generation) {
        iwm_mac_ctxt_cmd(sc, in, IWM_FW_CTXT_ACTION_REMOVE, 0);
        sc->sc_flags &= ~IWM_FLAG_MAC_ACTIVE;
    }
    return err;
}

int ItlIwm::
iwm_deauth(struct iwm_softc *sc)
{
    XYLog("%s\n", __FUNCTION__);
    struct ieee80211com *ic = &sc->sc_ic;
    struct iwm_node *in = (struct iwm_node *)ic->ic_bss;
    int ac, tfd_queue_msk, err, i;
    
    splassert(IPL_NET);
    
    iwm_unprotect_session(sc, in);
    
    if (sc->sc_flags & IWM_FLAG_STA_ACTIVE) {
        err = iwm_rm_sta_cmd(sc, in);
        if (err) {
            XYLog("%s: could not remove STA (error %d)\n",
                  DEVNAME(sc), err);
            return err;
        }
        sc->sc_rx_ba_sessions = 0;
        for (i = 0; i < nitems(sc->sc_tx_ba); i++)
            sc->sc_tx_ba[i].wn = NULL;
        sc->ba_rx.start_tidmask = 0;
        sc->ba_rx.stop_tidmask = 0;
        sc->ba_tx.start_tidmask = 0;
        sc->ba_tx.stop_tidmask = 0;
    }
    
    tfd_queue_msk = 0;
    for (ac = 0; ac < EDCA_NUM_AC; ac++) {
        int qid = ac;
        if (isset(sc->sc_enabled_capa, IWM_UCODE_TLV_CAPA_DQA_SUPPORT))
            qid += IWM_DQA_MIN_MGMT_QUEUE;
        tfd_queue_msk |= htole32(1 << qid);
    }
    
    err = iwm_flush_tx_path(sc, tfd_queue_msk);
    if (err) {
        XYLog("%s: could not flush Tx path (error %d)\n",
              DEVNAME(sc), err);
        return err;
    }
    
    if (sc->sc_flags & IWM_FLAG_BINDING_ACTIVE) {
        err = iwm_binding_cmd(sc, in, IWM_FW_CTXT_ACTION_REMOVE);
        if (err) {
            XYLog("%s: could not remove binding (error %d)\n",
                  DEVNAME(sc), err);
            return err;
        }
        sc->sc_flags &= ~IWM_FLAG_BINDING_ACTIVE;
    }
    
    if (sc->sc_flags & IWM_FLAG_MAC_ACTIVE) {
        err = iwm_mac_ctxt_cmd(sc, in, IWM_FW_CTXT_ACTION_REMOVE, 0);
        if (err) {
            XYLog("%s: could not remove MAC context (error %d)\n",
                  DEVNAME(sc), err);
            return err;
        }
        sc->sc_flags &= ~IWM_FLAG_MAC_ACTIVE;
    }
    
    in->in_ni.ni_chw = IEEE80211_CHAN_WIDTH_20_NOHT;
    in->in_ni.ni_flags &= ~(IEEE80211_NODE_HT |
                            IEEE80211_NODE_QOS |
                            IEEE80211_NODE_HT_SGI20 |
                            IEEE80211_NODE_HT_SGI40 |
                            IEEE80211_NODE_VHT |
                            IEEE80211_NODE_VHT_SGI80 |
                            IEEE80211_NODE_VHT_SGI160);
    /* Move unused PHY context to a default channel. */
    err = iwm_phy_ctxt_update(sc, &sc->sc_phyctxt[0],
                              &ic->ic_channels[1], 1, 1, 0);
    if (err)
        return err;
    rs_drv_free_sta(sc, &in->in_ni);
    
    return 0;
}

int ItlIwm::
iwm_run(struct iwm_softc *sc)
{
    XYLog("%s\n", __FUNCTION__);
    struct ieee80211com *ic = &sc->sc_ic;
    struct iwm_node *in = (struct iwm_node *)ic->ic_bss;
    int err;
    int chains = iwm_mimo_enabled(sc) ? 2 : 1;
    
    splassert(IPL_NET);
    
    if (ic->ic_opmode == IEEE80211_M_MONITOR) {
        /* Add a MAC context and a sniffing STA. */
        err = iwm_auth(sc);
        if (err)
            return err;
    }
    
    if (in->in_ni.ni_chw == IEEE80211_CHAN_WIDTH_80P80) {
        /* Fallback to 20mhz VHT */
        in->in_ni.ni_chw = IEEE80211_CHAN_WIDTH_20;
    }
    
    if (in->in_ni.ni_flags & IEEE80211_NODE_VHT) {
        if (in->in_ni.ni_chw == IEEE80211_CHAN_WIDTH_20) {
            ic->ic_vht_sup_mcs[0] = 0x01FF;        /* MCS 0-8 */
            if (iwm_mimo_enabled(sc))
                ic->ic_vht_sup_mcs[1] = 0x01FF;         /* MCS 0-8 */
        } else {
            ic->ic_vht_sup_mcs[0] = 0x03FF;        /* MCS 0-9 */
            if (iwm_mimo_enabled(sc))
                ic->ic_vht_sup_mcs[1] = 0x03FF;         /* MCS 0-9 */
        }
    }
    
    /* Configure Rx chains for MIMO. */
    if ((ic->ic_opmode == IEEE80211_M_MONITOR ||
         (in->in_ni.ni_flags & IEEE80211_NODE_HT) ||
         (in->in_ni.ni_flags & IEEE80211_NODE_VHT))) {
        err = iwm_phy_ctxt_update(sc, &sc->sc_phyctxt[0], in->in_ni.ni_chan,
                               chains, chains, 0);
        if (err) {
            XYLog("%s: failed to update PHY\n",
                  DEVNAME(sc));
            return err;
        }
    }
    
    /* Update STA again, for HT-related settings such as MIMO. */
     err = iwm_add_sta_cmd(sc, in, 1, 0);
     if (err) {
         XYLog("%s: could not update STA (error %d)\n",
             DEVNAME(sc), err);
         return err;
     }
    
    /* We have now been assigned an associd by the AP. */
    err = iwm_mac_ctxt_cmd(sc, in, IWM_FW_CTXT_ACTION_MODIFY, 1);
    if (err) {
        XYLog("%s: failed to update MAC\n", DEVNAME(sc));
        return err;
    }
    
    err = iwm_sf_config(sc, IWM_SF_FULL_ON);
    if (err) {
        XYLog("%s: could not set sf full on (error %d)\n",
              DEVNAME(sc), err);
        return err;
    }
    
    err = iwm_allow_mcast(sc);
    if (err) {
        XYLog("%s: could not allow mcast (error %d)\n",
              DEVNAME(sc), err);
        return err;
    }
    
    err = iwm_power_update_device(sc);
    if (err) {
        XYLog("%s: could not send power command (error %d)\n",
              DEVNAME(sc), err);
        return err;
    }
#ifdef notyet
    /*
     * Disabled for now. Default beacon filter settings
     * prevent net80211 from getting ERP and HT protection
     * updates from beacons.
     */
    err = iwm_enable_beacon_filter(sc, in);
    if (err) {
        XYLog("%s: could not enable beacon filter\n",
              DEVNAME(sc));
        return err;
    }
#endif
    err = iwm_power_mac_update_mode(sc, in);
    if (err) {
        XYLog("%s: could not update MAC power (error %d)\n",
              DEVNAME(sc), err);
        return err;
    }
    
    if (!isset(sc->sc_enabled_capa, IWM_UCODE_TLV_CAPA_DYNAMIC_QUOTA)) {
        err = iwm_update_quotas(sc, in, 1);
        if (err) {
            XYLog("%s: could not update quotas (error %d)\n",
                  DEVNAME(sc), err);
            return err;
        }
    }
    
    ieee80211_amrr_node_init(&sc->sc_amrr, &in->in_amn);
    
    if (ic->ic_opmode == IEEE80211_M_MONITOR) {
        iwm_led_blink_start(sc);
        return 0;
    }
    
    /* Start at lowest available bit-rate, AMRR will raise. */
    in->in_ni.ni_txrate = 0;
    in->in_ni.ni_txmcs = 0;
    
    iwl_mvm_rs_rate_init(sc, ic->ic_bss,
                         IEEE80211_IS_CHAN_2GHZ(ic->ic_bss->ni_chan) ? NL80211_BAND_2GHZ : NL80211_BAND_5GHZ,
                         true);
    
    timeout_add_msec(&sc->sc_calib_to, 500);
    iwm_led_enable(sc);
    
    iwm_toggle_tx_ant(sc, &sc->sc_mgmt_last_antenna_idx);
    
    return 0;
}

int ItlIwm::
iwm_run_stop(struct iwm_softc *sc)
{
    struct ieee80211com *ic = &sc->sc_ic;
    struct iwm_node *in = (struct iwm_node *)ic->ic_bss;
    int err, i, tid;
    
    splassert(IPL_NET);

#if defined(ITL_AWDL_NATIVE) && defined(AIRPORT_VTD)
    err = iwm_awdl_leave();
    if (err)
        return err;
#endif
    
    /*
     * Stop Tx/Rx BA sessions now. We cannot rely on the BA task
     * for this when moving out of RUN state since it runs in a
     * separate thread.
     * Note that in->in_ni (struct ieee80211_node) already represents
     * our new access point in case we are roaming between APs.
     * This means we cannot rely on struct ieee802111_node to tell
     * us which BA sessions exist.
     */
    for (i = 0; i < nitems(sc->sc_rxba_data); i++) {
        struct iwm_rxba_data *rxba = &sc->sc_rxba_data[i];
        if (rxba->baid == IWM_RX_REORDER_DATA_INVALID_BAID)
            continue;
        iwm_sta_rx_agg(sc, &in->in_ni, rxba->tid, 0, 0, 0, 0);
        iwm_clear_reorder_buffer(sc, rxba);
        if (sc->sc_rx_ba_sessions > 0)
            sc->sc_rx_ba_sessions--;
    }
    for (tid = 0; tid < IWM_MAX_TID_COUNT; tid++) {
        int qid = IWM_FIRST_AGG_TX_QUEUE + tid;
        struct iwm_tx_ring *ring = &sc->txq[qid];
        if ((sc->agg_queue_mask & (1 << qid)) == 0)
            continue;
        err = iwm_sta_tx_agg(sc, &in->in_ni, tid, 0, 0, 0);
        if (err)
            return err;
        iwm_ampdu_txq_advance(sc, ring, -1);
        iwm_clear_oactive(sc, ring);
    }
    ieee80211_ba_del(&in->in_ni);
    sc->ba_tx.start_tidmask = 0;
    sc->ba_tx.stop_tidmask = 0;
    
    if (ic->ic_opmode == IEEE80211_M_MONITOR)
        iwm_led_blink_stop(sc);
    
    err = iwm_sf_config(sc, IWM_SF_INIT_OFF);
    if (err)
        return err;
    
    iwm_disable_beacon_filter(sc);
    
    if (!isset(sc->sc_enabled_capa, IWM_UCODE_TLV_CAPA_DYNAMIC_QUOTA)) {
        err = iwm_update_quotas(sc, in, 0);
        if (err) {
            XYLog("%s: could not update quotas (error %d)\n",
                  DEVNAME(sc), err);
            return err;
        }
    }
    
    /* Mark station as disassociated. */
    err = iwm_mac_ctxt_cmd(sc, in, IWM_FW_CTXT_ACTION_MODIFY, 0);
    if (err) {
        XYLog("%s: failed to update MAC\n", DEVNAME(sc));
        return err;
    }
    
    /* Reset Tx chains in case MIMO was enabled. */
    if ((in->in_ni.ni_flags & IEEE80211_NODE_HT) &&
        iwm_mimo_enabled(sc)) {
        err = iwm_phy_ctxt_update(sc, &sc->sc_phyctxt[0], in->in_ni.ni_chan, 1, 1, 0);
        if (err) {
            XYLog("%s: failed to update PHY\n", DEVNAME(sc));
            return err;
        }
    }
    
    return 0;
}

struct ieee80211_node *ItlIwm::
iwm_node_alloc(struct ieee80211com *ic)
{
    return (struct ieee80211_node *)malloc(sizeof (struct iwm_node), M_DEVBUF, M_NOWAIT | M_ZERO);
}

int ItlIwm::
iwm_set_key_v1(struct ieee80211com *ic, struct ieee80211_node *ni,
    struct ieee80211_key *k)
{
   struct iwm_softc *sc = (struct iwm_softc *)ic->ic_softc;
   struct iwm_add_sta_key_cmd_v1 cmd;

   memset(&cmd, 0, sizeof(cmd));

   cmd.common.key_flags = htole16(IWM_STA_KEY_FLG_CCM |
       IWM_STA_KEY_FLG_WEP_KEY_MAP |
       ((k->k_id << IWM_STA_KEY_FLG_KEYID_POS) &
       IWM_STA_KEY_FLG_KEYID_MSK));
   if (k->k_flags & IEEE80211_KEY_GROUP)
       cmd.common.key_flags |= htole16(IWM_STA_KEY_MULTICAST);

   memcpy(cmd.common.key, k->k_key, MIN(sizeof(cmd.common.key), k->k_len));
   cmd.common.key_offset = 0;
   cmd.common.sta_id = IWM_STATION_ID;

   return iwm_send_cmd_pdu(sc, IWM_ADD_STA_KEY, IWM_CMD_ASYNC,
       sizeof(cmd), &cmd);
}

int ItlIwm::
iwm_set_key(struct ieee80211com *ic, struct ieee80211_node *ni,
    struct ieee80211_key *k)
{
    struct iwm_softc *sc = (struct iwm_softc *)ic->ic_softc;
    struct iwm_add_sta_key_cmd cmd;
    ItlIwm *that = container_of(sc, ItlIwm, com);
    
    if ((k->k_flags & IEEE80211_KEY_GROUP) ||
        k->k_cipher != IEEE80211_CIPHER_CCMP)  {
        /* Fallback to software crypto for other ciphers. */
        return (ieee80211_set_key(ic, ni, k));
    }
    
    if (!isset(sc->sc_ucode_api, IWM_UCODE_TLV_API_TKIP_MIC_KEYS))
        return that->iwm_set_key_v1(ic, ni, k);
    
    memset(&cmd, 0, sizeof(cmd));
    
    cmd.common.key_flags = htole16(IWM_STA_KEY_FLG_CCM |
                                   IWM_STA_KEY_FLG_WEP_KEY_MAP |
                                   ((k->k_id << IWM_STA_KEY_FLG_KEYID_POS) &
                                    IWM_STA_KEY_FLG_KEYID_MSK));
    if (k->k_flags & IEEE80211_KEY_GROUP)
        cmd.common.key_flags |= htole16(IWM_STA_KEY_MULTICAST);
    
    memcpy(cmd.common.key, k->k_key, MIN(sizeof(cmd.common.key), k->k_len));
    cmd.common.key_offset = 0;
    cmd.common.sta_id = IWM_STATION_ID;
    
    cmd.transmit_seq_cnt = htole64(k->k_tsc);
    
    return that->iwm_send_cmd_pdu(sc, IWM_ADD_STA_KEY, IWM_CMD_ASYNC,
                                  sizeof(cmd), &cmd);
}

void ItlIwm::
iwm_delete_key_v1(struct ieee80211com *ic, struct ieee80211_node *ni,
    struct ieee80211_key *k)
{
   struct iwm_softc *sc = (struct iwm_softc *)ic->ic_softc;
   struct iwm_add_sta_key_cmd_v1 cmd;

   memset(&cmd, 0, sizeof(cmd));

   cmd.common.key_flags = htole16(IWM_STA_KEY_NOT_VALID |
       IWM_STA_KEY_FLG_NO_ENC | IWM_STA_KEY_FLG_WEP_KEY_MAP |
       ((k->k_id << IWM_STA_KEY_FLG_KEYID_POS) &
       IWM_STA_KEY_FLG_KEYID_MSK));
   memcpy(cmd.common.key, k->k_key, MIN(sizeof(cmd.common.key), k->k_len));
   cmd.common.key_offset = 0;
   cmd.common.sta_id = IWM_STATION_ID;

   iwm_send_cmd_pdu(sc, IWM_ADD_STA_KEY, IWM_CMD_ASYNC, sizeof(cmd), &cmd);
}

void ItlIwm::
iwm_delete_key(struct ieee80211com *ic, struct ieee80211_node *ni,
    struct ieee80211_key *k)
{
    struct iwm_softc *sc = (struct iwm_softc *)ic->ic_softc;
    struct iwm_add_sta_key_cmd cmd;
    ItlIwm *that = container_of(sc, ItlIwm, com);
    
    if ((k->k_flags & IEEE80211_KEY_GROUP) ||
        (k->k_cipher != IEEE80211_CIPHER_CCMP)) {
        /* Fallback to software crypto for other ciphers. */
        ieee80211_delete_key(ic, ni, k);
        return;
    }
    
    if ((sc->sc_flags & IWM_FLAG_STA_ACTIVE) == 0)
        return;
    
    if (!isset(sc->sc_ucode_api, IWM_UCODE_TLV_API_TKIP_MIC_KEYS))
        return that->iwm_delete_key_v1(ic, ni, k);
    
    memset(&cmd, 0, sizeof(cmd));
    
    cmd.common.key_flags = htole16(IWM_STA_KEY_NOT_VALID |
                                   IWM_STA_KEY_FLG_NO_ENC | IWM_STA_KEY_FLG_WEP_KEY_MAP |
                                   ((k->k_id << IWM_STA_KEY_FLG_KEYID_POS) &
                                    IWM_STA_KEY_FLG_KEYID_MSK));
    memcpy(cmd.common.key, k->k_key, MIN(sizeof(cmd.common.key), k->k_len));
    cmd.common.key_offset = 0;
    cmd.common.sta_id = IWM_STATION_ID;
    
    that->iwm_send_cmd_pdu(sc, IWM_ADD_STA_KEY, IWM_CMD_ASYNC, sizeof(cmd), &cmd);
}

void ItlIwm::
iwm_calib_timeout(void *arg)
{
    struct iwm_softc *sc = (struct iwm_softc *)arg;
    ItlIwm *that = container_of(sc, ItlIwm, com);
    struct ieee80211com *ic = &sc->sc_ic;
    struct iwm_node *in = (struct iwm_node *)ic->ic_bss;
    struct ieee80211_node *ni = &in->in_ni;
    int s;
    
    s = splnet();
    if ((ic->ic_fixed_rate == -1 || ic->ic_fixed_mcs == -1) &&
        (ni->ni_flags & IEEE80211_NODE_HT) == 0 &&
        ic->ic_opmode == IEEE80211_M_STA && ic->ic_bss) {
        int old_txrate = ni->ni_txrate;
        ieee80211_amrr_choose(&sc->sc_amrr, &in->in_ni, &in->in_amn);
        /*
         * If AMRR has chosen a new TX rate we must update
         * the firwmare's LQ rate table.
         * ni_txrate may change again before the task runs so
         * cache the chosen rate in the iwm_node structure.
         */
        if (ni->ni_txrate != old_txrate) {
            XYLog("iwm_calib_timeout in->ni_txrate=%d\n", in->in_ni.ni_txrate);
            iwl_mvm_send_lq_cmd(sc, &sc->lq_sta.rs_drv.lq);
        }
    }
    
    splx(s);
    
    timeout_add_msec(&sc->sc_calib_to, 500);
}

/* Allow multicast from our BSSID. */
int ItlIwm::
iwm_allow_mcast(struct iwm_softc *sc)
{
    struct ieee80211com *ic = &sc->sc_ic;
    struct iwm_node *in = (struct iwm_node *)ic->ic_bss;
    struct iwm_mcast_filter_cmd *cmd;
    size_t size;
    int err;
    
    size = roundup(sizeof(*cmd), 4);
    cmd = (struct iwm_mcast_filter_cmd*)malloc(size, M_DEVBUF, M_NOWAIT | M_ZERO);
    if (cmd == NULL)
        return ENOMEM;
    cmd->filter_own = 1;
    cmd->port_id = 0;
    cmd->count = 0;
    cmd->pass_all = 1;
    IEEE80211_ADDR_COPY(cmd->bssid, in->in_macaddr);
    
    err = iwm_send_cmd_pdu(sc, IWM_MCAST_FILTER_CMD,
                           0, size, cmd);
    ::free(cmd);
    return err;
}

/*
 * This function is called by upper layer when an ADDBA request is received
 * from another STA and before the ADDBA response is sent.
 */
int ItlIwm::
iwm_ampdu_rx_start(struct ieee80211com *ic, struct ieee80211_node *ni,
                   uint8_t tid)
{
    struct iwm_softc *sc = (struct iwm_softc *)IC2IFP(ic)->if_softc;
    ItlIwm *that = container_of(sc, ItlIwm, com);
    
    if (sc->sc_rx_ba_sessions >= IWM_MAX_RX_BA_SESSIONS ||
        tid > IWM_MAX_TID_COUNT)
        return ENOSPC;
    
    if (ic->ic_state != IEEE80211_S_RUN)
        return ENOSPC;

    if (sc->ba_rx.start_tidmask & (1 << tid))
        return EBUSY;
    
    sc->ba_rx.start_tidmask |= (1 << tid);
    that->iwm_add_task(sc, systq, &sc->ba_task);
    
    return EBUSY;
}

/*
 * This function is called by upper layer on teardown of an HT-immediate
 * Block Ack agreement (eg. upon receipt of a DELBA frame).
 */
void ItlIwm::
iwm_ampdu_rx_stop(struct ieee80211com *ic, struct ieee80211_node *ni,
                  uint8_t tid)
{
    struct iwm_softc *sc = (struct iwm_softc *)IC2IFP(ic)->if_softc;
    ItlIwm *that = container_of(sc, ItlIwm, com);
    
    if (tid > IWM_MAX_TID_COUNT || sc->ba_rx.stop_tidmask & (1 << tid))
        return;
    
    if (ic->ic_state != IEEE80211_S_RUN)
        return;

    sc->ba_rx.stop_tidmask |= (1 << tid);
    that->iwm_add_task(sc, systq, &sc->ba_task);
}

int ItlIwm::
iwm_ampdu_tx_start(struct ieee80211com *ic, struct ieee80211_node *ni, uint8_t tid)
{
    struct ieee80211_tx_ba *ba = &ni->ni_tx_ba[tid];
    struct iwm_softc *sc = (struct iwm_softc *)ic->ic_softc;
    ItlIwm *that = container_of(sc, ItlIwm, com);
    
    /* We only implement Tx aggregation with DQA-capable firmware. */
    if (!isset(sc->sc_enabled_capa, IWM_UCODE_TLV_CAPA_DQA_SUPPORT))
        return ENOTSUP;
    
    /* Ensure we can map this TID to an aggregation queue. */
    if (tid >= IWM_MAX_TID_COUNT)
        return EINVAL;
    
    /* We only support a fixed Tx aggregation window size, for now. */
    if (ba->ba_winsize != IWM_FRAME_LIMIT)
        return ENOTSUP;
    
    /* Is firmware already using Tx aggregation on this queue? */
    if (sc->sc_tx_ba[tid].wn != NULL)
        return ENOSPC;
    
    /* Are we already processing an ADDBA request? */
    if (sc->ba_tx.start_tidmask & (1 << tid))
        return EBUSY;
    
    sc->ba_tx.start_tidmask |= (1 << tid);
    that->iwm_add_task(sc, systq, &sc->ba_task);
    return EBUSY;
}

void ItlIwm::
iwm_ampdu_tx_stop(struct ieee80211com *ic, struct ieee80211_node *ni, uint8_t tid)
{
    struct iwm_softc *sc = (struct iwm_softc *)ic->ic_softc;
    ItlIwm *that = container_of(sc, ItlIwm, com);

    XYLog("%s\n", __FUNCTION__);

    if (tid > IWM_MAX_TID_COUNT || sc->ba_tx.stop_tidmask & (1 << tid))
        return;
    
    /* Is firmware currently using Tx aggregation on this queue? */
    if (sc->sc_tx_ba[tid].wn == NULL)
        return;
    
    sc->ba_tx.stop_tidmask |= (1 << tid);
    that->iwm_add_task(sc, systq, &sc->ba_task);
}

void ItlIwm::
iwm_update_chw(struct ieee80211com *ic)
{
    XYLog("%s\n", __FUNCTION__);
    struct iwm_softc *sc = (struct iwm_softc *)ic->ic_softc;
    ItlIwm *that = container_of(sc, ItlIwm, com);
    
    if (ic->ic_state == IEEE80211_S_RUN && (sc->sc_flags & IWM_FLAG_STA_ACTIVE))
        that->iwm_add_task(sc, systq, &sc->chan_ctxt_task);
}

/*
 * This function is called by upper layer when HT protection settings in
 * beacons have changed.
 */
void ItlIwm::
iwm_updateprot(struct ieee80211com *ic)
{
    XYLog("%s\n", __FUNCTION__);
    struct iwm_softc *sc = (struct iwm_softc *)ic->ic_softc;
    ItlIwm *that = container_of(sc, ItlIwm, com);
    
    if (ic->ic_state == IEEE80211_S_RUN && (sc->sc_flags & IWM_FLAG_STA_ACTIVE))
        that->iwm_add_task(sc, systq, &sc->mac_ctxt_task);
}

void ItlIwm::
iwm_updateslot(struct ieee80211com *ic)
{
    XYLog("%s\n", __FUNCTION__);
    struct iwm_softc *sc = (struct iwm_softc *)ic->ic_softc;
    ItlIwm *that = container_of(sc, ItlIwm, com);
    
    if (ic->ic_state == IEEE80211_S_RUN && (sc->sc_flags & IWM_FLAG_STA_ACTIVE))
        that->iwm_add_task(sc, systq, &sc->mac_ctxt_task);
}

void ItlIwm::
iwm_updateedca(struct ieee80211com *ic)
{
    XYLog("%s\n", __FUNCTION__);
    struct iwm_softc *sc = (struct iwm_softc *)ic->ic_softc;
    ItlIwm *that = container_of(sc, ItlIwm, com);
    
    if (ic->ic_state == IEEE80211_S_RUN && (sc->sc_flags & IWM_FLAG_STA_ACTIVE))
        that->iwm_add_task(sc, systq, &sc->mac_ctxt_task);
}

void ItlIwm::
iwm_updatedtim(struct ieee80211com *ic)
{
    XYLog("%s\n", __FUNCTION__);
    struct iwm_softc *sc = (struct iwm_softc *)ic->ic_softc;
    ItlIwm *that = container_of(sc, ItlIwm, com);
    
    if (ic->ic_state == IEEE80211_S_RUN && (sc->sc_flags & IWM_FLAG_STA_ACTIVE))
        that->iwm_add_task(sc, systq, &sc->mac_ctxt_task);
}

int ItlIwm::iwm_media_change(struct _ifnet *ifp)
{
    XYLog("%s\n", __FUNCTION__);
    struct iwm_softc *sc = (struct iwm_softc*)ifp->if_softc;
    struct ieee80211com *ic = &sc->sc_ic;
    struct ieee80211_node *ni = ic->ic_bss;
    uint8_t rate, ridx;
    int err;
    
    err = ieee80211_media_change(ifp);
    if (err != ENETRESET)
        return err;
    
    if (ic->ic_fixed_mcs != -1) {
        if (ni->ni_flags & IEEE80211_NODE_VHT)
            sc->sc_fixed_ridx = iwm_mcs2ridx[ic->ic_fixed_mcs];
        else if (ni->ni_flags & IEEE80211_NODE_HT)
            sc->sc_fixed_ridx = iwm_mcs2ridx[ic->ic_fixed_mcs % 8];
    } else if (ic->ic_fixed_rate != -1) {
        rate = ic->ic_sup_rates[ic->ic_curmode].
        rs_rates[ic->ic_fixed_rate] & IEEE80211_RATE_VAL;
        /* Map 802.11 rate to HW rate index. */
        for (ridx = 0; ridx <= ieee80211_std_rateset_11g.rs_nrates; ridx++)
            if (ieee80211_std_rateset_11g.rs_rates[ridx] == rate)
                break;
        sc->sc_fixed_ridx = ridx;
    }
    
    if ((ifp->if_flags & (IFF_UP | IFF_RUNNING)) ==
        (IFF_UP | IFF_RUNNING)) {
        iwm_stop(ifp);
        err = iwm_init(ifp);
    }
    return err;
}

void ItlIwm::
iwm_newstate_task(void *psc)
{
    struct iwm_softc *sc = (struct iwm_softc *)psc;
    ItlIwm *that = container_of(sc, ItlIwm, com);
    struct ieee80211com *ic = &sc->sc_ic;
    enum ieee80211_state nstate = sc->ns_nstate;
    enum ieee80211_state ostate = ic->ic_state;
    int arg = sc->ns_arg;
    int err = 0, s = splnet();
    
    if (sc->sc_flags & IWM_FLAG_SHUTDOWN) {
        /* iwm_stop() is waiting for us. */
        //            refcnt_rele_wake(&sc->task_refs);
        splx(s);
        return;
    }
    
    if (ostate == IEEE80211_S_SCAN) {
        if (nstate == ostate) {
            if (sc->sc_flags & IWM_FLAG_SCANNING) {
                bool stale = false;
#if defined(ITL_AWDL_NATIVE) && defined(AIRPORT_VTD)
                // -itlawdlunassoc: a lost scan-complete notification leaves
                // IWM_FLAG_SCANNING set forever, so every later WCL scan/join
                // times out and Wi-Fi stops reconnecting. The AWDL tick clears it
                // too, but the tick is silent while IWM_FLAG_SHUTDOWN is set, so
                // recover here as well once the scan has run for 8 s.
                if (that->awdlStandaloneEnabled && that->awdlScanHeldUS &&
                    !that->iwm_awdl_associated_channel()) {
                    uint64_t abs = 0, ns = 0;
                    clock_get_uptime(&abs);
                    absolutetime_to_nanoseconds(abs, &ns);
                    const uint64_t now = ns / 1000;
                    if (now - that->awdlScanHeldUS > 8000000ULL) {
                        sc->sc_flags &= ~(IWM_FLAG_SCANNING | IWM_FLAG_BGSCAN);
                        that->awdlScanHeldUS = 0;
                        ic->ic_wcl_scan_in_progress = false;
                        ++that->awdlStaleScanClears;
                        stale = true;
                    }
                }
#endif
                if (!stale) {
                    //                    refcnt_rele_wake(&sc->task_refs);
                    splx(s);
                    return;
                }
            }
#if defined(ITL_AWDL_NATIVE) && defined(AIRPORT_VTD)
            // -itlawdlunassoc: the real firmware scan needs phyctxt[0] to itself.
            // Tear the standalone listener down first, as iwx's teardownUnassoc
            // does, so the scan's results come back to WCL instead of colliding
            // with the listener context (and are not answered with an empty
            // synthetic ScanDone). iwm_awdl_tick() rebuilds the listener after the
            // scan when no network got joined; it also stays off while a WCL
            // scan or join request is pending.
            if (that->awdlStandaloneEnabled && that->awdlStandaloneBound &&
                !that->iwm_awdl_associated_channel()) {
                const int rm = that->iwm_awdl_remove();
                if (rm) {
                    XYLog("%s: could not tear down standalone AWDL before scan: %d\n",
                          DEVNAME(sc), rm);
                    splx(s);
                    return;
                }
                that->awdlReadyAt = 0;
                that->iwm_awdl_arm(1);
            }
#endif
            /* Firmware is no longer scanning. Do another scan. */
            goto next_scan;
        } else
            that->iwm_led_blink_stop(sc);
    }
    
    if (nstate <= ostate) {
        switch (ostate) {
            case IEEE80211_S_RUN:
                err = that->iwm_run_stop(sc);
                if (err)
                    goto out;
                /* FALLTHROUGH */
            case IEEE80211_S_ASSOC:
            case IEEE80211_S_AUTH:
                if (nstate <= IEEE80211_S_AUTH) {
                    err = that->iwm_deauth(sc);
                    if (err)
                        goto out;
                }
                /* FALLTHROUGH */
            case IEEE80211_S_SCAN:
            case IEEE80211_S_INIT:
                break;
        }
        
        /* Die now if iwm_stop() was called while we were sleeping. */
        if (sc->sc_flags & IWM_FLAG_SHUTDOWN) {
            //                refcnt_rele_wake(&sc->task_refs);
            splx(s);
            return;
        }
    }
    
    switch (nstate) {
        case IEEE80211_S_INIT:
            break;
            
        case IEEE80211_S_SCAN:
        next_scan:
            err = that->iwm_scan(sc);
            if (err)
                break;
#if defined(ITL_AWDL_NATIVE) && defined(AIRPORT_VTD)
            // -itlawdlunassoc: an unassociated interface lives in this SCAN loop and
            // the scan path returns early (before the out: block below), so the
            // AWDL timer would otherwise never be re-armed after iwm_init_hw's
            // stop_device reset cancelled the attach-time arm.
            if (that->awdlStandaloneEnabled)
                that->iwm_awdl_arm(250);
#endif
            //            refcnt_rele_wake(&sc->task_refs);
            splx(s);
            return;
            
        case IEEE80211_S_AUTH:
#if defined(ITL_AWDL_NATIVE) && defined(AIRPORT_VTD)
            // -itlawdlunassoc: while unassociated the standalone listener owns
            // phyctxt[0] (listener-only MAC + binding). iwm_auth() switches that
            // same PHY context to the AP channel and adds the station MAC; if the
            // listener is still bound here, the two MAC contexts fight over the
            // PHY and the auth/assoc exchange can miss frames until airportd's
            // 10 s join timeout aborts it. Tear the listener down first so the
            // join starts from a clean PHY.
            if (that->awdlStandaloneEnabled && that->awdlStandaloneBound) {
                const int rm = that->iwm_awdl_remove();
                if (rm && rm != EBUSY)
                    XYLog("%s: standalone teardown before auth: %d\n", DEVNAME(sc), rm);
            }
#endif
            err = that->iwm_auth(sc);
            break;
            
        case IEEE80211_S_ASSOC:
            break;
            
        case IEEE80211_S_RUN:
            err = that->iwm_run(sc);
            break;
    }
    
out:
    if ((sc->sc_flags & IWM_FLAG_SHUTDOWN) == 0) {
        if (err)
            task_add(systq, &sc->init_task);
        else {
            sc->sc_newstate(ic, nstate, arg);
#if defined(ITL_AWDL_NATIVE) && defined(AIRPORT_VTD)
            if (nstate == IEEE80211_S_RUN)
                that->iwm_awdl_arm(250);
            else if (that->awdlStandaloneEnabled && nstate <= IEEE80211_S_SCAN)
                // -itlawdlunassoc: keep the standalone listener ticking while the
                // interface is up without a joined network (SCAN/INIT).
                that->iwm_awdl_arm(250);
#endif
        }
    }
    //        refcnt_rele_wake(&sc->task_refs);
    splx(s);
}

int ItlIwm::
iwm_newstate(struct ieee80211com *ic, enum ieee80211_state nstate, int arg)
{
    XYLog("%s\n", __FUNCTION__);
    struct _ifnet *ifp = IC2IFP(ic);
    struct iwm_softc *sc = (struct iwm_softc*)ifp->if_softc;
    ItlIwm *that = container_of(sc, ItlIwm, com);
    struct ieee80211_node *ni = ic->ic_bss;
    
    /*
     * Prevent attemps to transition towards the same state, unless
     * we are scanning in which case a SCAN -> SCAN transition
     * triggers another scan iteration. And AUTH -> AUTH is needed
     * to support band-steering.
     */
    if (sc->ns_nstate == nstate && nstate != IEEE80211_S_SCAN &&
        nstate != IEEE80211_S_AUTH)
        return 0;
    
    if (ic->ic_state == IEEE80211_S_RUN) {
        if (nstate == IEEE80211_S_SCAN) {
             /*
              * During RUN->SCAN we don't call sc_newstate() so
              * we must stop A-MPDU Tx ourselves in this case.
              */
             ieee80211_stop_ampdu_tx(ic, ni, -1);
             ieee80211_ba_del(ni);
         }
        timeout_del(&sc->sc_calib_to);
        that->iwm_del_task(sc, systq, &sc->ba_task);
        that->iwm_del_task(sc, systq, &sc->mac_ctxt_task);
        that->iwm_del_task(sc, systq, &sc->chan_ctxt_task);
    }
    
    sc->ns_nstate = nstate;
    sc->ns_arg = arg;
    
    that->iwm_add_task(sc, sc->sc_nswq, &sc->newstate_task);
    
    return 0;
}

// The watchdog queues this for a scan that has run too long, and again when the next one is due (ScanWatch.hpp).
// It runs on the queue that starts the scans.
void ItlIwm::
iwm_scan_task(void *arg)
{
    struct iwm_softc *sc = (struct iwm_softc *)arg;
    ItlIwm *that = container_of(sc, ItlIwm, com);
    struct ieee80211com *ic = &sc->sc_ic;
    auto &watch = sc->sc_scan_watch;
    const int generation = sc->sc_generation;
    int err, s = splnet();

    if (sc->sc_flags & IWM_FLAG_SHUTDOWN) {
        splx(s);
        return;
    }
    if ((sc->sc_flags & (IWM_FLAG_SCANNING | IWM_FLAG_BGSCAN)) == 0) {
        if (watch.startDue && ic->ic_state == IEEE80211_S_SCAN && sc->ns_nstate == IEEE80211_S_SCAN)
            ic->ic_newstate(ic, IEEE80211_S_SCAN, -1);
        else
            watch.startDue = false;
        splx(s);
        return;
    }
    // It may have ended just now, and the next one is running.
    if (!watch.stuck()) {
        splx(s);
        return;
    }
    const bool background = (sc->sc_flags & IWM_FLAG_SCANNING) == 0;
    XYLog("%s: %s scan never ended, stopping it\n", DEVNAME(sc), background ? "background" : "foreground");
    err = that->iwm_scan_abort(sc);
    if (generation != sc->sc_generation || (sc->sc_flags & IWM_FLAG_SHUTDOWN)) {
        splx(s);
        return;
    }
    if (err == EBUSY && !isset(sc->sc_enabled_capa, IWM_UCODE_TLV_CAPA_UMAC_SCAN)) {
        // Older firmware's answer when it has no scan to stop.
        sc->sc_flags &= ~(IWM_FLAG_SCANNING | IWM_FLAG_BGSCAN);
        err = 0;
    }
    // While associated macOS asks for the next scan itself, and is refused as long as this flag is set.
    if (background)
        ic->ic_flags &= ~(IEEE80211_F_BGSCAN | IEEE80211_F_DISABLE_BG_AUTO_CONNECT);
    watch.stop(background, err != 0);
    that->iwm_scan_publish(sc);
    if (err)
        task_add(systq, &sc->init_task);
    splx(s);
}

void ItlIwm::
iwm_scan_publish(struct iwm_softc *sc)
{
    const auto &watch = sc->sc_scan_watch;
    char text[96];
    snprintf(text, sizeof(text), "stopped=%u background=%u errors=%u restarted=%u finished=%u",
             watch.stopped, watch.background, watch.errors, watch.restarted, watch.finished);
    getController()->setProperty("ItlwmScanStuck", text);
}

void ItlIwm::
iwm_endscan(struct iwm_softc *sc)
{
    struct ieee80211_node *ni, *nextbs;
    struct ieee80211com *ic = &sc->sc_ic;
    
//    ni = RB_MIN(ieee80211_tree, &ic->ic_tree);
//    for (; ni != NULL; ni = nextbs) {
//        nextbs = RB_NEXT(ieee80211_tree, &ic->ic_tree, ni);
//        XYLog("%s scan_result ssid=%s, bssid=%s, ni_rsnciphers=%d, ni_rsncipher=%d, ni_rsngroupmgmtcipher=%d, ni_rsngroupcipher=%d, ni_rssi=%d,  ni_capinfo=%d, ni_intval=%d, ni_rsnakms=%d, ni_supported_rsnakms=%d, ni_rsnprotos=%d, ni_supported_rsnprotos=%d, ni_rstamp=%d\n", __FUNCTION__, ni->ni_essid, ether_sprintf(ni->ni_bssid), ni->ni_rsnciphers, ni->ni_rsncipher, ni->ni_rsngroupmgmtcipher, ni->ni_rsngroupcipher, ni->ni_rssi, ni->ni_capinfo, ni->ni_intval, ni->ni_rsnakms, ni->ni_supported_rsnakms, ni->ni_rsnprotos, ni->ni_supported_rsnprotos, ni->ni_rstamp);
//    }
    
    if ((sc->sc_flags & (IWM_FLAG_SCANNING | IWM_FLAG_BGSCAN)) == 0)
        return;
    
    sc->sc_flags &= ~(IWM_FLAG_SCANNING | IWM_FLAG_BGSCAN);
    ic->ic_wcl_scan_in_progress = false;
    if (sc->sc_scan_watch.end())
        iwm_scan_publish(sc);
#if defined(ITL_AWDL_NATIVE) && defined(AIRPORT_VTD)
    awdlScanHeldUS = 0;
#endif
    ieee80211_end_scan(&ic->ic_if);
}

/*
 * Aging and idle timeouts for the different possible scenarios
 * in default configuration
 */
static const uint32_t
iwm_sf_full_timeout_def[IWM_SF_NUM_SCENARIO][IWM_SF_NUM_TIMEOUT_TYPES] = {
    {
        htole32(IWM_SF_SINGLE_UNICAST_AGING_TIMER_DEF),
        htole32(IWM_SF_SINGLE_UNICAST_IDLE_TIMER_DEF)
    },
    {
        htole32(IWM_SF_AGG_UNICAST_AGING_TIMER_DEF),
        htole32(IWM_SF_AGG_UNICAST_IDLE_TIMER_DEF)
    },
    {
        htole32(IWM_SF_MCAST_AGING_TIMER_DEF),
        htole32(IWM_SF_MCAST_IDLE_TIMER_DEF)
    },
    {
        htole32(IWM_SF_BA_AGING_TIMER_DEF),
        htole32(IWM_SF_BA_IDLE_TIMER_DEF)
    },
    {
        htole32(IWM_SF_TX_RE_AGING_TIMER_DEF),
        htole32(IWM_SF_TX_RE_IDLE_TIMER_DEF)
    },
};

/*
 * Aging and idle timeouts for the different possible scenarios
 * in single BSS MAC configuration.
 */
static const uint32_t
iwm_sf_full_timeout[IWM_SF_NUM_SCENARIO][IWM_SF_NUM_TIMEOUT_TYPES] = {
    {
        htole32(IWM_SF_SINGLE_UNICAST_AGING_TIMER),
        htole32(IWM_SF_SINGLE_UNICAST_IDLE_TIMER)
    },
    {
        htole32(IWM_SF_AGG_UNICAST_AGING_TIMER),
        htole32(IWM_SF_AGG_UNICAST_IDLE_TIMER)
    },
    {
        htole32(IWM_SF_MCAST_AGING_TIMER),
        htole32(IWM_SF_MCAST_IDLE_TIMER)
    },
    {
        htole32(IWM_SF_BA_AGING_TIMER),
        htole32(IWM_SF_BA_IDLE_TIMER)
    },
    {
        htole32(IWM_SF_TX_RE_AGING_TIMER),
        htole32(IWM_SF_TX_RE_IDLE_TIMER)
    },
};

void ItlIwm::
iwm_fill_sf_command(struct iwm_softc *sc, struct iwm_sf_cfg_cmd *sf_cmd,
                    struct ieee80211_node *ni)
{
    int i, j, watermark;
    
    sf_cmd->watermark[IWM_SF_LONG_DELAY_ON] = htole32(IWM_SF_W_MARK_SCAN);
    
    /*
     * If we are in association flow - check antenna configuration
     * capabilities of the AP station, and choose the watermark accordingly.
     */
    if (ni) {
        if (ni->ni_flags & IEEE80211_NODE_HT) {
            if (ni->ni_rxmcs[1] != 0)
                watermark = IWM_SF_W_MARK_MIMO2;
            else
                watermark = IWM_SF_W_MARK_SISO;
        } else {
            watermark = IWM_SF_W_MARK_LEGACY;
        }
        /* default watermark value for unassociated mode. */
    } else {
        watermark = IWM_SF_W_MARK_MIMO2;
    }
    sf_cmd->watermark[IWM_SF_FULL_ON] = htole32(watermark);
    
    for (i = 0; i < IWM_SF_NUM_SCENARIO; i++) {
        for (j = 0; j < IWM_SF_NUM_TIMEOUT_TYPES; j++) {
            sf_cmd->long_delay_timeouts[i][j] =
            htole32(IWM_SF_LONG_DELAY_AGING_TIMER);
        }
    }
    
    if (ni) {
        memcpy(sf_cmd->full_on_timeouts, iwm_sf_full_timeout,
               sizeof(iwm_sf_full_timeout));
    } else {
        memcpy(sf_cmd->full_on_timeouts, iwm_sf_full_timeout_def,
               sizeof(iwm_sf_full_timeout_def));
    }
    
}

int ItlIwm::
iwm_sf_config(struct iwm_softc *sc, int new_state)
{
    XYLog("%s\n", __FUNCTION__);
    struct ieee80211com *ic = &sc->sc_ic;
    struct iwm_sf_cfg_cmd sf_cmd = {
        .state = htole32(new_state),
    };
    int err = 0;
    
#if 0    /* only used for models with sdio interface, in iwlwifi */
    if (sc->sc_device_family == IWM_DEVICE_FAMILY_8000)
        sf_cmd.state |= htole32(IWM_SF_CFG_DUMMY_NOTIF_OFF);
#endif
    
    switch (new_state) {
        case IWM_SF_UNINIT:
        case IWM_SF_INIT_OFF:
            iwm_fill_sf_command(sc, &sf_cmd, NULL);
            break;
        case IWM_SF_FULL_ON:
            iwm_fill_sf_command(sc, &sf_cmd, ic->ic_bss);
            break;
        default:
            return EINVAL;
    }
    
    err = iwm_send_cmd_pdu(sc, IWM_REPLY_SF_CFG_CMD, IWM_CMD_ASYNC,
                           sizeof(sf_cmd), &sf_cmd);
    return err;
}

int ItlIwm::
iwm_init_hw(struct iwm_softc *sc)
{
    XYLog("%s\n", __FUNCTION__);
    struct ieee80211com *ic = &sc->sc_ic;
    int err, i, ac, qid;
    
    err = iwm_preinit(sc);
    if (err)
        return err;
    
    err = iwm_start_hw(sc);
    if (err) {
        XYLog("%s: could not initialize hardware\n", DEVNAME(sc));
        return err;
    }
    
    err = iwm_run_init_mvm_ucode(sc, 0);
    if (err)
        return err;
    
    /* Should stop and start HW since INIT image just loaded. */
    iwm_stop_device(sc);
    err = iwm_start_hw(sc);
    if (err) {
        XYLog("%s: could not initialize hardware\n", DEVNAME(sc));
        return err;
    }
    
    /* Restart, this time with the regular firmware */
    err = iwm_load_ucode_wait_alive(sc, IWM_UCODE_TYPE_REGULAR);
    if (err) {
        XYLog("%s: could not load firmware\n", DEVNAME(sc));
        goto err;
    }
    
    if (!iwm_nic_lock(sc))
        return EBUSY;
    
    err = iwm_send_tx_ant_cfg(sc, iwm_fw_valid_tx_ant(sc));
    if (err) {
        XYLog("%s: could not init tx ant config (error %d)\n",
              DEVNAME(sc), err);
        goto err;
    }
    
    err = iwm_send_phy_db_data(sc);
    if (err) {
        XYLog("%s: could not init phy db (error %d)\n",
              DEVNAME(sc), err);
        goto err;
    }
    
    err = iwm_send_phy_cfg_cmd(sc);
    if (err) {
        XYLog("%s: could not send phy config (error %d)\n",
              DEVNAME(sc), err);
        goto err;
    }
    
    err = iwm_send_bt_init_conf(sc);
    if (err) {
        XYLog("%s: could not init bt coex (error %d)\n",
              DEVNAME(sc), err);
        return err;
    }
    
    if (isset(sc->sc_enabled_capa,
              IWM_UCODE_TLV_CAPA_SOC_LATENCY_SUPPORT)) {
        err = iwm_send_soc_conf(sc);
        if (err)
            return err;
    }
    
    if (isset(sc->sc_enabled_capa, IWM_UCODE_TLV_CAPA_DQA_SUPPORT)) {
        err = iwm_send_dqa_cmd(sc);
        if (err)
            return err;
    }
    
    /* Add auxiliary station for scanning */
    err = iwm_add_aux_sta(sc);
    if (err) {
        XYLog("%s: could not add aux station (error %d)\n",
              DEVNAME(sc), err);
        goto err;
    }
    
    for (i = 0; i < IWM_NUM_PHY_CTX; i++) {
        /*
         * The channel used here isn't relevant as it's
         * going to be overwritten in the other flows.
         * For now use the first channel we have.
         */
        sc->sc_phyctxt[i].id = i;
        sc->sc_phyctxt[i].channel = &ic->ic_channels[1];
        err = iwm_phy_ctxt_cmd(sc, &sc->sc_phyctxt[i], 1, 1,
                               IWM_FW_CTXT_ACTION_ADD, 0);
        if (err) {
            XYLog("%s: could not add phy context %d (error %d)\n",
                  DEVNAME(sc), i, err);
            goto err;
        }
    }
    
    /* Initialize tx backoffs to the minimum. */
    if (sc->sc_device_family == IWM_DEVICE_FAMILY_7000)
        iwm_tt_tx_backoff(sc, 0);
    
    
    err = iwm_config_ltr(sc);
    if (err) {
        XYLog("%s: PCIe LTR configuration failed (error %d)\n",
              DEVNAME(sc), err);
    }
    
    if (isset(sc->sc_enabled_capa, IWM_UCODE_TLV_CAPA_CT_KILL_BY_FW)) {
        err = iwm_send_temp_report_ths_cmd(sc);
        if (err)
            goto err;
    }
    
    err = iwm_power_update_device(sc);
    if (err) {
        XYLog("%s: could not send power command (error %d)\n",
              DEVNAME(sc), err);
        goto err;
    }
    
    if (isset(sc->sc_enabled_capa, IWM_UCODE_TLV_CAPA_LAR_SUPPORT)) {
        err = iwm_send_update_mcc_cmd(sc, "ZZ");
        if (err) {
            XYLog("%s: could not init LAR (error %d)\n",
                  DEVNAME(sc), err);
            goto err;
        }
    }
    
    if (isset(sc->sc_enabled_capa, IWM_UCODE_TLV_CAPA_UMAC_SCAN)) {
        err = iwm_config_umac_scan(sc);
        if (err) {
            XYLog("%s: could not configure scan (error %d)\n",
                  DEVNAME(sc), err);
            goto err;
        }
    }
    
    if (ic->ic_opmode == IEEE80211_M_MONITOR) {
        if (isset(sc->sc_enabled_capa, IWM_UCODE_TLV_CAPA_DQA_SUPPORT))
            qid = IWM_DQA_INJECT_MONITOR_QUEUE;
        else
            qid = IWM_AUX_QUEUE;
        err = iwm_enable_txq(sc, IWM_MONITOR_STA_ID, qid,
                             iwm_ac_to_tx_fifo[EDCA_AC_BE], 0, IWM_MAX_TID_COUNT, 0);
        if (err) {
            XYLog("%s: could not enable monitor inject Tx queue "
                  "(error %d)\n", DEVNAME(sc), err);
            goto err;
        }
    } else {
        for (ac = 0; ac < EDCA_NUM_AC; ac++) {
            if (isset(sc->sc_enabled_capa,
                      IWM_UCODE_TLV_CAPA_DQA_SUPPORT))
                qid = ac + IWM_DQA_MIN_MGMT_QUEUE;
            else
                qid = ac;
            err = iwm_enable_txq(sc, IWM_STATION_ID, qid,
                                 iwm_ac_to_tx_fifo[ac], 0, IWM_TID_NON_QOS, 0);
            if (err) {
                XYLog("%s: could not enable Tx queue %d "
                      "(error %d)\n", DEVNAME(sc), ac, err);
                goto err;
            }
        }
    }
    
    err = iwm_disable_beacon_filter(sc);
    if (err) {
        XYLog("%s: could not disable beacon filter (error %d)\n",
              DEVNAME(sc), err);
        goto err;
    }
    
err:
    iwm_nic_unlock(sc);
    return err;
}

int ItlIwm::
iwm_init(struct _ifnet *ifp)
{
    XYLog("%s\n", __FUNCTION__);
    struct iwm_softc *sc = (struct iwm_softc*)ifp->if_softc;
    struct ieee80211com *ic = &sc->sc_ic;
    ItlIwm *that = container_of(sc, ItlIwm, com);
    int err, generation;
    
    //    rw_assert_wrlock(&sc->ioctl_rwl);
    sc->agg_tid_disable = 0xffff;
    sc->agg_queue_mask = 0;
    memset(sc->sc_tx_ba, 0, sizeof(sc->sc_tx_ba));
    
    generation = ++sc->sc_generation;
    
    KASSERT(sc->task_refs.refs == 0, "sc->task_refs.refs == 0");
    //        refcnt_init(&sc->task_refs);
    
#ifdef AIRPORT_WCL
    if (ic->ic_event_handler)
        ic->ic_event_handler(ic, IEEE80211_EVT_DRIVER_RESET_BEGIN, NULL);
#endif
    err = iwm_init_hw(sc);
    if (err) {
        if (generation == sc->sc_generation)
            iwm_stop_device(sc);
        return err;
    }
    
    if (sc->sc_nvm.sku_cap_11n_enable)
        iwm_setup_ht_rates(sc);
    
    if (sc->sc_nvm.sku_cap_11ac_enable)
        iwm_setup_vht_rates(sc);
    
    ifq_clr_oactive(&ifp->if_snd);
    ifq_flush(&ifp->if_snd);
    ifp->if_flags |= IFF_RUNNING;
    
    if (ic->ic_opmode == IEEE80211_M_MONITOR) {
        ic->ic_bss->ni_chan = ic->ic_ibss_chan;
        ieee80211_new_state(ic, IEEE80211_S_RUN, -1);
        return 0;
    }
    
#if defined(ITL_AWDL_NATIVE) && defined(AIRPORT_VTD)
    // -itlawdlunassoc: same contract as iwx (#186): while no network is joined
    // the interface parks in S_SCAN and ieee80211_end_scan() pauses the endless
    // S_SCAN loop instead of yanking the radio off the AWDL channel every ~3 s.
    // WCL also keys on this flag to treat the parked S_SCAN as idle (not as a
    // scan in progress), so a requested scan or join starts a real one at once.
    ic->ic_awdl_unassoc_idle_scan = that->awdlStandaloneEnabled;
    ic->ic_wcl_scan_in_progress = false;
    ic->ic_awdl_data_busy = false;
#endif
    ieee80211_begin_scan(ifp);
    
    /*
     * ieee80211_begin_scan() ends up scheduling iwm_newstate_task().
     * Wait until the transition to SCAN state has completed.
     */
    do {
        err = tsleep_nsec(&ic->ic_state, PCATCH, "iwminit",
                          SEC_TO_NSEC(1));
        if (generation != sc->sc_generation)
            return ENXIO;
        if (err) {
            iwm_stop(ifp);
            return err;
        }
    } while (ic->ic_state != IEEE80211_S_SCAN);
#ifdef AIRPORT_WCL
    if (ic->ic_event_handler)
        ic->ic_event_handler(ic, IEEE80211_EVT_DRIVER_READY, NULL);
#endif
    
    return 0;
}

IOReturn ItlIwm::
_iwm_start_task(OSObject *target, void *arg0, void *arg1, void *arg2, void *arg3)
{
    struct _ifnet *ifp = (struct _ifnet *)arg0;
    struct iwm_softc *sc = (struct iwm_softc*)ifp->if_softc;
    ItlIwm *that = container_of(sc, ItlIwm, com);
    struct ieee80211com *ic = &sc->sc_ic;
    struct ieee80211_node *ni;
    struct ether_header *eh;
    mbuf_t m;
    int ac = EDCA_AC_BE; /* XXX */
    
    if (!(ifp->if_flags & IFF_RUNNING) || ifq_is_oactive(&ifp->if_snd) ||
        (sc->sc_flags & IWM_FLAG_SHUTDOWN) ||
        (ic->ic_state == IEEE80211_S_RUN && sc->ns_nstate != IEEE80211_S_RUN)) {
        return kIOReturnOutputDropped;
    }
    
    for (;;) {
        /* why isn't this done per-queue? */
        if (sc->qfullmsk != 0) {
            ifq_set_oactive(&ifp->if_snd);
            break;
        }
        
        /* need to send management frames even if we're not RUNning */
        m = mq_dequeue(&ic->ic_mgtq);
        if (m) {
            ni = (struct ieee80211_node *)mbuf_pkthdr_rcvif(m);
            goto sendit;
        }
        
        if (
#ifndef AIRPORT
            ic->ic_state != IEEE80211_S_RUN ||
#endif
            (ic->ic_xflags & IEEE80211_F_TX_MGMT_ONLY))
            break;
        
        m = ifq_dequeue(&ifp->if_snd);
        if (!m) {
            break;
        }
        if (mbuf_len(m) < sizeof (*eh) &&
            mbuf_pullup(&m, sizeof (*eh)) != 0) {
            XYLog("%s %d OUTPUT_ERROR\n", __FUNCTION__, __LINE__);
            ifp->netStat->outputErrors++;
            continue;
        }
#if NBPFILTER > 0
        if (ifp->if_bpf != NULL)
            bpf_mtap(ifp->if_bpf, m, BPF_DIRECTION_OUT);
#endif
        if ((m = ieee80211_encap(ifp, m, &ni)) == NULL) {
            XYLog("%s %d ieee80211_encap OUTPUT_ERROR\n", __FUNCTION__, __LINE__);
            ifp->netStat->outputErrors++;
            continue;
        }
//        XYLog("%s if_snd->send\n", __FUNCTION__);
        
    sendit:
#if NBPFILTER > 0
        if (ic->ic_rawbpf != NULL)
            bpf_mtap(ic->ic_rawbpf, m, BPF_DIRECTION_OUT);
#endif
        if (that->iwm_tx(sc, m, ni, ac) != 0) {
            XYLog("%s %d iwm_tx OUTPUT_ERROR\n", __FUNCTION__, __LINE__);
            ieee80211_release_node(ic, ni);
            ifp->netStat->outputErrors++;
            continue;
        }
        ifp->netStat->outputPackets++;
        
        if (ifp->if_flags & IFF_UP)
            ifp->if_timer = 1;
    }
    
    return kIOReturnSuccess;
}

void ItlIwm::
iwm_start(struct _ifnet *ifp)
{
    struct iwm_softc *sc = (struct iwm_softc*)ifp->if_softc;
    ItlIwm *that = container_of(sc, ItlIwm, com);
//        if (that->outputThreadSignal) {
//            semaphore_signal(that->outputThreadSignal);
//        }
#ifdef AIRPORT_WCL
    that->getMainCommandGate()->runAction(_iwm_start_task, &that->com.sc_ic.ic_ac.ac_if);
#else
    that->getMainCommandGate()->attemptAction(_iwm_start_task, &that->com.sc_ic.ic_ac.ac_if);
#endif
//    _iwm_start_task(that, &that->com.sc_ic.ic_ac.ac_if, NULL, NULL, NULL);
}

void ItlIwm::
iwm_stop(struct _ifnet *ifp)
{
    XYLog("%s\n", __FUNCTION__);
    struct iwm_softc *sc = (struct iwm_softc*)ifp->if_softc;
    struct ieee80211com *ic = &sc->sc_ic;
    struct iwm_node *in = (struct iwm_node *)ic->ic_bss;
    int i, s = splnet();
    
    //    rw_assert_wrlock(&sc->ioctl_rwl);
    
    sc->sc_flags |= IWM_FLAG_SHUTDOWN; /* Disallow new tasks. */
    
    /* Cancel scheduled tasks and let any stale tasks finish up. */
    task_del(systq, &sc->init_task);
    iwm_del_task(sc, sc->sc_nswq, &sc->newstate_task);
    iwm_del_task(sc, sc->sc_nswq, &sc->scan_task);
    sc->sc_scan_watch.reset();
    iwm_del_task(sc, systq, &sc->ba_task);
    iwm_del_task(sc, systq, &sc->mac_ctxt_task);
    iwm_del_task(sc, systq, &sc->chan_ctxt_task);
    //    KASSERT(sc->task_refs.refs >= 1, "sc->task_refs.refs >= 1");
    //    refcnt_finalize(&sc->task_refs, "iwmstop");
    
    iwm_stop_device(sc);
    
    /* Reset soft state. */
    
    sc->sc_generation++;
    for (i = 0; i < nitems(sc->sc_cmd_resp_pkt); i++) {
        ::free(sc->sc_cmd_resp_pkt[i]);
        sc->sc_cmd_resp_pkt[i] = NULL;
        sc->sc_cmd_resp_len[i] = 0;
    }
    ifp->if_flags &= ~IFF_RUNNING;
#ifdef AIRPORT_WCL
    // Firmware scan was cancelled by stop_device; no completion will clear these.
    // Clear software busy state before advertising the stop or starting a new scan.
    ic->ic_flags &= ~(IEEE80211_F_BGSCAN | IEEE80211_F_ASCAN);
    ic->ic_wcl_scan_in_progress = false;
    ic->ic_awdl_data_busy = false;
    ic->ic_wcl_scan_requested = false;
    ic->ic_wcl_scan_active = false;
    ic->ic_wcl_scan_ssid_length = 0;
    if (ic->ic_event_handler)
        ic->ic_event_handler(ic, IEEE80211_EVT_DRIVER_STOPPED, NULL);
#endif
    ifq_flush(&ifp->if_snd);
    ifq_clr_oactive(&ifp->if_snd);
    
    in->in_phyctxt = NULL;
    in->in_ni.ni_chw = IEEE80211_CHAN_WIDTH_20_NOHT;
    IEEE80211_ADDR_COPY(in->in_macaddr, etheranyaddr);
    
    sc->sc_flags &= ~(IWM_FLAG_SCANNING | IWM_FLAG_BGSCAN);
#if defined(ITL_AWDL_NATIVE) && defined(AIRPORT_VTD)
    awdlScanHeldUS = 0;
#endif
    sc->sc_flags &= ~IWM_FLAG_MAC_ACTIVE;
    sc->sc_flags &= ~IWM_FLAG_BINDING_ACTIVE;
    sc->sc_flags &= ~IWM_FLAG_STA_ACTIVE;
    sc->sc_flags &= ~IWM_FLAG_TE_ACTIVE;
    sc->sc_flags &= ~IWM_FLAG_HW_ERR;
    sc->sc_flags &= ~IWM_FLAG_SHUTDOWN;

    sc->sc_rx_ba_sessions = 0;
    sc->ba_rx.start_tidmask = 0;
    sc->ba_rx.stop_tidmask = 0;
    for (i = 0; i < nitems(sc->sc_tx_ba); i++)
        sc->sc_tx_ba[i].wn = NULL;
    sc->ba_tx.start_tidmask = 0;
    sc->ba_tx.stop_tidmask = 0;
    
    sc->sc_newstate(ic, IEEE80211_S_INIT, -1);
    sc->ns_nstate = IEEE80211_S_INIT;
    
    timeout_del(&sc->sc_calib_to); /* XXX refcount? */
    for (i = 0; i < nitems(sc->sc_rxba_data); i++) {
        struct iwm_rxba_data *rxba = &sc->sc_rxba_data[i];
        iwm_clear_reorder_buffer(sc, rxba);
    }
    iwm_led_blink_stop(sc);
    memset(sc->sc_tx_timer, 0, sizeof(sc->sc_tx_timer));
    ifp->if_timer = 0;
    
    splx(s);
}

void ItlIwm::
iwm_watchdog(struct _ifnet *ifp)
{
    struct iwm_softc *sc = (struct iwm_softc *)ifp->if_softc;
    ItlIwm *that = container_of(sc, ItlIwm, com);
    int i;
    
    ifp->if_timer = 0;

    if (sc->sc_scan_watch.second((sc->sc_flags & (IWM_FLAG_SCANNING | IWM_FLAG_BGSCAN)) != 0))
        that->iwm_add_task(sc, sc->sc_nswq, &sc->scan_task);

    /*
     * We maintain a separate timer for each Tx queue because
     * Tx aggregation queues can get "stuck" while other queues
     * keep working. The Linux driver uses a similar workaround.
     */
    for (i = 0; i < nitems(sc->sc_tx_timer); i++) {
        if (sc->sc_tx_timer[i] > 0) {
            if (--sc->sc_tx_timer[i] == 0) {
                XYLog("%s: device timeout\n", DEVNAME(sc));
#ifdef IWM_DEBUG
                that->iwm_nic_error(sc);
#endif
                if ((sc->sc_flags & IWM_FLAG_SHUTDOWN) == 0) {
                    task_add(systq, &sc->init_task);
                }
                XYLog("%s %d OUTPUT_ERROR\n", __FUNCTION__, __LINE__);
                ifp->netStat->outputErrors++;
                return;
            }
            ifp->if_timer = 1;
        }
    }
    
    ieee80211_watchdog(ifp);
}

int ItlIwm::
iwm_ioctl(struct _ifnet *ifp, u_long cmd, caddr_t data)
{
    XYLog("%s\n", __FUNCTION__);
    struct iwm_softc *sc = (struct iwm_softc *)ifp->if_softc;
    ItlIwm *that = container_of(sc, ItlIwm, com);
    int s, err = 0, generation = sc->sc_generation;
    
    /*
     * Prevent processes from entering this function while another
     * process is tsleep'ing in it.
     */
    //    err = rw_enter(&sc->ioctl_rwl, RW_WRITE | RW_INTR);
    if (err == 0 && generation != sc->sc_generation) {
        //        rw_exit(&sc->ioctl_rwl);
        return ENXIO;
    }
    if (err)
        return err;
    s = splnet();
    
    switch (cmd) {
        case SIOCSIFADDR:
            ifp->if_flags |= IFF_UP;
            /* FALLTHROUGH */
        case SIOCSIFFLAGS:
            if (ifp->if_flags & IFF_UP) {
                if (!(ifp->if_flags & IFF_RUNNING)) {
                    err = that->iwm_init(ifp);
                }
            } else {
                if (ifp->if_flags & IFF_RUNNING)
                    that->iwm_stop(ifp);
            }
            break;
            
        default:
            err = ieee80211_ioctl(ifp, cmd, data);
    }
    
    if (err == ENETRESET) {
        err = 0;
        if ((ifp->if_flags & (IFF_UP | IFF_RUNNING)) ==
            (IFF_UP | IFF_RUNNING)) {
            that->iwm_stop(ifp);
            err = that->iwm_init(ifp);
        }
    }
    
    splx(s);
    //    rw_exit(&sc->ioctl_rwl);
    
    return err;
}

#ifdef IWM_DEBUG
/*
 * Note: This structure is read from the device with IO accesses,
 * and the reading already does the endian conversion. As it is
 * read with uint32_t-sized accesses, any members with a different size
 * need to be ordered correctly though!
 */
struct iwm_error_event_table {
    uint32_t valid;        /* (nonzero) valid, (0) log is empty */
    uint32_t error_id;        /* type of error */
    uint32_t trm_hw_status0;    /* TRM HW status */
    uint32_t trm_hw_status1;    /* TRM HW status */
    uint32_t blink2;        /* branch link */
    uint32_t ilink1;        /* interrupt link */
    uint32_t ilink2;        /* interrupt link */
    uint32_t data1;        /* error-specific data */
    uint32_t data2;        /* error-specific data */
    uint32_t data3;        /* error-specific data */
    uint32_t bcon_time;        /* beacon timer */
    uint32_t tsf_low;        /* network timestamp function timer */
    uint32_t tsf_hi;        /* network timestamp function timer */
    uint32_t gp1;        /* GP1 timer register */
    uint32_t gp2;        /* GP2 timer register */
    uint32_t fw_rev_type;    /* firmware revision type */
    uint32_t major;        /* uCode version major */
    uint32_t minor;        /* uCode version minor */
    uint32_t hw_ver;        /* HW Silicon version */
    uint32_t brd_ver;        /* HW board version */
    uint32_t log_pc;        /* log program counter */
    uint32_t frame_ptr;        /* frame pointer */
    uint32_t stack_ptr;        /* stack pointer */
    uint32_t hcmd;        /* last host command header */
    uint32_t isr0;        /* isr status register LMPM_NIC_ISR0:
                           * rxtx_flag */
    uint32_t isr1;        /* isr status register LMPM_NIC_ISR1:
                           * host_flag */
    uint32_t isr2;        /* isr status register LMPM_NIC_ISR2:
                           * enc_flag */
    uint32_t isr3;        /* isr status register LMPM_NIC_ISR3:
                           * time_flag */
    uint32_t isr4;        /* isr status register LMPM_NIC_ISR4:
                           * wico interrupt */
    uint32_t last_cmd_id;    /* last HCMD id handled by the firmware */
    uint32_t wait_event;        /* wait event() caller address */
    uint32_t l2p_control;    /* L2pControlField */
    uint32_t l2p_duration;    /* L2pDurationField */
    uint32_t l2p_mhvalid;    /* L2pMhValidBits */
    uint32_t l2p_addr_match;    /* L2pAddrMatchStat */
    uint32_t lmpm_pmg_sel;    /* indicate which clocks are turned on
                               * (LMPM_PMG_SEL) */
    uint32_t u_timestamp;    /* indicate when the date and time of the
                              * compilation */
    uint32_t flow_handler;    /* FH read/write pointers, RX credit */
} __packed /* LOG_ERROR_TABLE_API_S_VER_3 */;

/*
 * UMAC error struct - relevant starting from family 8000 chip.
 * Note: This structure is read from the device with IO accesses,
 * and the reading already does the endian conversion. As it is
 * read with u32-sized accesses, any members with a different size
 * need to be ordered correctly though!
 */
struct iwm_umac_error_event_table {
    uint32_t valid;        /* (nonzero) valid, (0) log is empty */
    uint32_t error_id;    /* type of error */
    uint32_t blink1;    /* branch link */
    uint32_t blink2;    /* branch link */
    uint32_t ilink1;    /* interrupt link */
    uint32_t ilink2;    /* interrupt link */
    uint32_t data1;        /* error-specific data */
    uint32_t data2;        /* error-specific data */
    uint32_t data3;        /* error-specific data */
    uint32_t umac_major;
    uint32_t umac_minor;
    uint32_t frame_pointer;    /* core register 27*/
    uint32_t stack_pointer;    /* core register 28 */
    uint32_t cmd_header;    /* latest host cmd sent to UMAC */
    uint32_t nic_isr_pref;    /* ISR status register */
} __packed;

#define ERROR_START_OFFSET  (1 * sizeof(uint32_t))
#define ERROR_ELEM_SIZE     (7 * sizeof(uint32_t))

void ItlIwm::
iwm_nic_umac_error(struct iwm_softc *sc)
{
    struct iwm_umac_error_event_table table;
    uint32_t base;
    
    base = sc->sc_uc.uc_umac_error_event_table;
    
    if (base < 0x800000) {
        XYLog("%s: Invalid error log pointer 0x%08x\n",
              DEVNAME(sc), base);
        return;
    }
    
    if (iwm_read_mem(sc, base, &table, sizeof(table)/sizeof(uint32_t))) {
        XYLog("%s: reading errlog failed\n", DEVNAME(sc));
        return;
    }
    
    if (ERROR_START_OFFSET <= table.valid * ERROR_ELEM_SIZE) {
        XYLog("%s: Start UMAC Error Log Dump:\n", DEVNAME(sc));
        XYLog("%s: Status: 0x%x, count: %d\n", DEVNAME(sc),
              sc->sc_flags, table.valid);
    }
    
    XYLog("%s: 0x%08X | %s\n", DEVNAME(sc), table.error_id,
          iwm_desc_lookup(table.error_id));
    XYLog("%s: 0x%08X | umac branchlink1\n", DEVNAME(sc), table.blink1);
    XYLog("%s: 0x%08X | umac branchlink2\n", DEVNAME(sc), table.blink2);
    XYLog("%s: 0x%08X | umac interruptlink1\n", DEVNAME(sc), table.ilink1);
    XYLog("%s: 0x%08X | umac interruptlink2\n", DEVNAME(sc), table.ilink2);
    XYLog("%s: 0x%08X | umac data1\n", DEVNAME(sc), table.data1);
    XYLog("%s: 0x%08X | umac data2\n", DEVNAME(sc), table.data2);
    XYLog("%s: 0x%08X | umac data3\n", DEVNAME(sc), table.data3);
    XYLog("%s: 0x%08X | umac major\n", DEVNAME(sc), table.umac_major);
    XYLog("%s: 0x%08X | umac minor\n", DEVNAME(sc), table.umac_minor);
    XYLog("%s: 0x%08X | frame pointer\n", DEVNAME(sc),
          table.frame_pointer);
    XYLog("%s: 0x%08X | stack pointer\n", DEVNAME(sc),
          table.stack_pointer);
    XYLog("%s: 0x%08X | last host cmd\n", DEVNAME(sc), table.cmd_header);
    XYLog("%s: 0x%08X | isr status reg\n", DEVNAME(sc),
          table.nic_isr_pref);
}

#define IWM_FW_SYSASSERT_CPU_MASK 0xf0000000
static struct {
    const char *name;
    uint8_t num;
} advanced_lookup[] = {
    { "NMI_INTERRUPT_WDG", 0x34 },
    { "SYSASSERT", 0x35 },
    { "UCODE_VERSION_MISMATCH", 0x37 },
    { "BAD_COMMAND", 0x38 },
    { "BAD_COMMAND", 0x39 },
    { "NMI_INTERRUPT_DATA_ACTION_PT", 0x3C },
    { "FATAL_ERROR", 0x3D },
    { "NMI_TRM_HW_ERR", 0x46 },
    { "NMI_INTERRUPT_TRM", 0x4C },
    { "NMI_INTERRUPT_BREAK_POINT", 0x54 },
    { "NMI_INTERRUPT_WDG_RXF_FULL", 0x5C },
    { "NMI_INTERRUPT_WDG_NO_RBD_RXF_FULL", 0x64 },
    { "NMI_INTERRUPT_HOST", 0x66 },
    { "NMI_INTERRUPT_LMAC_FATAL", 0x70 },
    { "NMI_INTERRUPT_UMAC_FATAL", 0x71 },
    { "NMI_INTERRUPT_OTHER_LMAC_FATAL", 0x73 },
    { "NMI_INTERRUPT_ACTION_PT", 0x7C },
    { "NMI_INTERRUPT_UNKNOWN", 0x84 },
    { "NMI_INTERRUPT_INST_ACTION_PT", 0x86 },
    { "ADVANCED_SYSASSERT", 0 },
};

const char *ItlIwm::
iwm_desc_lookup(uint32_t num)
{
    int i;
    
    for (i = 0; i < nitems(advanced_lookup) - 1; i++)
        if (advanced_lookup[i].num ==
            (num & ~IWM_FW_SYSASSERT_CPU_MASK))
            return advanced_lookup[i].name;
    
    /* No entry matches 'num', so it is the last: ADVANCED_SYSASSERT */
    return advanced_lookup[i].name;
}

/*
 * Support for dumping the error log seemed like a good idea ...
 * but it's mostly hex junk and the only sensible thing is the
 * hw/ucode revision (which we know anyway).  Since it's here,
 * I'll just leave it in, just in case e.g. the Intel guys want to
 * help us decipher some "ADVANCED_SYSASSERT" later.
 */
void ItlIwm::
iwm_nic_error(struct iwm_softc *sc)
{
    struct iwm_error_event_table table;
    uint32_t base;
    
    XYLog("%s: dumping device error log\n", DEVNAME(sc));
    base = sc->sc_uc.uc_error_event_table;
    if (base < 0x800000) {
        XYLog("%s: Invalid error log pointer 0x%08x\n",
              DEVNAME(sc), base);
        return;
    }
    
    if (iwm_read_mem(sc, base, &table, sizeof(table)/sizeof(uint32_t))) {
        XYLog("%s: reading errlog failed\n", DEVNAME(sc));
        return;
    }
    
    if (!table.valid) {
        XYLog("%s: errlog not found, skipping\n", DEVNAME(sc));
        return;
    }
    
    if (ERROR_START_OFFSET <= table.valid * ERROR_ELEM_SIZE) {
        XYLog("%s: Start Error Log Dump:\n", DEVNAME(sc));
        XYLog("%s: Status: 0x%x, count: %d\n", DEVNAME(sc),
              sc->sc_flags, table.valid);
    }
    
    XYLog("%s: 0x%08X | %-28s\n", DEVNAME(sc), table.error_id,
          iwm_desc_lookup(table.error_id));
    XYLog("%s: %08X | trm_hw_status0\n", DEVNAME(sc),
          table.trm_hw_status0);
    XYLog("%s: %08X | trm_hw_status1\n", DEVNAME(sc),
          table.trm_hw_status1);
    XYLog("%s: %08X | branchlink2\n", DEVNAME(sc), table.blink2);
    XYLog("%s: %08X | interruptlink1\n", DEVNAME(sc), table.ilink1);
    XYLog("%s: %08X | interruptlink2\n", DEVNAME(sc), table.ilink2);
    XYLog("%s: %08X | data1\n", DEVNAME(sc), table.data1);
    XYLog("%s: %08X | data2\n", DEVNAME(sc), table.data2);
    XYLog("%s: %08X | data3\n", DEVNAME(sc), table.data3);
    XYLog("%s: %08X | beacon time\n", DEVNAME(sc), table.bcon_time);
    XYLog("%s: %08X | tsf low\n", DEVNAME(sc), table.tsf_low);
    XYLog("%s: %08X | tsf hi\n", DEVNAME(sc), table.tsf_hi);
    XYLog("%s: %08X | time gp1\n", DEVNAME(sc), table.gp1);
    XYLog("%s: %08X | time gp2\n", DEVNAME(sc), table.gp2);
    XYLog("%s: %08X | uCode revision type\n", DEVNAME(sc),
          table.fw_rev_type);
    XYLog("%s: %08X | uCode version major\n", DEVNAME(sc),
          table.major);
    XYLog("%s: %08X | uCode version minor\n", DEVNAME(sc),
          table.minor);
    XYLog("%s: %08X | hw version\n", DEVNAME(sc), table.hw_ver);
    XYLog("%s: %08X | board version\n", DEVNAME(sc), table.brd_ver);
    XYLog("%s: %08X | hcmd\n", DEVNAME(sc), table.hcmd);
    XYLog("%s: %08X | isr0\n", DEVNAME(sc), table.isr0);
    XYLog("%s: %08X | isr1\n", DEVNAME(sc), table.isr1);
    XYLog("%s: %08X | isr2\n", DEVNAME(sc), table.isr2);
    XYLog("%s: %08X | isr3\n", DEVNAME(sc), table.isr3);
    XYLog("%s: %08X | isr4\n", DEVNAME(sc), table.isr4);
    XYLog("%s: %08X | last cmd Id\n", DEVNAME(sc), table.last_cmd_id);
    XYLog("%s: %08X | wait_event\n", DEVNAME(sc), table.wait_event);
    XYLog("%s: %08X | l2p_control\n", DEVNAME(sc), table.l2p_control);
    XYLog("%s: %08X | l2p_duration\n", DEVNAME(sc), table.l2p_duration);
    XYLog("%s: %08X | l2p_mhvalid\n", DEVNAME(sc), table.l2p_mhvalid);
    XYLog("%s: %08X | l2p_addr_match\n", DEVNAME(sc), table.l2p_addr_match);
    XYLog("%s: %08X | lmpm_pmg_sel\n", DEVNAME(sc), table.lmpm_pmg_sel);
    XYLog("%s: %08X | timestamp\n", DEVNAME(sc), table.u_timestamp);
    XYLog("%s: %08X | flow_handler\n", DEVNAME(sc), table.flow_handler);
    
    if (sc->sc_uc.uc_umac_error_event_table)
        iwm_nic_umac_error(sc);
}
#endif

#define ADVANCE_RXQ(sc) (sc->rxq.cur = (sc->rxq.cur + 1) % count);

void ItlIwm::
iwm_notif_intr(struct iwm_softc *sc)
{
    struct mbuf_list ml = MBUF_LIST_INITIALIZER();
    uint32_t wreg;
    uint16_t hw;
    int count;
    
    //        bus_dmamap_sync(sc->sc_dmat, sc->rxq.stat_dma.map,
    //            0, sc->rxq.stat_dma.size, BUS_DMASYNC_POSTREAD);
    
    if (sc->sc_mqrx_supported) {
        count = IWM_RX_MQ_RING_COUNT;
        wreg = IWM_RFH_Q0_FRBDCB_WIDX_TRG;
    } else {
        count = IWM_RX_RING_COUNT;
        wreg = IWM_FH_RSCSR_CHNL0_WPTR;
    }
    
    hw = le16toh(sc->rxq.stat->closed_rb_num) & 0xfff;
    hw &= (count - 1);
    while (sc->rxq.cur != hw) {
        struct iwm_rx_data *data = &sc->rxq.data[sc->rxq.cur];
        iwm_rx_pkt(sc, data, &ml);
        ADVANCE_RXQ(sc);
    }
    if_input(&sc->sc_ic.ic_if, &ml);
    /*
     * Tell the firmware what we have processed.
     * Seems like the hardware gets upset unless we align the write by 8??
     */
    hw = (hw == 0) ? count - 1 : hw - 1;
    IWM_WRITE(sc, wreg, hw & ~7);
}

int ItlIwm::
iwm_intr(OSObject *arg, IOInterruptEventSource* sender, int count)
{
    ItlIwm *that = (ItlIwm*)arg;
    struct iwm_softc *sc = &that->com;
    int handled = 0;
    int rv = 0;
    uint32_t r1, r2;
    
    if (sc->sc_flags & IWM_FLAG_USE_ICT) {
        uint32_t *ict = (uint32_t *)sc->ict_dma.vaddr;
        int tmp;
        
        tmp = htole32(ict[sc->ict_cur]);
        if (!tmp)
            goto out_ena;
        
        /*
         * ok, there was something.  keep plowing until we have all.
         */
        r1 = r2 = 0;
        while (tmp) {
            r1 |= tmp;
            ict[sc->ict_cur] = 0;
            sc->ict_cur = (sc->ict_cur+1) % IWM_ICT_COUNT;
            tmp = htole32(ict[sc->ict_cur]);
        }
        
        /* this is where the fun begins.  don't ask */
        if (r1 == 0xffffffff)
            r1 = 0;
        
        /*
         * Workaround for hardware bug where bits are falsely cleared
         * when using interrupt coalescing.  Bit 15 should be set if
         * bits 18 and 19 are set.
         */
        if (r1 & 0xc0000)
            r1 |= 0x8000;
        
        r1 = (0xff & r1) | ((0xff00 & r1) << 16);
    } else {
        r1 = IWM_READ(sc, IWM_CSR_INT);
        r2 = IWM_READ(sc, IWM_CSR_FH_INT_STATUS);
    }
    if (r1 == 0 && r2 == 0) {
        goto out_ena;
    }
    if (r1 == 0xffffffff || (r1 & 0xfffffff0) == 0xa5a5a5a0)
        goto out;
    
    IWM_WRITE(sc, IWM_CSR_INT, r1 | ~sc->sc_intmask);
    
    /* ignored */
    handled |= (r1 & (IWM_CSR_INT_BIT_ALIVE /*| IWM_CSR_INT_BIT_SCD*/));
    
    if (r1 & IWM_CSR_INT_BIT_RF_KILL) {
        handled |= IWM_CSR_INT_BIT_RF_KILL;
        XYLog("%s RF_KILL has been toggled\n", __FUNCTION__);
        that->iwm_check_rfkill(sc);
        task_add(systq, &sc->init_task);
        rv = 1;
        goto out_ena;
    }
    
    if (r1 & IWM_CSR_INT_BIT_SW_ERR) {
#ifdef IWM_DEBUG
        int i;
        
        that->iwm_nic_error(sc);
        
        /* Dump driver status (TX and RX rings) while we're here. */
        XYLog("driver status:\n");
        for (i = 0; i < IWM_MAX_QUEUES; i++) {
            struct iwm_tx_ring *ring = &sc->txq[i];
            XYLog("  tx ring %2d: qid=%-2d cur=%-3d "
                  "queued=%-3d\n",
                  i, ring->qid, ring->cur, ring->queued);
        }
        XYLog("  rx ring: cur=%d\n", sc->rxq.cur);
        XYLog("  802.11 state %s\n",
              ieee80211_state_name[sc->sc_ic.ic_state]);
#endif
        
        XYLog("%s: fatal firmware error\n", DEVNAME(sc));
#if defined(ITL_AWDL_NATIVE) && defined(AIRPORT_VTD)
        that->iwm_awdl_fault(EIO, true, "firmware-sw-error");
#endif
        if ((sc->sc_flags & IWM_FLAG_SHUTDOWN) == 0)
            task_add(systq, &sc->init_task);
        rv = 1;
        goto out;
        
    }
    
    if (r1 & IWM_CSR_INT_BIT_HW_ERR) {
        handled |= IWM_CSR_INT_BIT_HW_ERR;
        XYLog("%s: hardware error, stopping device \n", DEVNAME(sc));
#if defined(ITL_AWDL_NATIVE) && defined(AIRPORT_VTD)
        that->iwm_awdl_fault(EIO, true, "hardware-error");
#endif
        if ((sc->sc_flags & IWM_FLAG_SHUTDOWN) == 0) {
            sc->sc_flags |= IWM_FLAG_HW_ERR;
            task_add(systq, &sc->init_task);
        }
        rv = 1;
        goto out;
    }
    
    /* firmware chunk loaded */
    if (r1 & IWM_CSR_INT_BIT_FH_TX) {
        IWM_WRITE(sc, IWM_CSR_FH_INT_STATUS, IWM_CSR_FH_INT_TX_MASK);
        handled |= IWM_CSR_INT_BIT_FH_TX;
        
        sc->sc_fw_chunk_done = 1;
        that->wakeupOn(&sc->sc_fw);
    }
    
    if (r1 & (IWM_CSR_INT_BIT_FH_RX | IWM_CSR_INT_BIT_SW_RX |
              IWM_CSR_INT_BIT_RX_PERIODIC)) {
        if (r1 & (IWM_CSR_INT_BIT_FH_RX | IWM_CSR_INT_BIT_SW_RX)) {
            handled |= (IWM_CSR_INT_BIT_FH_RX | IWM_CSR_INT_BIT_SW_RX);
            IWM_WRITE(sc, IWM_CSR_FH_INT_STATUS, IWM_CSR_FH_INT_RX_MASK);
        }
        if (r1 & IWM_CSR_INT_BIT_RX_PERIODIC) {
            handled |= IWM_CSR_INT_BIT_RX_PERIODIC;
            IWM_WRITE(sc, IWM_CSR_INT, IWM_CSR_INT_BIT_RX_PERIODIC);
        }
        
        /* Disable periodic interrupt; we use it as just a one-shot. */
        IWM_WRITE_1(sc, IWM_CSR_INT_PERIODIC_REG, IWM_CSR_INT_PERIODIC_DIS);
        
        /*
         * Enable periodic interrupt in 8 msec only if we received
         * real RX interrupt (instead of just periodic int), to catch
         * any dangling Rx interrupt.  If it was just the periodic
         * interrupt, there was no dangling Rx activity, and no need
         * to extend the periodic interrupt; one-shot is enough.
         */
        if (r1 & (IWM_CSR_INT_BIT_FH_RX | IWM_CSR_INT_BIT_SW_RX))
            IWM_WRITE_1(sc, IWM_CSR_INT_PERIODIC_REG,
                        IWM_CSR_INT_PERIODIC_ENA);
        
        that->iwm_notif_intr(sc);
    }
    
    rv = 1;
    
out_ena:
    that->iwm_restore_interrupts(sc);
out:
    return rv;
}

int ItlIwm::
iwm_intr_msix(OSObject *object, IOInterruptEventSource* sender, int count)
{
    ItlIwm *that = (ItlIwm*)object;
    struct iwm_softc *sc = &that->com;
    uint32_t inta_fh, inta_hw;
    int vector = 0;
    
    inta_fh = IWM_READ(sc, IWM_CSR_MSIX_FH_INT_CAUSES_AD);
    inta_hw = IWM_READ(sc, IWM_CSR_MSIX_HW_INT_CAUSES_AD);
    IWM_WRITE(sc, IWM_CSR_MSIX_FH_INT_CAUSES_AD, inta_fh);
    IWM_WRITE(sc, IWM_CSR_MSIX_HW_INT_CAUSES_AD, inta_hw);
    inta_fh &= sc->sc_fh_mask;
    inta_hw &= sc->sc_hw_mask;
    
    if (inta_fh & IWM_MSIX_FH_INT_CAUSES_Q0 ||
        inta_fh & IWM_MSIX_FH_INT_CAUSES_Q1) {
        that->iwm_notif_intr(sc);
    }
    
    /* firmware chunk loaded */
    if (inta_fh & IWM_MSIX_FH_INT_CAUSES_D2S_CH0_NUM) {
        sc->sc_fw_chunk_done = 1;
        that->wakeupOn(&sc->sc_fw);
    }
    
    if ((inta_fh & IWM_MSIX_FH_INT_CAUSES_FH_ERR) ||
        (inta_hw & IWM_MSIX_HW_INT_CAUSES_REG_SW_ERR) ||
        (inta_hw & IWM_MSIX_HW_INT_CAUSES_REG_SW_ERR_V2)) {
#ifdef IWM_DEBUG
        int i;
        
        that->iwm_nic_error(sc);
        
        /* Dump driver status (TX and RX rings) while we're here. */
        XYLog("driver status:\n");
        for (i = 0; i < IWM_MAX_QUEUES; i++) {
            struct iwm_tx_ring *ring = &sc->txq[i];
            XYLog("  tx ring %2d: qid=%-2d cur=%-3d "
                  "queued=%-3d\n",
                  i, ring->qid, ring->cur, ring->queued);
        }
        XYLog("  rx ring: cur=%d\n", sc->rxq.cur);
        XYLog("  802.11 state %s\n",
              ieee80211_state_name[sc->sc_ic.ic_state]);
#endif
        
        XYLog("%s: fatal firmware error\n", DEVNAME(sc));
#if defined(ITL_AWDL_NATIVE) && defined(AIRPORT_VTD)
        that->iwm_awdl_fault(EIO, true, "firmware-sw-error");
#endif
        if ((sc->sc_flags & IWM_FLAG_SHUTDOWN) == 0)
            task_add(systq, &sc->init_task);
        return 1;
    }
    
    if (inta_hw & IWM_MSIX_HW_INT_CAUSES_REG_RF_KILL) {
        that->iwm_check_rfkill(sc);
        task_add(systq, &sc->init_task);
    }
    
    if (inta_hw & IWM_MSIX_HW_INT_CAUSES_REG_HW_ERR) {
        XYLog("%s: hardware error, stopping device \n", DEVNAME(sc));
#if defined(ITL_AWDL_NATIVE) && defined(AIRPORT_VTD)
        that->iwm_awdl_fault(EIO, true, "hardware-error");
#endif
        if ((sc->sc_flags & IWM_FLAG_SHUTDOWN) == 0) {
            sc->sc_flags |= IWM_FLAG_HW_ERR;
            task_add(systq, &sc->init_task);
        }
        return 1;
    }
    
    /*
     * Before sending the interrupt the HW disables it to prevent
     * a nested interrupt. This is done by writing 1 to the corresponding
     * bit in the mask register. After handling the interrupt, it should be
     * re-enabled by clearing this bit. This register is defined as
     * write 1 clear (W1C) register, meaning that it's being clear
     * by writing 1 to the bit.
     */
    IWM_WRITE(sc, IWM_CSR_MSIX_AUTOMASK_ST_AD, 1 << vector);
    return 1;
}

typedef void *iwm_match_t;

#define PCI_VENDOR_INTEL 0x8086
#define    PCI_PRODUCT_INTEL_WL_7260_1    0x08b1        /* Dual Band Wireless AC 7260 */
#define    PCI_PRODUCT_INTEL_WL_7260_2    0x08b2        /* Dual Band Wireless AC 7260 */
#define    PCI_PRODUCT_INTEL_WL_3160_1    0x08b3        /* Dual Band Wireless AC 3160 */
#define    PCI_PRODUCT_INTEL_WL_3160_2    0x08b4        /* Dual Band Wireless AC 3160 */
#define    PCI_PRODUCT_INTEL_WL_7265_1    0x095a        /* Dual Band Wireless AC 7265 */
#define    PCI_PRODUCT_INTEL_WL_7265_2    0x095b        /* Dual Band Wireless AC 7265 */
#define    PCI_PRODUCT_INTEL_WL_3165_1    0x3165        /* Dual Band Wireless AC 3165 */
#define    PCI_PRODUCT_INTEL_WL_3165_2    0x3166        /* Dual Band Wireless AC 3165 */
#define    PCI_PRODUCT_INTEL_WL_8260_1    0x24f3        /* Dual Band Wireless AC 8260 */
#define    PCI_PRODUCT_INTEL_WL_8260_2    0x24f4        /* Dual Band Wireless AC 8260 */
#define    PCI_PRODUCT_INTEL_WL_4165_1    0x24f5        /* Dual Band Wireless AC 4165 */
#define    PCI_PRODUCT_INTEL_WL_4165_2    0x24f6        /* Dual Band Wireless AC 4165 */
#define    PCI_PRODUCT_INTEL_WL_3168_1    0x24fb        /* Dual Band Wireless-AC 3168 */
#define    PCI_PRODUCT_INTEL_WL_8265_1    0x24fd        /* Dual Band Wireless-AC 8265 */
#define    PCI_PRODUCT_INTEL_WL_9260_1    0x2526
#define    PCI_PRODUCT_INTEL_WL_9560_1    0x9df0        /* Dual Band Wireless AC 9560 */
#define    PCI_PRODUCT_INTEL_WL_9560_2    0xa370        /* Dual Band Wireless AC 9560 */
#define    PCI_PRODUCT_INTEL_WL_9560_3    0x31DC        /* Dual Band Wireless AC 9560 */
#define    PCI_PRODUCT_INTEL_WL_9560_4    0x30DC        /* Dual Band Wireless AC 9560 */
#define    PCI_PRODUCT_INTEL_WL_9560_5    0x271C        /* Dual Band Wireless AC 9560 */
#define    PCI_PRODUCT_INTEL_WL_9560_6    0x271B        /* Dual Band Wireless AC 9560 */
#define    PCI_PRODUCT_INTEL_WL_9462_1    0x42a4        /* Dual Band Wireless AC 9462 */
#define    PCI_PRODUCT_INTEL_WL_9462_2    0x00a0        /* Dual Band Wireless AC 9462 */
#define    PCI_PRODUCT_INTEL_WL_9462_3    0x00a4        /* Dual Band Wireless AC 9462 */
#define    PCI_PRODUCT_INTEL_WL_9462_4    0x02a0        /* Dual Band Wireless AC 9462 */
//#define    PCI_PRODUCT_INTEL_WL_9462_5    0x02a4        /* Dual Band Wireless AC 9462 */
#define    PCI_PRODUCT_INTEL_WL_9462_6    0x40a4        /* Dual Band Wireless AC 9462 */
#define    PCI_PRODUCT_INTEL_WL_9461_1    0x0060        /* Dual Band Wireless AC 9461 */
#define    PCI_PRODUCT_INTEL_WL_9461_2    0x0064        /* Dual Band Wireless AC 9461 */
#define    PCI_PRODUCT_INTEL_WL_9461_3    0x0260        /* Dual Band Wireless AC 9461 */
#define    PCI_PRODUCT_INTEL_WL_9461_4    0x0264        /* Dual Band Wireless AC 9461 */

static const struct pci_matchid iwm_devices[] = {
    { PCI_VENDOR_INTEL, PCI_PRODUCT_INTEL_WL_3160_1 },
    { PCI_VENDOR_INTEL, PCI_PRODUCT_INTEL_WL_3160_2 },
    { PCI_VENDOR_INTEL, PCI_PRODUCT_INTEL_WL_3165_1 },
    { PCI_VENDOR_INTEL, PCI_PRODUCT_INTEL_WL_3165_2 },
    { PCI_VENDOR_INTEL, PCI_PRODUCT_INTEL_WL_3168_1 },
    { PCI_VENDOR_INTEL, PCI_PRODUCT_INTEL_WL_7260_1 },
    { PCI_VENDOR_INTEL, PCI_PRODUCT_INTEL_WL_7260_2 },
    { PCI_VENDOR_INTEL, PCI_PRODUCT_INTEL_WL_7265_1 },
    { PCI_VENDOR_INTEL, PCI_PRODUCT_INTEL_WL_7265_2 },
    { PCI_VENDOR_INTEL, PCI_PRODUCT_INTEL_WL_8260_1 },
    { PCI_VENDOR_INTEL, PCI_PRODUCT_INTEL_WL_8260_2 },
    { PCI_VENDOR_INTEL, PCI_PRODUCT_INTEL_WL_8265_1 },
    { PCI_VENDOR_INTEL, PCI_PRODUCT_INTEL_WL_9260_1 },
    { PCI_VENDOR_INTEL, PCI_PRODUCT_INTEL_WL_9560_1 },
    { PCI_VENDOR_INTEL, PCI_PRODUCT_INTEL_WL_9560_2 },
    { PCI_VENDOR_INTEL, PCI_PRODUCT_INTEL_WL_9560_3 },
    { PCI_VENDOR_INTEL, PCI_PRODUCT_INTEL_WL_9560_4 },
    { PCI_VENDOR_INTEL, PCI_PRODUCT_INTEL_WL_9560_5 },
    { PCI_VENDOR_INTEL, PCI_PRODUCT_INTEL_WL_9560_6 },
    { PCI_VENDOR_INTEL, PCI_PRODUCT_INTEL_WL_9462_1 },
    { PCI_VENDOR_INTEL, PCI_PRODUCT_INTEL_WL_9462_2 },
    { PCI_VENDOR_INTEL, PCI_PRODUCT_INTEL_WL_9462_3 },
    { PCI_VENDOR_INTEL, PCI_PRODUCT_INTEL_WL_9462_4 },
    //{ PCI_VENDOR_INTEL, PCI_PRODUCT_INTEL_WL_9462_5 },
    { PCI_VENDOR_INTEL, PCI_PRODUCT_INTEL_WL_9462_6 },
    { PCI_VENDOR_INTEL, PCI_PRODUCT_INTEL_WL_9461_1 },
    { PCI_VENDOR_INTEL, PCI_PRODUCT_INTEL_WL_9461_2 },
    { PCI_VENDOR_INTEL, PCI_PRODUCT_INTEL_WL_9461_3 },
    { PCI_VENDOR_INTEL, PCI_PRODUCT_INTEL_WL_9461_4 }
};

int ItlIwm::
iwm_match(struct IOPCIDevice *device)
{
    int devId = device->configRead16(kIOPCIConfigDeviceID);
    XYLog("%s devId=0x%04X\n", __FUNCTION__, devId);
    return pci_matchbyid(PCI_VENDOR_INTEL, devId, iwm_devices,
                         nitems(iwm_devices));
}

int ItlIwm::
iwm_preinit(struct iwm_softc *sc)
{
    XYLog("%s\n", __FUNCTION__);
    struct ieee80211com *ic = &sc->sc_ic;
    struct _ifnet *ifp = IC2IFP(ic);
    int err;
    static int attached;
    
    err = iwm_prepare_card_hw(sc);
    if (err) {
        XYLog("%s: could not initialize hardware\n", DEVNAME(sc));
        return err;
    }
    
    if (attached) {
        /* Update MAC in case the upper layers changed it. */
        IEEE80211_ADDR_COPY(sc->sc_ic.ic_myaddr,
                            ((struct arpcom *)ifp)->ac_enaddr);
        return 0;
    }
    
    const int generation = sc->sc_generation;
    for (unsigned tries = 1;; ++tries) {
        err = iwm_start_hw(sc);
        if (err) {
            XYLog("%s: could not initialize hardware\n", DEVNAME(sc));
            return err;
        }
        
        err = iwm_run_init_mvm_ucode(sc, 1);
        iwm_stop_device(sc);
        if (err) {
            // On the PCI device, which stays in the registry when the attach fails.
            XYLog("%s: firmware start %u failed, error %d\n", DEVNAME(sc), tries, err);
            sc->sc_pcitag->setProperty("ItlwmFirmwareStartFailures", tries, 32);
            sc->sc_pcitag->setProperty("ItlwmFirmwareStartError", uint32_t(err), 32);
        }
        if (!FirmwareStart::tryAgain(err, tries, generation != sc->sc_generation))
            break;
    }
    if (err)
        return err;
    
    /* Print version info and MAC address on first successful fw load. */
    attached = 1;
    XYLog("%s: hw rev 0x%x, fw ver %s, address %s\n",
          DEVNAME(sc), sc->sc_hw_rev & IWM_CSR_HW_REV_TYPE_MSK,
          sc->sc_fwver, ether_sprintf(sc->sc_nvm.hw_addr));
    
    if (sc->sc_nvm.sku_cap_11n_enable)
        iwm_setup_ht_rates(sc);
    
    if (sc->sc_nvm.sku_cap_11ac_enable) {
        iwm_setup_vht_rates(sc);
    }
    
    /* not all hardware can do 5GHz band */
    if (!sc->sc_nvm.sku_cap_band_52GHz_enable)
        memset(&ic->ic_sup_rates[IEEE80211_MODE_11A], 0,
               sizeof(ic->ic_sup_rates[IEEE80211_MODE_11A]));
    
    /* Configure channel information obtained from firmware. */
    ieee80211_channel_init(ifp);
    
    /* Configure MAC address. */
    err = if_setlladdr(ifp, ic->ic_myaddr);
    if (err)
        XYLog("%s: could not set MAC address (error %d)\n",
              DEVNAME(sc), err);
    
    ieee80211_media_init(ifp);
    
    iwm_rs_free(sc);
    iwm_rs_alloc(sc);
    
    return 0;
}

void ItlIwm::
iwm_attach_hook(struct device *self)
{
    XYLog("%s\n", __FUNCTION__);
    struct iwm_softc *sc = (struct iwm_softc *)self;
    
    KASSERT(!cold, "!cold");
    
    iwm_preinit(sc);
}

bool ItlIwm::
intrFilter(OSObject *object, IOFilterInterruptEventSource *src)
{
    ItlIwm *that = (ItlIwm*)object;
    IWM_WRITE(&that->com, IWM_CSR_INT_MASK, 0);
    return true;
}

bool ItlIwm::
iwm_attach(struct iwm_softc *sc, struct pci_attach_args *pa)
{
    XYLog("%s\n", __FUNCTION__);
    pcireg_t reg, memtype;
    struct ieee80211com *ic = &sc->sc_ic;
    struct _ifnet *ifp = &ic->ic_if;
    int err;
    int txq_i, i, j;
    
    sc->sc_pct = pa->pa_pc;
    sc->sc_pcitag = pa->pa_tag;
    sc->sc_dmat = pa->pa_dmat;
    
    //    rw_init(&sc->ioctl_rwl, "iwmioctl");
    
    err = pci_get_capability(sc->sc_pct, sc->sc_pcitag,
                             PCI_CAP_PCIEXPRESS, &sc->sc_cap_off, NULL);
    if (err == 0) {
        XYLog("%s: PCIe capability structure not found!\n",
              DEVNAME(sc));
        return false;
    }
    
    /* Clear device-specific "PCI retry timeout" register (41h). */
    reg = pci_conf_read(sc->sc_pct, sc->sc_pcitag, 0x40);
    pci_conf_write(sc->sc_pct, sc->sc_pcitag, 0x40, reg & ~0xff00);
    
    /* Enable bus-mastering and hardware bug workaround. */
    reg = pci_conf_read(sc->sc_pct, sc->sc_pcitag, PCI_COMMAND_STATUS_REG);
    reg |= PCI_COMMAND_MASTER_ENABLE;
    /* if !MSI */
    if (reg & PCI_COMMAND_INTERRUPT_DISABLE) {
        reg &= ~PCI_COMMAND_INTERRUPT_DISABLE;
    }
    pci_conf_write(sc->sc_pct, sc->sc_pcitag, PCI_COMMAND_STATUS_REG, reg);
    
    memtype = pci_mapreg_type(pa->pa_pc, pa->pa_tag, PCI_MAPREG_START);
    err = pci_mapreg_map(pa, PCI_MAPREG_START, memtype, 0,
                         &sc->sc_st, &sc->sc_sh, NULL, &sc->sc_sz, 0);
    if (err) {
        XYLog("%s: can't map mem space\n", DEVNAME(sc));
        return false;
    }
    
    if (0) {
        //    if (pci_intr_map_msix(pa, 0, &sc->ih) == 0) {
        sc->sc_msix = 1;
    } else if (pci_intr_map_msi(pa, &sc->ih)) {
        XYLog("%s: can't map interrupt\n", DEVNAME(sc));
        return false;
    }
    
    if (!sc->sc_msix) {
        /* Hardware bug workaround. */
        reg = pci_conf_read(sc->sc_pct, sc->sc_pcitag,
            PCI_COMMAND_STATUS_REG);
        if (reg & PCI_COMMAND_INTERRUPT_DISABLE)
            reg &= ~PCI_COMMAND_INTERRUPT_DISABLE;
        pci_conf_write(sc->sc_pct, sc->sc_pcitag,
            PCI_COMMAND_STATUS_REG, reg);
    }
    
    int msiIntrIndex = -1;
    for (int index = 0; ; index++)
    {
        int interruptType;
        int ret = pa->pa_tag->getInterruptType(index, &interruptType);
        if (ret != kIOReturnSuccess)
            break;
        if (interruptType & kIOInterruptTypePCIMessaged)
        {
            msiIntrIndex = index;
            break;
        }
    }
    if (msiIntrIndex == -1) {
        XYLog("%s: can't find MSI interrupt controller\n", DEVNAME(sc));
        return false;
    }

    if (sc->sc_msix)
        sc->sc_ih =
        IOFilterInterruptEventSource::filterInterruptEventSource(this,
                                                                 (IOInterruptEventSource::Action)&ItlIwm::iwm_intr_msix,
                                                                 &ItlIwm::intrFilter
                                                                 ,pa->pa_tag, msiIntrIndex);
    else
        sc->sc_ih = IOFilterInterruptEventSource::filterInterruptEventSource(this,
                                                                             (IOInterruptEventSource::Action)&ItlIwm::iwm_intr, &ItlIwm::intrFilter
                                                                             , pa->pa_tag, msiIntrIndex);
    if (sc->sc_ih == NULL || pa->workloop->addEventSource(sc->sc_ih) != kIOReturnSuccess) {
        XYLog("%s: can't establish interrupt\n", DEVNAME(sc));
        return false;
    }
    sc->sc_ih->enable();
    
    sc->sc_hw_rev = IWM_READ(sc, IWM_CSR_HW_REV);
    int pa_id = pa->pa_tag->configRead16(kIOPCIConfigDeviceID);
    switch (pa_id) {
        case PCI_PRODUCT_INTEL_WL_3160_1:
        case PCI_PRODUCT_INTEL_WL_3160_2:
            sc->sc_fwname = "iwm-3160-17";
            sc->host_interrupt_operation_mode = 1;
            sc->sc_device_family = IWM_DEVICE_FAMILY_7000;
            sc->sc_fwdmasegsz = IWM_FWDMASEGSZ;
            sc->sc_nvm_max_section_size = 16384;
            sc->nvm_type = IWM_NVM;
            sc->support_ldpc = 0;
            sc->non_shared_ant = IWM_ANT_A;
            break;
        case PCI_PRODUCT_INTEL_WL_3165_1:
        case PCI_PRODUCT_INTEL_WL_3165_2:
            sc->sc_fwname = "iwm-7265-17";
            sc->host_interrupt_operation_mode = 0;
            sc->sc_device_family = IWM_DEVICE_FAMILY_7000;
            sc->sc_fwdmasegsz = IWM_FWDMASEGSZ;
            sc->sc_nvm_max_section_size = 16384;
            sc->nvm_type = IWM_NVM;
            sc->support_ldpc = 0;
            sc->non_shared_ant = IWM_ANT_A;
            break;
        case PCI_PRODUCT_INTEL_WL_3168_1:
            sc->sc_fwname = "iwm-3168-29";
            sc->host_interrupt_operation_mode = 0;
            sc->sc_device_family = IWM_DEVICE_FAMILY_7000;
            sc->sc_fwdmasegsz = IWM_FWDMASEGSZ;
            sc->sc_nvm_max_section_size = 16384;
            sc->nvm_type = IWM_NVM_SDP;
            sc->support_ldpc = 0;
            sc->non_shared_ant = IWM_ANT_A;
            break;
        case PCI_PRODUCT_INTEL_WL_7260_1:
        case PCI_PRODUCT_INTEL_WL_7260_2:
            sc->sc_fwname = "iwm-7260-17";
            sc->host_interrupt_operation_mode = 1;
            sc->sc_device_family = IWM_DEVICE_FAMILY_7000;
            sc->sc_fwdmasegsz = IWM_FWDMASEGSZ;
            sc->sc_nvm_max_section_size = 16384;
            sc->nvm_type = IWM_NVM;
            sc->support_ldpc = 0;
            sc->non_shared_ant = IWM_ANT_A;
            break;
        case PCI_PRODUCT_INTEL_WL_7265_1:
        case PCI_PRODUCT_INTEL_WL_7265_2:
            sc->sc_fwname = "iwm-7265-17";
            sc->host_interrupt_operation_mode = 0;
            sc->sc_device_family = IWM_DEVICE_FAMILY_7000;
            sc->sc_fwdmasegsz = IWM_FWDMASEGSZ;
            sc->sc_nvm_max_section_size = 16384;
            sc->nvm_type = IWM_NVM;
            sc->support_ldpc = 1;
            sc->non_shared_ant = IWM_ANT_A;
            break;
        case PCI_PRODUCT_INTEL_WL_8260_1:
        case PCI_PRODUCT_INTEL_WL_8260_2:
            sc->sc_fwname = "iwm-8000C-36";
            sc->host_interrupt_operation_mode = 0;
            sc->sc_device_family = IWM_DEVICE_FAMILY_8000;
            sc->sc_fwdmasegsz = IWM_FWDMASEGSZ_8000;
            sc->sc_nvm_max_section_size = 32768;
            sc->nvm_type = IWM_NVM_EXT;
            sc->support_ldpc = 1;
            sc->non_shared_ant = IWM_ANT_A;
            break;
        case PCI_PRODUCT_INTEL_WL_8265_1:
            sc->sc_fwname = "iwm-8265-36";
            sc->host_interrupt_operation_mode = 0;
            sc->sc_device_family = IWM_DEVICE_FAMILY_8000;
            sc->sc_fwdmasegsz = IWM_FWDMASEGSZ_8000;
            sc->sc_nvm_max_section_size = 32768;
            sc->nvm_type = IWM_NVM_EXT;
            sc->support_ldpc = 1;
            sc->non_shared_ant = IWM_ANT_A;
            break;
        case PCI_PRODUCT_INTEL_WL_9260_1:
            sc->sc_fwname = "iwm-9260-46";
            sc->host_interrupt_operation_mode = 0;
            sc->sc_device_family = IWM_DEVICE_FAMILY_9000;
            sc->sc_fwdmasegsz = IWM_FWDMASEGSZ_8000;
            sc->sc_nvm_max_section_size = 32768;
            sc->sc_mqrx_supported = 1;
            sc->support_ldpc = 1;
            sc->non_shared_ant = IWM_ANT_B;
            break;
        case PCI_PRODUCT_INTEL_WL_9560_1:
        case PCI_PRODUCT_INTEL_WL_9560_2:
        case PCI_PRODUCT_INTEL_WL_9560_3:
        case PCI_PRODUCT_INTEL_WL_9560_4:
        case PCI_PRODUCT_INTEL_WL_9560_5:
        case PCI_PRODUCT_INTEL_WL_9560_6:
        case PCI_PRODUCT_INTEL_WL_9462_1:
        case PCI_PRODUCT_INTEL_WL_9462_2:
        case PCI_PRODUCT_INTEL_WL_9462_3:
        case PCI_PRODUCT_INTEL_WL_9462_4:
        //case PCI_PRODUCT_INTEL_WL_9462_5:
        case PCI_PRODUCT_INTEL_WL_9462_6:
        case PCI_PRODUCT_INTEL_WL_9461_1:
        case PCI_PRODUCT_INTEL_WL_9461_2:
        case PCI_PRODUCT_INTEL_WL_9461_3:
        case PCI_PRODUCT_INTEL_WL_9461_4:
            sc->sc_fwname = "iwm-9000-46";
            sc->host_interrupt_operation_mode = 0;
            sc->sc_device_family = IWM_DEVICE_FAMILY_9000;
            sc->sc_fwdmasegsz = IWM_FWDMASEGSZ_8000;
            sc->sc_nvm_max_section_size = 32768;
            sc->sc_mqrx_supported = 1;
            sc->sc_integrated = 1;
            sc->support_ldpc = 1;
            sc->sc_xtal_latency = 650;
            sc->non_shared_ant = IWM_ANT_B;
            break;
        default:
            XYLog("%s: unknown adapter type\n", DEVNAME(sc));
            return false;
    }
    
    /*
     * In the 8000 HW family the format of the 4 bytes of CSR_HW_REV have
     * changed, and now the revision step also includes bit 0-1 (no more
     * "dash" value). To keep hw_rev backwards compatible - we'll store it
     * in the old format.
     */
    if (sc->sc_device_family >= IWM_DEVICE_FAMILY_8000) {
        uint32_t hw_step;
        
        sc->sc_hw_rev = (sc->sc_hw_rev & 0xfff0) |
        (IWM_CSR_HW_REV_STEP(sc->sc_hw_rev << 2) << 2);
        
        if (iwm_prepare_card_hw(sc) != 0) {
            XYLog("%s: could not initialize hardware\n",
                  DEVNAME(sc));
            return false;
        }
        
        /*
         * In order to recognize C step the driver should read the
         * chip version id located at the AUX bus MISC address.
         */
        IWM_SETBITS(sc, IWM_CSR_GP_CNTRL,
                    IWM_CSR_GP_CNTRL_REG_FLAG_INIT_DONE);
        DELAY(2);
        
        err = iwm_poll_bit(sc, IWM_CSR_GP_CNTRL,
                           IWM_CSR_GP_CNTRL_REG_FLAG_MAC_CLOCK_READY,
                           IWM_CSR_GP_CNTRL_REG_FLAG_MAC_CLOCK_READY,
                           25000);
        if (!err) {
            XYLog("%s: Failed to wake up the nic\n", DEVNAME(sc));
            return false;
        }
        
        if (iwm_nic_lock(sc)) {
            hw_step = iwm_read_prph(sc, IWM_WFPM_CTRL_REG);
            hw_step |= IWM_ENABLE_WFPM;
            iwm_write_prph(sc, IWM_WFPM_CTRL_REG, hw_step);
            hw_step = iwm_read_prph(sc, IWM_AUX_MISC_REG);
            hw_step = (hw_step >> IWM_HW_STEP_LOCATION_BITS) & 0xF;
            if (hw_step == 0x3)
                sc->sc_hw_rev = (sc->sc_hw_rev & 0xFFFFFFF3) |
                (IWM_SILICON_C_STEP << 2);
            iwm_nic_unlock(sc);
        } else {
            XYLog("%s: Failed to lock the nic\n", DEVNAME(sc));
            return false;
        }
    }
    
    XYLog("alloc contig\n");
    
    /*
     * Allocate DMA memory for firmware transfers.
     * Must be aligned on a 16-byte boundary.
     */
    err = iwm_dma_contig_alloc(sc->sc_dmat, &sc->fw_dma,
        sc->sc_fwdmasegsz, 16);
    if (err) {
        XYLog("%s: could not allocate memory for firmware\n",
            DEVNAME(sc));
        return false;
    }

    /* Allocate "Keep Warm" page, used internally by the card. */
    err = iwm_dma_contig_alloc(sc->sc_dmat, &sc->kw_dma, 4096, 4096);
    if (err) {
        XYLog("%s: could not allocate keep warm page\n", DEVNAME(sc));
        goto fail1;
    }

    /* Allocate interrupt cause table (ICT).*/
    err = iwm_dma_contig_alloc(sc->sc_dmat, &sc->ict_dma,
        IWM_ICT_SIZE, 1<<IWM_ICT_PADDR_SHIFT);
    if (err) {
        XYLog("%s: could not allocate ICT table\n", DEVNAME(sc));
        goto fail2;
    }

    /* TX scheduler rings must be aligned on a 1KB boundary. */
    err = iwm_dma_contig_alloc(sc->sc_dmat, &sc->sched_dma,
        nitems(sc->txq) * sizeof(struct iwm_agn_scd_bc_tbl), 1024);
    if (err) {
        XYLog("%s: could not allocate TX scheduler rings\n",
            DEVNAME(sc));
        goto fail3;
    }

    for (txq_i = 0; txq_i < nitems(sc->txq); txq_i++) {
        err = iwm_alloc_tx_ring(sc, &sc->txq[txq_i], txq_i);
        if (err) {
            XYLog("%s: could not allocate TX ring %d\n",
                DEVNAME(sc), txq_i);
            goto fail4;
        }
    }

    err = iwm_alloc_rx_ring(sc, &sc->rxq);
    if (err) {
        XYLog("%s: could not allocate RX ring\n", DEVNAME(sc));
        goto fail4;
    }
    
    taskq_init();
    sc->sc_nswq = taskq_create("iwmns", 1, IPL_NET, 0);
    if (sc->sc_nswq == NULL)
        goto fail4;
    
    XYLog("config ieee80211\n");
    
    /* Clear pending interrupts. */
    IWM_WRITE(sc, IWM_CSR_INT, 0xffffffff);
    
    ic->ic_phytype = IEEE80211_T_OFDM;    /* not only, but not used */
    ic->ic_opmode = IEEE80211_M_STA;    /* default to BSS mode */
    ic->ic_state = IEEE80211_S_INIT;
    
    /* Set device capabilities. */
    ic->ic_caps =
    IEEE80211_C_WEP |        /* WEP */
    IEEE80211_C_RSN |        /* WPA/RSN */
    IEEE80211_C_SCANALL |    /* device scans all channels at once */
    IEEE80211_C_SCANALLBAND |    /* device scans all bands at once */
    IEEE80211_C_MONITOR |    /* monitor mode supported */
    IEEE80211_C_SHSLOT |    /* short slot time supported */
    IEEE80211_C_SHPREAMBLE;    /* short preamble supported */
    
    ic->ic_htcaps = IEEE80211_HTCAP_SGI20;
    ic->ic_htcaps |=
    (IEEE80211_HTCAP_SMPS_DIS << IEEE80211_HTCAP_SMPS_SHIFT);
    ic->ic_htcaps |= (IEEE80211_HTCAP_CBW20_40 | IEEE80211_HTCAP_SGI40);
    ic->ic_htxcaps = 0;
    ic->ic_txbfcaps = 0;
    ic->ic_aselcaps = 0;
    ic->ic_ampdu_params = (IEEE80211_AMPDU_PARAM_SS_4 | 0x3 /* 64k */);
    ic->ic_caps |= (IEEE80211_C_QOS | IEEE80211_C_TX_AMPDU | IEEE80211_C_AMSDU_IN_AMPDU);
    ic->ic_caps |= IEEE80211_C_SUPPORTS_VHT_EXT_NSS_BW;
#if 0
    ic->ic_caps |= IEEE80211_C_TX_AMPDU_SETUP_IN_RS;
#endif
    
    ic->ic_sup_rates[IEEE80211_MODE_11A] = ieee80211_std_rateset_11a;
    ic->ic_sup_rates[IEEE80211_MODE_11B] = ieee80211_std_rateset_11b;
    ic->ic_sup_rates[IEEE80211_MODE_11G] = ieee80211_std_rateset_11g;
    
    for (i = 0; i < nitems(sc->sc_phyctxt); i++) {
        sc->sc_phyctxt[i].id = i;
    }
    
    sc->sc_amrr.amrr_min_success_threshold =  1;
    sc->sc_amrr.amrr_max_success_threshold = 15;
    
    /* IBSS channel undefined for now. */
    ic->ic_ibss_chan = &ic->ic_channels[1];
    
    ic->ic_max_rssi = IWM_MAX_DBM - IWM_MIN_DBM;
    
    ifp->if_softc = sc;
    ifp->if_flags = IFF_BROADCAST | IFF_SIMPLEX | IFF_MULTICAST | IFF_DEBUG;
    ifp->if_ioctl = iwm_ioctl;
    ifp->if_start = iwm_start;
    ifp->if_watchdog = iwm_watchdog;
    memcpy(ifp->if_xname, DEVNAME(sc), IFNAMSIZ);
    
    if_attach(ifp);
    ieee80211_ifattach(ifp, getController());
    ieee80211_media_init(ifp);
    
#if NBPFILTER > 0
    iwm_radiotap_attach(sc);
#endif
    timeout_set(&sc->sc_calib_to, iwm_calib_timeout, sc);
    timeout_set(&sc->sc_led_blink_to, iwm_led_blink_timeout, sc);
    for (i = 0; i < nitems(sc->sc_rxba_data); i++) {
        struct iwm_rxba_data *rxba = &sc->sc_rxba_data[i];
        rxba->baid = IWM_RX_REORDER_DATA_INVALID_BAID;
        rxba->sc = sc;
        timeout_set(&rxba->session_timer, iwm_rx_ba_session_expired,
                    rxba);
        timeout_set(&rxba->reorder_buf.reorder_timer,
                    iwm_reorder_timer_expired, &rxba->reorder_buf);
        for (j = 0; j < nitems(rxba->entries); j++)
            ml_init(&rxba->entries[j].frames);
    }
    task_set(&sc->init_task, iwm_init_task, sc, "init_task");
    task_set(&sc->newstate_task, iwm_newstate_task, sc, "newstate_task");
    task_set(&sc->scan_task, iwm_scan_task, sc, "scan_task");
    task_set(&sc->ba_task, iwm_ba_task, sc, "ba_task");
    task_set(&sc->mac_ctxt_task, iwm_mac_ctxt_task, sc, "mac_ctxt_task");
    task_set(&sc->chan_ctxt_task, iwm_chan_ctxt_task, sc, "chan_ctxt_task");
    
    ic->ic_node_alloc = iwm_node_alloc;
    ic->ic_bgscan_start = iwm_bgscan;
    ic->ic_set_key = iwm_set_key;
    ic->ic_delete_key = iwm_delete_key;
    
    /* Override 802.11 state transition machine. */
    sc->sc_newstate = ic->ic_newstate;
    ic->ic_newstate = iwm_newstate;
    ic->ic_updateprot = iwm_updateprot;
    ic->ic_updateslot = iwm_updateslot;
    ic->ic_updateedca = iwm_updateedca;
    ic->ic_updatedtim = iwm_updatedtim;
    ic->ic_ampdu_rx_start = iwm_ampdu_rx_start;
    ic->ic_ampdu_rx_stop = iwm_ampdu_rx_stop;
    ic->ic_ampdu_tx_start = iwm_ampdu_tx_start;
    ic->ic_ampdu_tx_stop = iwm_ampdu_tx_stop;
    ic->ic_update_chw = iwm_update_chw;
    /*
     * We cannot read the MAC address without loading the
     * firmware from disk. Postpone until mountroot is done.
     */
    //    config_mountroot(self, iwm_attach_hook);
    if (iwm_preinit(sc)) {
        goto fail5;
    }
    
    XYLog("attach succeed.\n");
    
    return true;
    
fail5:
    for (i = 0; i < nitems(sc->sc_rxba_data); i++) {
        struct iwm_rxba_data *rxba = &sc->sc_rxba_data[i];
        iwm_clear_reorder_buffer(sc, rxba);
    }
fail4:    while (--txq_i >= 0)
    iwm_free_tx_ring(sc, &sc->txq[txq_i]);
    iwm_free_rx_ring(sc, &sc->rxq);
    iwm_dma_contig_free(&sc->sched_dma);
fail3:    if (sc->ict_dma.vaddr != NULL)
    iwm_dma_contig_free(&sc->ict_dma);
    
fail2:    iwm_dma_contig_free(&sc->kw_dma);
fail1:    iwm_dma_contig_free(&sc->fw_dma);
    XYLog("attach failed.\n");
    return false;
}

#if NBPFILTER > 0
void ItlIwm::
iwm_radiotap_attach(struct iwm_softc *sc)
{
    XYLog("%s\n", __FUNCTION__);
    bpfattach(&sc->sc_drvbpf, &sc->sc_ic.ic_if, DLT_IEEE802_11_RADIO,
              sizeof (struct ieee80211_frame) + IEEE80211_RADIOTAP_HDRLEN);
    
    sc->sc_rxtap_len = sizeof sc->sc_rxtapu;
    sc->sc_rxtap.wr_ihdr.it_len = htole16(sc->sc_rxtap_len);
    sc->sc_rxtap.wr_ihdr.it_present = htole32(IWM_RX_RADIOTAP_PRESENT);
    
    sc->sc_txtap_len = sizeof sc->sc_txtapu;
    sc->sc_txtap.wt_ihdr.it_len = htole16(sc->sc_txtap_len);
    sc->sc_txtap.wt_ihdr.it_present = htole32(IWM_TX_RADIOTAP_PRESENT);
}
#endif

void ItlIwm::
iwm_init_task(void *arg1)
{
    XYLog("%s\n", __FUNCTION__);
    struct iwm_softc *sc = (struct iwm_softc *)arg1;
    ItlIwm *that = container_of(sc, ItlIwm, com);
    struct _ifnet *ifp = &sc->sc_ic.ic_if;
    int s = splnet();
    int generation = sc->sc_generation;
    int fatal = (sc->sc_flags & (IWM_FLAG_HW_ERR | IWM_FLAG_RFKILL));
    
    //    rw_enter_write(&sc->ioctl_rwl);
    if (generation != sc->sc_generation) {
        //        rw_exit(&sc->ioctl_rwl);
        splx(s);
        return;
    }
    
    if (ifp->if_flags & IFF_RUNNING)
        that->iwm_stop(ifp);
    else
        sc->sc_flags &= ~IWM_FLAG_HW_ERR;
    
    if (!fatal && (ifp->if_flags & (IFF_UP | IFF_RUNNING)) == IFF_UP) {
#ifdef AIRPORT_WCL
        int error = that->iwm_init(ifp);
        // One bounded retry for the observed cold-boot firmware DMA timeout.
        // Respect a concurrent power-off/RF kill instead of bringing it back up.
        if ((error == ETIMEDOUT || error == EWOULDBLOCK) && (ifp->if_flags & IFF_UP) &&
            !(sc->sc_flags & (IWM_FLAG_SHUTDOWN | IWM_FLAG_RFKILL | IWM_FLAG_HW_ERR))) {
            XYLog("WCL: retrying firmware initialization after timeout\n");
            error = that->iwm_init(ifp);
        }
        if (error && !(ifp->if_flags & IFF_RUNNING)) {
            sc->sc_ic.ic_wcl_mac_reconfig = false;
            ifp->if_flags &= ~IFF_UP;
            XYLog("WCL: initialization failed %d; activation can be retried\n", error);
            if (sc->sc_ic.ic_event_handler)
                sc->sc_ic.ic_event_handler(&sc->sc_ic, IEEE80211_EVT_DRIVER_STOPPED, NULL);
        }
#else
        that->iwm_init(ifp);
#endif
    }
    
    //    rw_exit(&sc->ioctl_rwl);
    splx(s);
}

void ItlIwm::
iwm_mac_ctxt_task(void *arg)
{
    struct iwm_softc *sc = (struct iwm_softc *)arg;
    ItlIwm *that = container_of(sc, ItlIwm, com);
    struct ieee80211com *ic = &sc->sc_ic;
    struct iwm_node *in = (struct iwm_node *)ic->ic_bss;
    int err, s = splnet();
    
    if (sc->sc_flags & IWM_FLAG_SHUTDOWN ||
        ic->ic_state != IEEE80211_S_RUN ||
        in->in_phyctxt == NULL) {
        //        refcnt_rele_wake(&sc->task_refs);
        splx(s);
        return;
    }
    
    err = that->iwm_mac_ctxt_cmd(sc, in, IWM_FW_CTXT_ACTION_MODIFY, 1);
    if (err)
        printf("%s: failed to update MAC\n", DEVNAME(sc));
    
    that->iwm_unprotect_session(sc, in);
    
    //    refcnt_rele_wake(&sc->task_refs);
    splx(s);
}

void ItlIwm::
iwm_chan_ctxt_task(void *arg)
{
    struct iwm_softc *sc = (struct iwm_softc *)arg;
    struct ieee80211com *ic = &sc->sc_ic;
    struct iwm_node *in = (struct iwm_node *)ic->ic_bss;
    ItlIwm *that = container_of(sc, ItlIwm, com);
    int err, s = splnet();
    
    if (sc->sc_flags & IWM_FLAG_SHUTDOWN ||
        ic->ic_state != IEEE80211_S_RUN ||
        in->in_phyctxt == NULL) {
        //        refcnt_rele_wake(&sc->task_refs);
        splx(s);
        return;
    }
    
    int chains = that->iwm_mimo_enabled(sc) ? 2 : 1;
    err = that->iwm_phy_ctxt_update(sc, in->in_phyctxt, in->in_ni.ni_chan,
                                 chains, chains, 0);
    if (err) {
        XYLog("%s: failed to update PHY\n",
              __FUNCTION__);
        //        refcnt_rele_wake(&sc->task_refs);
        splx(s);
        return;
    }

    rs_drv_rate_update(sc, &in->in_ni, IEEE80211_IS_CHAN_2GHZ(in->in_ni.ni_chan) ? NL80211_BAND_2GHZ : NL80211_BAND_5GHZ, true);
    iwl_mvm_send_lq_cmd(sc, &sc->lq_sta.rs_drv.lq);
    
    //    refcnt_rele_wake(&sc->task_refs);
    splx(s);
}

void ItlIwm::
iwm_ba_task(void *arg)
{
    struct iwm_softc *sc = (struct iwm_softc *)arg;
    ItlIwm *that = container_of(sc, ItlIwm, com);
    struct ieee80211com *ic = &sc->sc_ic;
    struct ieee80211_node *ni = ic->ic_bss;
    int s = splnet();
    int tid, err = 0;
    
    if ((sc->sc_flags & IWM_FLAG_SHUTDOWN) ||
        ic->ic_state != IEEE80211_S_RUN) {
//        refcnt_rele_wake(&sc->task_refs);
        splx(s);
        return;
    }
    
    for (tid = 0; tid < IWM_MAX_TID_COUNT; tid++) {
        if (sc->sc_flags & IWM_FLAG_SHUTDOWN)
            break;
        if (sc->ba_rx.start_tidmask & (1 << tid)) {
            struct ieee80211_rx_ba *ba = &ni->ni_rx_ba[tid];
            err = that->iwm_sta_rx_agg(sc, ni, tid,  ba->ba_winstart,
                           ba->ba_winsize, ba->ba_timeout_val, 1);
            sc->ba_rx.start_tidmask &= ~(1 << tid);
        } else if (sc->ba_rx.stop_tidmask & (1 << tid)) {
            err = that->iwm_sta_rx_agg(sc, ni, tid, 0, 0, 0, 0);
            sc->ba_rx.stop_tidmask &= ~(1 << tid);
        }
    }
    
    // A receive session's error says nothing about the send sessions. One left unopened here is not asked for again.
    for (tid = 0; tid < IWM_MAX_TID_COUNT; tid++) {
        if (sc->sc_flags & IWM_FLAG_SHUTDOWN)
            break;
        struct ieee80211_tx_ba *ba = &ni->ni_tx_ba[tid];
        int qid = IWM_FIRST_AGG_TX_QUEUE + tid;
        struct iwm_tx_ring *ring = &sc->txq[qid];
        struct iwm_tx_ba *tx_ba;
        uint16_t ssn = ba->ba_winstart;
        if (sc->ba_tx.start_tidmask & (1 << tid)) {
            uint8_t fifo = iwm_ac_to_tx_fifo[tid_to_mac80211_ac[tid]];

            XYLog("%s tx_start ssn=%d, tid=%d scd_queue=%d\n", __FUNCTION__, ssn, tid, qid);

            if (!that->iwm_nic_lock(sc))
                goto out;
            if (that->iwm_enable_txq(sc, IWM_STATION_ID, qid, fifo, ssn, tid, 1))
                goto out;
            /*
             * If iwm_enable_txq() employed the SCD hardware bug
             * workaround we must skip the frame with seqnum SSN.
             */
            if (IWM_AGG_SSN_TO_TXQ_IDX(ring->cur) !=
                IWM_AGG_SSN_TO_TXQ_IDX(ssn)) {
                ssn = (ssn + 1) & 0xfff;
                ieee80211_output_ba_move_window(ic, ni, tid, ssn);
                ni->ni_qos_txseqs[tid] = ssn;
            }
            if (that->iwm_add_sta_cmd(sc, (struct iwm_node *)ni, 1, IWM_STA_MODIFY_QUEUES))
                goto out;

            sc->agg_tid_disable &= ~(1 << tid);
            sc->agg_queue_mask |= (1 << qid);
            sc->sc_tx_ba[tid].wn = (iwm_node *)ni;
            ba->ba_bitmap = 0;
            if (!that->iwm_sta_tx_agg(sc, ni, tid, 0, ssn, 1)) {
                ieee80211_addba_resp_accept(ic, ni, tid);

                XYLog("Tx aggregation enabled on ra = %s tid = %d\n",
                         ether_sprintf(ni->ni_macaddr), tid);

                iwl_mvm_rs_set_agg_limit(sc, LINK_QUAL_AGG_FRAME_LIMIT_DEF);
            } else {
            out:
                ieee80211_addba_resp_refuse(ic, ni, tid,
                                            IEEE80211_STATUS_UNSPECIFIED);
            }
            that->iwm_nic_unlock(sc);
            sc->ba_tx.start_tidmask &= ~(1 << tid);
        } else if (sc->ba_tx.stop_tidmask & (1 << tid)) {
            err = that->iwm_sta_tx_agg(sc, ni, tid, 0, 0, 0);
            if (err) {
                /* DMA ownership is unknown: let reset stop the hardware first. */
                task_add(systq, &sc->init_task);
                break;
            }
            that->iwm_ampdu_txq_advance(sc, ring, -1);
            that->iwm_clear_oactive(sc, ring);
            /* In DQA-mode the queue isn't removed on agg termination */
            tx_ba = &sc->sc_tx_ba[tid];
            tx_ba->wn = NULL;
            tx_ba->lq_color = 0;
            tx_ba->rate_n_flags = 0;
            tx_ba->tpt_meas_start = 0;
            tx_ba->tx_count = 0;
            tx_ba->tx_count_last = 0;
            tx_ba->tx_time = 0;
            ba->ba_bitmap = 0;
            sc->ba_tx.stop_tidmask &= ~(1 << tid);
        }
    }
    
    //    refcnt_rele_wake(&sc->task_refs);
    splx(s);
}

int ItlIwm::
iwm_resume(struct iwm_softc *sc)
{
    XYLog("%s\n", __FUNCTION__);
    pcireg_t reg;
    
    /* Clear device-specific "PCI retry timeout" register (41h). */
    reg = pci_conf_read(sc->sc_pct, sc->sc_pcitag, 0x40);
    pci_conf_write(sc->sc_pct, sc->sc_pcitag, 0x40, reg & ~0xff00);
    
    if (!sc->sc_msix) {
        /* Hardware bug workaround. */
        reg = pci_conf_read(sc->sc_pct, sc->sc_pcitag,
                            PCI_COMMAND_STATUS_REG);
        if (reg & PCI_COMMAND_INTERRUPT_DISABLE)
            reg &= ~PCI_COMMAND_INTERRUPT_DISABLE;
        pci_conf_write(sc->sc_pct, sc->sc_pcitag,
                       PCI_COMMAND_STATUS_REG, reg);
    }

    iwm_enable_rfkill_int(sc);
    iwm_check_rfkill(sc);

    return iwm_prepare_card_hw(sc);
}

void ItlIwm::
iwm_add_task(struct iwm_softc *sc, struct taskq *taskq, struct task *task)
{
    int s = splnet();
    
    if (sc->sc_flags & IWM_FLAG_SHUTDOWN) {
        splx(s);
        return;
    }
    
    //    refcnt_take(&sc->task_refs);
    if (!task_add(taskq, task)) {
        //        refcnt_rele_wake(&sc->task_refs);
    }
    splx(s);
}

void ItlIwm::
iwm_del_task(struct iwm_softc *sc, struct taskq *taskq, struct task *task)
{
    if (task_del(taskq, task)) {
        //        refcnt_rele(&sc->task_refs);
    }
}

int ItlIwm::
iwm_activate(struct iwm_softc *sc, int act)
{
    struct _ifnet *ifp = &sc->sc_ic.ic_if;
    int err = 0;
    
    switch (act) {
        case DVACT_QUIESCE:
            if (ifp->if_flags & IFF_RUNNING) {
                //                rw_enter_write(&sc->ioctl_rwl);
                iwm_stop(ifp);
                //                rw_exit(&sc->ioctl_rwl);
            }
            break;
        case DVACT_RESUME:
            err = iwm_resume(sc);
            if (err)
                XYLog("%s: could not initialize hardware\n",
                      DEVNAME(sc));
            break;
        case DVACT_WAKEUP:
            /* Hardware should be up at this point. */
            if (iwm_set_hw_ready(sc))
                task_add(systq, &sc->init_task);
            break;
    }
    
    return 0;
}
