// SPDX-License-Identifier: GPL-2.0-or-later
// Same-channel iwm receive policy, following ItlIwx and watson-a's AC 3168 port.
#pragma once
#include <AWDLDataFrame.hpp>
#include <AWDLFrameParser.hpp>
#include <string.h>

namespace ItlAWDL {

constexpr size_t kIwmRxFcsBytes = 4;
constexpr uint8_t kIwmRxAwdlListenerMacId = 1;
constexpr uint8_t kIwmRxAwdlBssid[] = {0x00, 0x25, 0x00, 0xff, 0x94, 0x73};

enum class IwmRxKind { Station, WrongChannel, WrongAddress, Malformed, Action, Data };

struct IwmRxFrame {
    IwmRxKind kind;
    size_t length;
    ParseResult actionResult;
    uint8_t actionCategory;
    uint8_t actionSubtype;
    bool actionCandidate;

    IwmRxFrame(IwmRxKind frameKind, size_t frameLength,
               ParseResult parseResult = ParseResult::NotAWDL,
               uint8_t category = 0xff, uint8_t subtype = 0xff,
               bool candidate = false)
        : kind(frameKind), length(frameLength), actionResult(parseResult),
          actionCategory(category), actionSubtype(subtype), actionCandidate(candidate) {}
};

inline bool isIwmAwdlListenerContext(uint8_t macContext)
{
    return macContext & (uint8_t(1) << kIwmRxAwdlListenerMacId);
}

inline bool isIwmMacContext(uint8_t macContext, uint8_t macId)
{
    return macId < 8 && (macContext & (uint8_t(1) << macId));
}

// The firmware's listener PROMISC filter sees infrastructure data on the
// shared PHY too. Consume its non-AWDL copies here so only the station MAC
// context can feed ordinary Wi-Fi data to net80211.
inline bool dropNonAwdlDataFromListener(const uint8_t *frame, size_t length,
                                        uint8_t macContext, uint8_t stationMacId = 0)
{
    // The descriptor is a context bitmask. If the station context also matched,
    // preserve the frame for normal Wi-Fi even when the promiscuous listener bit is set.
    return isIwmAwdlListenerContext(macContext) && !isIwmMacContext(macContext, stationMacId) &&
        frame && length >= 24 &&
        (frame[0] & 0x0c) == 0x08 && memcmp(frame + 16, kIwmRxAwdlBssid, sizeof(kIwmRxAwdlBssid));
}

// The firmware's listener context enables IWM_MAC_FILTER_IN_CONTROL_AND_MGMT
// on the shared PHY, so it also receives non-AWDL management and control frames
// (such as neighbor beacons and probe requests/responses) on the same channel.
// Drop them before net80211 and rate control when not scanning so they cannot
// overwrite the associated station's ni_rssi, sequence tracking, or last_rssi.
inline bool dropNonAwdlMgmtOrCtrlFromListener(const uint8_t *frame, size_t length,
                                              uint8_t macContext, uint8_t stationMacId = 0,
                                              const uint8_t *associatedBssid = nullptr)
{
    if (!frame || length < 10)
        return false;
    const uint8_t type = frame[0] & 0x0c;
    const bool listenerOnly = isIwmAwdlListenerContext(macContext) &&
        !isIwmMacContext(macContext, stationMacId);
    if (type == 0x04) // Control frame matched only by the listener context.
        return listenerOnly;
    if (type != 0x00 || length < 24)
        return false;
    // Preserve AWDL-BSSID management frames (AWDL sync/MI and AWDL ADDBA).
    if (!memcmp(frame + 16, kIwmRxAwdlBssid, sizeof(kIwmRxAwdlBssid)))
        return false;
    // Preserve management frames from the currently associated AP.
    if (associatedBssid && !memcmp(frame + 16, associatedBssid, 6))
        return false;
    // Drop non-AWDL management frames matched only by the listener context, or
    // any foreign-BSSID management frame while associated on the shared PHY.
    return listenerOnly || associatedBssid != nullptr;
}

// The firmware reports an MPDU without its FCS. A frame with DS bits set has
// an address 3 whose meaning can differ from BSSID, so leave it to net80211.
inline IwmRxFrame inspectIwmRx(const uint8_t *frame, size_t length, unsigned channel,
                              unsigned listenerChannel, const uint8_t *localAddress)
{
    const uint8_t zeroAddress[6] = {};
    if (!frame || length < 24 || (frame[0] & 0x03) || (frame[1] & 0x03) ||
        ((frame[0] & 0x0c) != 0x00 && (frame[0] & 0x0c) != 0x08) ||
        memcmp(frame + 16, kIwmRxAwdlBssid, sizeof(kIwmRxAwdlBssid)))
        return {IwmRxKind::Station, 0};
    if (!listenerChannel || channel != listenerChannel)
        return {IwmRxKind::WrongChannel, 0};

    const uint8_t *destination = frame + 4;
    const uint8_t *source = frame + 10;
    if (!localAddress || !memcmp(source, localAddress, 6) || (source[0] & 1) ||
        !memcmp(source, zeroAddress, 6) || !memcmp(destination, zeroAddress, 6) ||
        (!(destination[0] & 1) && memcmp(destination, localAddress, 6)))
        return {IwmRxKind::WrongAddress, 0};

    if (frame[0] == 0xd0) {
        const size_t unpadded = trimZeroPadding(frame, length);
        ActionFrame action;
        const ParseResult result = parseAction(frame, unpadded, &action);
        if (result == ParseResult::Valid)
            return {IwmRxKind::Action, unpadded};
        const uint8_t category = length > 24 ? frame[24] : uint8_t(0xff);
        const bool awdlVendorAction = category == 0x7f && length > 27 &&
            frame[25] == 0x00 && frame[26] == 0x17 && frame[27] == 0xf2;
        const uint8_t subtype = awdlVendorAction && length > 30 ? frame[30] : uint8_t(0xff);
        // A shared BSSID can also carry ordinary 802.11 action frames such as
        // Block Ack ADDBA. Let net80211 handle those instead of consuming them
        // as malformed AWDL traffic. During ROC the caller still filters them.
        if (result == ParseResult::NotAWDL)
            return {IwmRxKind::Station, 0, result, category, subtype, true};
        return {IwmRxKind::Malformed, 0, result,
                category, subtype, true};
    } else if ((frame[0] & 0x0c) == 0x08) {
        DataFrameView data;
        if (parseDataFrame(frame, length, false, &data) == ParseResult::Valid)
            return {IwmRxKind::Data, length};
    }
    return {IwmRxKind::Malformed, 0};
}

// The native hand-off expects a contiguous monitor-style span, with no
// radiotap header and a synthetic FCS after the validated frame bytes.
inline bool copyIwmRxForNative(const uint8_t *frame, size_t length, uint8_t *out, size_t capacity)
{
    if (!frame || !out || length < 24 || length > capacity || capacity - length < kIwmRxFcsBytes)
        return false;
    memcpy(out, frame, length);
    memset(out + length, 0, kIwmRxFcsBytes);
    return true;
}

// As in ItlIwx, data is handed off only after hearing a valid action from the
// same peer. The caller clears this cache whenever the listener is retired.
struct IwmRxPeers {
    static constexpr uint64_t kLifetimeNs = 60000000000ULL;
    struct Peer {
        uint8_t address[6];
        uint64_t heardNs;
    } peers[8];

    void heard(const uint8_t *address, uint64_t nowNs)
    {
        Peer *oldest = &peers[0];
        for (auto &peer : peers) {
            if (peer.heardNs && !memcmp(peer.address, address, 6)) {
                peer.heardNs = nowNs;
                return;
            }
            if (peer.heardNs < oldest->heardNs)
                oldest = &peer;
        }
        memcpy(oldest->address, address, 6);
        oldest->heardNs = nowNs;
    }

    bool known(const uint8_t *address, uint64_t nowNs) const
    {
        for (const auto &peer : peers)
            if (peer.heardNs && peer.heardNs <= nowNs && nowNs - peer.heardNs < kLifetimeNs &&
                !memcmp(peer.address, address, 6))
                return true;
        return false;
    }
};

} // namespace ItlAWDL
