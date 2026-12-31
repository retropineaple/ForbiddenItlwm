// SPDX-License-Identifier: GPL-2.0-or-later
#include <AWDLIwmReceive.hpp>
#include <AWDLBlockAck.hpp>
#include <IwmAWDLPolicy.hpp>
#include <cassert>
#include <cstdio>

static void checkProfiles()
{
    using namespace ItlIwmAWDL;
    constexpr auto legacy = profile(true, false);
    constexpr auto mq = profile(false, true);
    assert(legacy == Profile::Legacy8000);
    assert(mq == Profile::MQ9000);
    assert(profile(false, false) == Profile::Unsupported);
    assert(profile(true, true) == Profile::Unsupported);
    assert(firmwareMatches(legacy, "iwm-8000C-36", "36.ca7b901d.0"));
    assert(firmwareMatches(mq, "iwm-9000-46", "46.4e1ceb39.0"));
    assert(!firmwareMatches(legacy, "iwm-9000-46", "46.4e1ceb39.0"));
    assert(!firmwareMatches(mq, "iwm-8000C-36", "36.ca7b901d.0"));
    assert(firmwareMatches(legacy, "iwm-8265-36", "36.ca7b901d.0"));
    assert(firmwareMatches(mq, "iwm-9260-46", "46.4e1ceb39.0"));

    // Reject cross-family firmware and unexpected releases.
    assert(!firmwareMatches(mq, "iwm-8265-36", "36.ca7b901d.0"));
    assert(!firmwareMatches(legacy, "iwm-9260-46", "46.4e1ceb39.0"));
    assert(!firmwareMatches(legacy, "iwm-8265-36", "36.ca7b901d.1"));
    assert(!firmwareMatches(mq, "iwm-9260-46", "46.4e1ceb39.1"));
    assert(!firmwareMatches(mq, "iwm-9000-46", "46.4e1ceb39.1"));

    // Unknown images, older families and incomplete metadata.
    assert(!firmwareMatches(legacy, "iwm-7265-17", "36.ca7b901d.0"));
    assert(!firmwareMatches(mq, "iwm-unknown-46", "46.4e1ceb39.0"));
    assert(!firmwareMatches(Profile::Unsupported, "iwm-9000-46", "46.4e1ceb39.0"));
    assert(!firmwareMatches(legacy, nullptr, "36.ca7b901d.0"));
    assert(!firmwareMatches(mq, "iwm-9000-46", nullptr));
    assert(!firmwareMatches(legacy, "iwm-8000C-36", "36.ca7b901d.1"));
    assert(!firmwareMatches(legacy, nullptr, nullptr));
    for (unsigned bits = 0; bits < 8; ++bits) {
        bool fam = bits & 1, multi = bits & 2, dqa = bits & 4;
        assert(capabilitiesMatch(legacy, fam, multi, dqa) == (fam && !multi && dqa));
        assert(capabilitiesMatch(mq, fam, multi, dqa) == (!fam && multi && dqa));
        assert(!capabilitiesMatch(Profile::Unsupported, fam, multi, dqa));
    }
}

int main()
{
    checkProfiles();
    using namespace ItlAWDL;
    constexpr unsigned channel = 149;
    const uint8_t ours[6] = {2, 1, 2, 3, 4, 5};
    const uint8_t peer[6] = {2, 6, 7, 8, 9, 10};
    const uint8_t other[6] = {2, 11, 12, 13, 14, 15};
    const uint8_t bssid[6] = {0, 0x25, 0, 0xff, 0x94, 0x73};
    size_t length = 0;
    uint8_t action[128] = {};
    assert(buildTransportProbe(peer, 100, action, sizeof(action), &length) == BuildResult::Ready);
    // Use an otherwise valid TLV with a zero final payload byte. The known tail
    // quirk must not shorten the body of that TLV.
    action[length++] = 21;
    action[length++] = 1;
    action[length++] = 0;
    action[length++] = 0;
    auto classify = [&](const uint8_t *bytes, size_t count) {
        return inspectIwmRx(bytes, count, channel, channel, ours);
    };
    assert(classify(action, length).kind == IwmRxKind::Action);
    assert(classify(action, length).length == length);
    assert(classify(action, length + 8).length == length);
    assert(!classify(action, length).actionCandidate);
    assert(inspectIwmRx(action, length, 44, channel, ours).kind == IwmRxKind::WrongChannel);
    assert(inspectIwmRx(action, length, 0, 0, ours).kind == IwmRxKind::WrongChannel);
    action[length + 7] = 1;
    assert(classify(action, length + 8).kind == IwmRxKind::Malformed);
    action[length + 7] = 0;
    for (size_t shortLength = 0; shortLength < 40; ++shortLength)
        assert(classify(action, shortLength).kind != IwmRxKind::Action);
    memcpy(action + 4, other, 6);
    assert(classify(action, length).kind == IwmRxKind::WrongAddress);
    memcpy(action + 4, ours, 6);
    memcpy(action + 10, ours, 6);
    assert(classify(action, length).kind == IwmRxKind::WrongAddress);
    memcpy(action + 10, peer, 6);
    action[1] = 0x40;
    auto protectedAction = classify(action, length);
    assert(protectedAction.kind == IwmRxKind::Malformed && protectedAction.actionCandidate);
    assert(protectedAction.actionResult == ParseResult::Unsupported);
    action[1] = 0;
    action[30] = 1; // Unknown AWDL subtype must be diagnosed, not accepted as PSF/MI.
    auto unknownSubtype = classify(action, length);
    assert(unknownSubtype.kind == IwmRxKind::Malformed && unknownSubtype.actionCandidate);
    assert(unknownSubtype.actionResult == ParseResult::Unsupported && unknownSubtype.actionSubtype == 1);
    action[30] = 3;
    action[24] = 0x7e; // Same AWDL BSSID, unexpected action category.
    auto unknownCategory = classify(action, length);
    assert(unknownCategory.kind == IwmRxKind::Station && unknownCategory.actionCandidate);
    assert(unknownCategory.actionResult == ParseResult::NotAWDL && unknownCategory.actionCategory == 0x7e);
    action[24] = 0x7f;

    // Captured while AirDrop discovery worked but transfers stalled. This is
    // a regular ADDBA request using the shared AWDL BSSID and must continue to
    // net80211 for its normal Block Ack setup.
    const uint8_t addba[] = {
        0xd0, 0x00, 0x30, 0x00, 0x1e, 0x91, 0x73, 0xad, 0xbf, 0xa5,
        0x56, 0x68, 0x39, 0x34, 0xd7, 0x68, 0x00, 0x25, 0x00, 0xff,
        0x94, 0x73, 0xe0, 0xff, 0x03, 0x00, 0xc4, 0x03, 0x10, 0x00,
        0x00, 0x00, 0x00
    };
    const auto addbaFrame = inspectIwmRx(addba, sizeof(addba), channel, channel, addba + 4);
    assert(addbaFrame.kind == IwmRxKind::Station && addbaFrame.actionCandidate);
    assert(addbaFrame.actionResult == ParseResult::NotAWDL && addbaFrame.actionCategory == 3);
    assert(addbaFrame.actionSubtype == 0xff);
    AddbaRequest request{};
    assert(parseAddbaRequest(addba, sizeof(addba), addba + 4, &request));
    assert(request.token == 0xc4 && request.tid == 0 && request.immediate && request.amsdu);
    assert(request.window == 64 && request.ssn == 0);

    uint8_t saved[sizeof(action)];
    memcpy(saved, action, sizeof(action));
    uint8_t monitor[128];
    memset(monitor, 0xa5, sizeof(monitor));
    assert(!copyIwmRxForNative(action, length, monitor, length + 3));
    for (auto byte : monitor)
        assert(byte == 0xa5);
    assert(copyIwmRxForNative(action, length, monitor, length + 4));
    assert(!memcmp(monitor, action, length));
    for (size_t i = length; i < length + kIwmRxFcsBytes; ++i)
        assert(monitor[i] == 0);
    assert(monitor[length + kIwmRxFcsBytes] == 0xa5);
    assert(!memcmp(saved, action, sizeof(action)));
    size_t unframed = 0;
    ActionFrame decoded;
    assert(parseCapturedAction(monitor, length + 4, true, &decoded, &unframed) == ParseResult::Valid);
    assert(unframed == length);

    uint8_t data[128] = {0x88};
    uint8_t ipv6[40] = {0x60};
    memcpy(data + 4, ours, 6);
    memcpy(data + 10, peer, 6);
    memcpy(data + 16, bssid, 6);
    size_t payload = 0;
    assert(buildIPv6DataPayload(ipv6, sizeof(ipv6), 5, data + 26, sizeof(data) - 26, &payload) ==
           BuildResult::Ready);
    const size_t dataLength = 26 + payload;
    assert(classify(data, dataLength).kind == IwmRxKind::Data);
    assert(classify(data, dataLength - 1).kind == IwmRxKind::Malformed);
    constexpr uint8_t stationMask = 1U << 0;
    constexpr uint8_t listenerMask = 1U << kIwmRxAwdlListenerMacId;
    assert(isIwmAwdlListenerContext(listenerMask));
    assert(isIwmAwdlListenerContext(stationMask | listenerMask));
    assert(!isIwmAwdlListenerContext(0));
    assert(!isIwmAwdlListenerContext(stationMask));
    assert(isIwmMacContext(1U << 2, 2));
    assert(!isIwmMacContext(1U << 2, 1));
    assert(!dropNonAwdlDataFromListener(data, dataLength, listenerMask));
    uint8_t infrastructure[128];
    memcpy(infrastructure, data, dataLength);
    memset(infrastructure + 16, 0x22, 6);
    assert(dropNonAwdlDataFromListener(infrastructure, dataLength, listenerMask));
    assert(!dropNonAwdlDataFromListener(infrastructure, dataLength, stationMask | listenerMask));
    assert(!dropNonAwdlDataFromListener(infrastructure, dataLength, stationMask));
    assert(!dropNonAwdlDataFromListener(infrastructure, dataLength, 0));
    assert(!dropNonAwdlDataFromListener(infrastructure, dataLength,
                                        listenerMask | (1U << 2), 2));
    infrastructure[0] = 0xd0; // management remains available for ADDBA and other station handling
    assert(!dropNonAwdlDataFromListener(infrastructure, dataLength, kIwmRxAwdlListenerMacId));

    // Non-AWDL management and control frames from the shared-PHY listener must
    // be dropped so neighbor AP beacons/probes cannot overwrite ni_rssi or
    // rate-control last_rssi, while associated-AP and AWDL frames are kept.
    const uint8_t apBssid[6] = {0x02, 0x11, 0x22, 0x33, 0x44, 0x55};
    uint8_t neighborBeacon[64] = {0x80};
    memset(neighborBeacon + 4, 0xff, 6);
    memset(neighborBeacon + 10, 0x33, 6);
    memset(neighborBeacon + 16, 0x33, 6);
    assert(dropNonAwdlMgmtOrCtrlFromListener(neighborBeacon, sizeof(neighborBeacon), listenerMask));
    assert(dropNonAwdlMgmtOrCtrlFromListener(neighborBeacon, sizeof(neighborBeacon),
                                             stationMask | listenerMask, 0, apBssid));
    assert(dropNonAwdlMgmtOrCtrlFromListener(neighborBeacon, sizeof(neighborBeacon),
                                             0xff, 0, apBssid));
    assert(!dropNonAwdlMgmtOrCtrlFromListener(neighborBeacon, sizeof(neighborBeacon),
                                              stationMask, 0, nullptr));

    uint8_t probeReq[48] = {0x40};
    memset(probeReq + 4, 0xff, 6);
    memset(probeReq + 10, 0x44, 6);
    memset(probeReq + 16, 0xff, 6);
    assert(dropNonAwdlMgmtOrCtrlFromListener(probeReq, sizeof(probeReq), listenerMask, 0, apBssid));

    uint8_t apBeacon[64] = {0x80};
    memset(apBeacon + 4, 0xff, 6);
    memcpy(apBeacon + 10, apBssid, 6);
    memcpy(apBeacon + 16, apBssid, 6);
    assert(!dropNonAwdlMgmtOrCtrlFromListener(apBeacon, sizeof(apBeacon), listenerMask, 0, apBssid));
    assert(!dropNonAwdlMgmtOrCtrlFromListener(apBeacon, sizeof(apBeacon),
                                              stationMask | listenerMask, 0, apBssid));

    assert(!dropNonAwdlMgmtOrCtrlFromListener(action, length, listenerMask, 0, apBssid));
    assert(!dropNonAwdlMgmtOrCtrlFromListener(addba, sizeof(addba), listenerMask, 0, apBssid));
    assert(!dropNonAwdlMgmtOrCtrlFromListener(data, dataLength, listenerMask, 0, apBssid));

    uint8_t ctrlBar[24] = {0x84};
    assert(dropNonAwdlMgmtOrCtrlFromListener(ctrlBar, sizeof(ctrlBar), listenerMask, 0, apBssid));
    assert(!dropNonAwdlMgmtOrCtrlFromListener(ctrlBar, sizeof(ctrlBar),
                                              stationMask | listenerMask, 0, apBssid));
    assert(!dropNonAwdlMgmtOrCtrlFromListener(ctrlBar, sizeof(ctrlBar), stationMask, 0, apBssid));
    assert(copyIwmRxForNative(data, dataLength, monitor, sizeof(monitor)));
    DataFrameView view;
    assert(parseDataFrame(monitor, dataLength + 4, true, &view) == ParseResult::Valid);
    assert(!memcmp(view.ip.bytes, ipv6, sizeof(ipv6)));

    data[1] = 2; // FromDS: address 3 may be an Ethernet source, so keep station RX.
    assert(classify(data, dataLength).kind == IwmRxKind::Station);
    data[1] = 0;
    memset(data + 4, 0xff, 6);
    assert(classify(data, dataLength).kind == IwmRxKind::Data);
    data[16] ^= 1; // Different BSSID: keep station RX.
    assert(classify(data, dataLength).kind == IwmRxKind::Station);

    IwmRxPeers cache = {};
    assert(!cache.known(peer, 100));
    cache.heard(peer, 100);
    assert(cache.known(peer, 100));
    assert(!cache.known(peer, 99));
    assert(!cache.known(other, 100));
    assert(!cache.known(peer, 100 + IwmRxPeers::kLifetimeNs));
    cache.heard(peer, 120);
    assert(cache.known(peer, 100 + IwmRxPeers::kLifetimeNs));
    for (uint8_t i = 0; i < 8; ++i) {
        const uint8_t extra[6] = {2, 0, 0, 0, 0, i};
        cache.heard(extra, 200 + i);
        assert(cache.known(extra, 200 + i));
    }
    assert(!cache.known(peer, 210));
    cache = {};
    assert(!cache.known(peer, 210));
    puts("iwm AWDL receive classification, native FCS layout and peer expiry passed (offline)");
}
