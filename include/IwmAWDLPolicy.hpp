// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

namespace ItlIwmAWDL {

enum class Profile { Unsupported, MQ9000, Legacy8000 };

// Use the hardware family already identified by iwm_attach().
constexpr Profile profile(bool family8000, bool family9000)
{
    if (family8000 == family9000)
        return Profile::Unsupported;
    return family8000 ? Profile::Legacy8000 : Profile::MQ9000;
}

// Pair known firmware images and releases with their RX descriptor path.
// 8265 and 9260 eligibility is experimental, pending hardware validation.
inline bool firmwareMatches(Profile p, const char *image, const char *release)
{
    if (!image || !release)
        return false;
    if (p == Profile::Legacy8000)
        return (!__builtin_strcmp(image, "iwm-8000C-36") ||
                !__builtin_strcmp(image, "iwm-8265-36")) && !__builtin_strcmp(release, "36.ca7b901d.0");
    return p == Profile::MQ9000 && (!__builtin_strcmp(image, "iwm-9000-46") ||
        !__builtin_strcmp(image, "iwm-9260-46")) &&
        !__builtin_strcmp(release, "46.4e1ceb39.0");
}

constexpr bool capabilitiesMatch(Profile p, bool family8000, bool mq, bool dqa)
{
    return dqa && ((p == Profile::MQ9000 && !family8000 && mq) ||
                   (p == Profile::Legacy8000 && family8000 && !mq));
}

constexpr bool channelPermitted(unsigned channel, unsigned associated, bool valid, bool activeScan,
                                bool radar, bool hostActive, bool passive, bool noAdhoc)
{
    // ACTIVE controls initiating scans. A currently associated infrastructure
    // link is sufficient for same-channel AWDL, but never overrides SKU/geo
    // validity, radar restrictions, or an explicit no-adhoc host restriction.
    const bool onAssociatedChannel = channel != 0 && channel == associated;
    return channel != 0 && valid && !radar && hostActive && !noAdhoc &&
        (onAssociatedChannel || (activeScan && !passive));
}

constexpr bool sharedChannel(unsigned station, unsigned phy, bool permitted)
{
    return station != 0 && station == phy && permitted;
}

constexpr bool promiscuousDataRx(bool awdlEnabled, bool explicitRxArgument)
{
    return awdlEnabled && explicitRxArgument;
}

constexpr unsigned long long settleUS = 5000000;

// Grace period before tearing down the dual-PHY secondary binding after
// macOS turns AWDL off (setAWDL_SYNC_ENABLED 0). Absorbs brief 0 -> 1
// mode-switch glitches without thrashing firmware contexts.
constexpr unsigned long long multiOffGraceUS = 2000000;

enum class MultiOffAction { Keep, WaitGrace, Park };

// Decide whether a dual-PHY listener should stay active, wait out its
// grace period, or park (unbinding phyctxt[1] so firmware DYNAMIC_QUOTA
// gives 100% airtime back to the station on en0).
constexpr MultiOffAction multiOffDecision(bool honorOff, bool wantMulti, bool syncOn,
                                          bool bound, bool dataRecent,
                                          unsigned long long nowUS,
                                          unsigned long long offSinceUS,
                                          unsigned long long graceUS = multiOffGraceUS)
{
    if (!honorOff || !wantMulti || syncOn)
        return MultiOffAction::Keep;
    if (!bound)
        return MultiOffAction::Park;
    if (dataRecent)
        return MultiOffAction::WaitGrace;
    if (offSinceUS && nowUS >= offSinceUS && nowUS - offSinceUS >= graceUS)
        return MultiOffAction::Park;
    return MultiOffAction::WaitGrace;
}

constexpr bool isSocialChannel(unsigned channel)
{
    return channel == 6 || channel == 44 || channel == 149;
}

// First channel of the 80 MHz block a 5 GHz channel belongs to (36-48 or 149-161); 0 otherwise.
constexpr unsigned block80First(unsigned channel)
{
    if (channel >= 149 && channel <= 161 && (channel - 149) % 4 == 0)
        return 149;
    if (channel >= 36 && channel <= 48 && (channel - 36) % 4 == 0)
        return 36;
    return 0;
}

// True when a secondary AWDL PHY on `ownChannel` at 80 MHz would overlap the station's
// channel block (same 80 MHz block on a different primary, or inside a 160 MHz station block).
constexpr bool multiChannelOverlapsStation(unsigned ownChannel, unsigned stationChannel,
                                           bool stationIs160)
{
    if (!ownChannel || !stationChannel)
        return false;
    if (ownChannel == stationChannel)
        return true;
    const unsigned ownBlock = block80First(ownChannel);
    const unsigned staBlock = block80First(stationChannel);
    if (ownBlock && ownBlock == staBlock)
        return true;
    if (stationIs160) {
        if (ownChannel >= 36 && ownChannel <= 64 && stationChannel >= 36 && stationChannel <= 64)
            return true;
        if (ownChannel >= 100 && ownChannel <= 128 && stationChannel >= 100 && stationChannel <= 128)
            return true;
    }
    return false;
}

// Choose 80 MHz vs 20 MHz for the secondary AWDL PHY context (-itlawdliwmmulti).
constexpr bool multiPickWidth80(unsigned ownChannel, unsigned stationChannel, bool stationIs160,
                                bool wantVht80, bool force20, bool wide80Failed)
{
    return wantVht80 && !force20 && !wide80Failed &&
        (ownChannel == 149 || ownChannel == 44) &&
        !multiChannelOverlapsStation(ownChannel, stationChannel, stationIs160);
}

// VHT control-channel position (IWM_PHY_VHT_CTRL_POS_*) for a standalone/multi-PHY
// channel without reading ic_bss->ni_chan or mutating ic_channels[].
// Values match IWM_PHY_VHT_CTRL_POS_{1_BELOW=0, 2_BELOW=1, 1_ABOVE=4, 2_ABOVE=5}.
constexpr unsigned multiCtrlPos(unsigned channel, bool width80)
{
    if (!width80)
        return 0; // IWM_PHY_VHT_CTRL_POS_1_BELOW
    switch (channel) {
        case 149:
        case 36:
            return 1; // IWM_PHY_VHT_CTRL_POS_2_BELOW
        case 153:
        case 40:
            return 0; // IWM_PHY_VHT_CTRL_POS_1_BELOW
        case 157:
        case 44:
            return 4; // IWM_PHY_VHT_CTRL_POS_1_ABOVE
        case 161:
        case 48:
            return 5; // IWM_PHY_VHT_CTRL_POS_2_ABOVE
        default:
            return 0; // IWM_PHY_VHT_CTRL_POS_1_BELOW
    }
}

}
