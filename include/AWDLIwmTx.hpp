// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <stdint.h>
#include <AWDLChannels.hpp>
#include <AWDLDataFrame.hpp>
#include <AWDLFrameParser.hpp>

namespace ItlAWDL {

enum class IwmTxFrame { Invalid, Action, GroupData, UnicastData };

// The shared-channel sender can advertise any fixed, non-DFS AWDL schedule
// channel supported by our frame encoder. The off-channel ROC path applies
// its narrower firmware/social-channel mask separately.
inline bool iwmSharedScheduleChannel(uint8_t channel)
{
    return fixedScheduleChannel(channel);
}

// Keep unicast retries inside one advertised AWDL channel slot, but allow more
// than one hardware attempt when the peer is briefly busy. The host separately
// checks this lifetime against the ROC and slot boundary before posting.
constexpr unsigned iwmRocUnicastRetryLimit = 4;
constexpr uint32_t iwmRocUnicastLifetimeUS = 8000;
constexpr uint32_t iwmRocOtherLifetimeUS = 2000;

constexpr unsigned iwmTxResponseStatus(uint16_t rawStatus)
{
    return rawStatus & 0xff;
}

constexpr unsigned iwmTxResponseTryCount(uint16_t rawStatus)
{
    return (rawStatus >> 12) & 0x0f;
}

// Only frames built by the native interface, using the programmed listener address.
inline IwmTxFrame classifyIwmTx(const uint8_t *frame, size_t length, const uint8_t *address)
{
    if (!frame || !address || length < 24)
        return IwmTxFrame::Invalid;
    bool haveAddress = false;
    for (unsigned i = 0; i < 6; ++i) {
        if (frame[10 + i] != address[i])
            return IwmTxFrame::Invalid;
        haveAddress |= address[i] != 0;
    }
    if (!haveAddress || (address[0] & 1))
        return IwmTxFrame::Invalid;

    if (frame[0] == 0xd0) {
        // Block Ack action frames (category 3) carry no AWDL sync element, but
        // they are ordinary management frames for rate and antenna purposes.
        if (length >= 26 && frame[24] == 3)
            return IwmTxFrame::Action;
        ActionFrame action{};
        return parseAction(frame, length, &action) == ParseResult::Valid && action.hasSync
            ? IwmTxFrame::Action : IwmTxFrame::Invalid;
    }
    if (frame[0] != 0x08)
        return IwmTxFrame::Invalid;
    DataFrameView data{};
    if (parseDataFrame(frame, length, false, &data) != ParseResult::Valid)
        return IwmTxFrame::Invalid;
    return (frame[4] & 1) ? IwmTxFrame::GroupData : IwmTxFrame::UnicastData;
}

// Pick one firmware- and NVM-supported chain. The non-shared Bluetooth chain
// is preferred when coexistence requests it and that chain exists on the card.
constexpr uint8_t iwmTxAntenna(uint8_t valid, uint8_t preferred)
{
    const uint8_t allowed = valid & 0x07;
    const uint8_t choice = (allowed & preferred) ? (allowed & preferred) : allowed;
    return uint8_t(choice & -int(choice));
}

constexpr unsigned iwmTxLegacyMbps(IwmTxFrame kind, bool fastUnicast = true)
{
    switch (kind) {
    case IwmTxFrame::Action:
    case IwmTxFrame::GroupData:
        return 6;
    case IwmTxFrame::UnicastData:
        return fastUnicast ? 24 : 6;
    case IwmTxFrame::Invalid:
        return 0;
    }
    return 0;
}

} // namespace ItlAWDL
