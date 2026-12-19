// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

namespace ItlIwmAWDL {

constexpr bool target(unsigned vendor, unsigned device, unsigned subvendor, unsigned subsystem)
{
    return vendor == 0x8086 && device == 0x9df0 && subvendor == 0x8086 && subsystem == 0x0264;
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

}
