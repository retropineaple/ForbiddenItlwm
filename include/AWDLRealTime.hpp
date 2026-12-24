// Real-time peers and real-time packets on AWDL (Sidecar, Universal Control, Continuity Camera).
//
// When such a session starts, IO80211 tells the driver with AWDL_PEER_TRAFFIC_REGISTRATION (ioctl 164) which peer it
// is with and for which service, and again when it ends (notifyRealTimeModeOnOff, from addPeerToRealTimeGroup,
// removePeerFromRealTimeGroup and the Sidecar state machine). Apple's Broadcom driver keeps a low-latency state from
// it, and sends each access category through its own queue, so voice and video packets pass bulk data. Layout read
// from that driver on 13.7.8 and 26.7.1 and from IO80211 on 26.7.3: peer address at +4, length of the service's name
// at +0xc, the name at +0x10 (0x80 bytes), and at +0xa8 nonzero when the session starts.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace ItlAWDL {

constexpr size_t kTrafficRegistrationLength = 0xb8;

// The services Apple's driver treats as low latency. The index + 1 is the service's number below. The names are
// stored inline: a pointer here would be a relocation beside the vtables that tools/abi/audit_vtable.py can't name.
struct RealTimeService { char name[24]; uint32_t length; };
constexpr RealTimeService kRealTimeServices[] = {
    {"sidecar", 7}, {"rtmode", 6}, {"airplay", 7}, {"ensemble", 8},
    {"MPRemoteCamera", 14}, {"RemoteCamera", 12}, {"TVRemoteCamera", 14}, {"RemoteScreen", 12},
    {"ContinuityRealTimeGroup", 23},   // not on Apple's list: a real-time group by name, Universal Control's kind
};
constexpr unsigned kRealTimeServiceCount = sizeof(kRealTimeServices) / sizeof(kRealTimeServices[0]);
// IO80211 starts a real-time group under its kind's name (ensemble and the five after it; addPeerToRealTimeGroup) and
// always ends it as "ensemble" (removePeerFromRealTimeGroup), once the peer's last one is over. So they are one entry.
constexpr uint8_t kRealTimeGroupService = 4;
inline uint8_t realTimeEntryService(uint8_t service)
{
    return service > kRealTimeGroupService ? kRealTimeGroupService : service;
}

struct TrafficRegistration {
    uint8_t peer[6];
    uint8_t service;   // 1 + index into kRealTimeServices, 0 for any other service
    bool active;
    bool assistedDiscovery;   // wifid-assisted-discovery: Auto Unlock attempt bring-up/teardown
};

// `request` points at the whole request (kTrafficRegistrationLength bytes).
inline bool parseTrafficRegistration(const uint8_t *request, TrafficRegistration *out)
{
    if (!request || !out)
        return false;
    for (unsigned i = 0; i < 6; ++i)
        out->peer[i] = request[4 + i];
    out->active = request[0xa8] || request[0xa9] || request[0xaa] || request[0xab];
    out->service = 0;
    out->assistedDiscovery = false;
    uint32_t length = uint32_t(request[0xc]) | uint32_t(request[0xd]) << 8 | uint32_t(request[0xe]) << 16 |
        uint32_t(request[0xf]) << 24;
    if (length > 0x80)
        return false;
    const uint8_t *name = request + 0x10;
    while (length && !name[length - 1])   // a length that counts the terminator
        --length;
    static const char kAssistedDiscovery[] = "wifid-assisted-discovery";
    if (length == sizeof(kAssistedDiscovery) - 1 &&
        !memcmp(name, kAssistedDiscovery, sizeof(kAssistedDiscovery) - 1))
        out->assistedDiscovery = true;
    for (unsigned s = 0; s < kRealTimeServiceCount && !out->service; ++s) {
        if (kRealTimeServices[s].length != length)
            continue;
        uint32_t i = 0;
        while (i < length && name[i] == uint8_t(kRealTimeServices[s].name[i]))
            ++i;
        if (i == length)
            out->service = uint8_t(s + 1);
    }
    return true;
}

// The peers with a real-time session, one entry per peer and service (a peer can have two at once). Written from
// IO80211's ioctl path and read from the radio's timer, so every entry is one atomic word: address << 8 | service.
struct RealTimePeers {
    static constexpr unsigned capacity = 8;
    uint64_t entry[capacity];

    static uint64_t key(const uint8_t *peer, uint8_t service)
    {
        uint64_t k = 0;
        for (unsigned i = 0; i < 6; ++i)
            k = k << 8 | peer[i];
        return k << 8 | service;
    }
    // Whether the request changed the table. An end without a peer address ends that service for every peer.
    bool apply(const TrafficRegistration &r)
    {
        if (!r.service)
            return false;
        const uint8_t service = realTimeEntryService(r.service);
        const uint64_t want = key(r.peer, service);
        const bool anyPeer = !(want >> 8);
        if (r.active) {
            if (anyPeer || (r.peer[0] & 1))
                return false;
            for (unsigned i = 0; i < capacity; ++i)
                if (__atomic_load_n(&entry[i], __ATOMIC_ACQUIRE) == want)
                    return false;
            for (unsigned i = 0; i < capacity; ++i) {
                uint64_t none = 0;
                if (__atomic_compare_exchange_n(&entry[i], &none, want, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
                    return true;
            }
            return false;
        }
        bool changed = false;
        for (unsigned i = 0; i < capacity; ++i) {
            uint64_t now = __atomic_load_n(&entry[i], __ATOMIC_ACQUIRE);
            if (now && (anyPeer ? uint8_t(now) == service : now == want) &&
                __atomic_compare_exchange_n(&entry[i], &now, uint64_t(0), false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
                changed = true;
        }
        return changed;
    }
    void clear()
    {
        for (unsigned i = 0; i < capacity; ++i)
            __atomic_store_n(&entry[i], uint64_t(0), __ATOMIC_RELEASE);
    }
    bool contains(const uint8_t *peer) const
    {
        const uint64_t want = key(peer, 0) >> 8;
        for (unsigned i = 0; i < capacity; ++i)
            if (want && __atomic_load_n(&entry[i], __ATOMIC_ACQUIRE) >> 8 == want)
                return true;
        return false;
    }
    unsigned count() const
    {
        unsigned n = 0;
        for (unsigned i = 0; i < capacity; ++i)
            n += __atomic_load_n(&entry[i], __ATOMIC_ACQUIRE) != 0;
        return n;
    }
};

// Whether an Ethernet frame goes ahead of bulk data: everything from llw0, and on awdl0 packets macOS put in the video
// or voice class (packetClass 2 and 3, AWDLTidFlows.hpp) or IPv6 packets whose traffic class has a video or voice
// value (user priority 4 to 7, the top three bits: Universal Control's event stream is 0xc0). A socket has one class,
// so this never reorders packets within a connection.
inline bool realTimeFrame(const uint8_t *ethernet, size_t length, bool lowLatency, uint8_t packetClass = 0)
{
    if (lowLatency || packetClass >= 2)
        return true;
    if (!ethernet || length < 14 + 40 || ethernet[12] != 0x86 || ethernet[13] != 0xdd || ethernet[14] >> 4 != 6)
        return false;
    const uint8_t trafficClass = uint8_t(ethernet[14] << 4 | ethernet[15] >> 4);
    return trafficClass >> 5 >= 4;
}

}
