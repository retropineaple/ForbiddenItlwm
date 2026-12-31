#include <AWDLIwmDataActivity.hpp>
#include <cassert>
#include <cstdio>
#include <cstring>

namespace {

void testFiltersInvalidAddresses() {
    ItlAWDL::IwmDataActivity act{};
    const uint8_t zero[6] = {0, 0, 0, 0, 0, 0};
    const uint8_t mcast[6] = {0x33, 0x33, 0x00, 0x00, 0x00, 0xfb};
    const uint8_t bcast[6] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
    const uint8_t unicast[6] = {0x72, 0x6d, 0x85, 0xbd, 0x68, 0xce};

    act.noteRx(nullptr, 1000);
    act.noteRx(zero, 1000);
    act.noteRx(mcast, 1000);
    act.noteTx(bcast, 1000);
    act.noteTx(unicast, 0); // timestamp 0 ignored

    ItlAWDL::DataPeer out[8]{};
    assert(act.snapshot(out, 8, 2000, 2000000) == 0);
}

void testTracksRxAndTxAndFeedsPeerCache() {
    ItlAWDL::IwmDataActivity act{};
    const uint8_t iphone[6] = {0x72, 0x6d, 0x85, 0xbd, 0x68, 0xce};

    act.noteTx(iphone, 1000000);
    act.noteRx(iphone, 1200000);
    // Older timestamp must not regress.
    act.noteTx(iphone, 900000);
    act.noteRx(iphone, 1100000);

    ItlAWDL::DataPeer peers[ItlAWDL::PeerCacheRequests::kPeers]{};
    const unsigned n = act.snapshot(peers, ItlAWDL::PeerCacheRequests::kPeers, 1500000, 2000000);
    assert(n == 1);
    assert(std::memcmp(peers[0].addr, iphone, 6) == 0);
    assert(peers[0].txUS == 1000000);
    assert(peers[0].rxUS == 1200000);

    // Feed into PeerCacheRequests just like ItlAWDLInterface::runPeerCache().
    ItlAWDL::PeerCacheRequests cache{};
    uint8_t due[ItlAWDL::PeerCacheRequests::kPeers][6]{};
    const unsigned d = cache.due(peers, n, 1500000, due, ItlAWDL::PeerCacheRequests::kPeers);
    assert(d == 1);
    assert(std::memcmp(due[0], iphone, 6) == 0);

    uint64_t rxUS = 0, txUS = 0;
    assert(cache.activity(peers[0], &rxUS, &txUS));
    assert(rxUS == 1200000);
    assert(txUS == 1000000);
    assert(cache.rxGiven == 1);
    assert(cache.txGiven == 1);

    // Without newer activity, activity() reports nothing new.
    assert(!cache.activity(peers[0], &rxUS, &txUS));

    // Newer TX only advances txUS; rxUS stays 0.
    act.noteTx(iphone, 1800000);
    assert(act.snapshot(peers, ItlAWDL::PeerCacheRequests::kPeers, 1900000, 2000000) == 1);
    assert(cache.activity(peers[0], &rxUS, &txUS));
    assert(rxUS == 0);
    assert(txUS == 1800000);
    assert(cache.txGiven == 2);

    // Stale after withinUS (2 s): no longer returned.
    assert(act.snapshot(peers, ItlAWDL::PeerCacheRequests::kPeers, 4000000, 2000000) == 0);
}

void testEvictsOldestAndClears() {
    ItlAWDL::IwmDataActivity act{};
    for (unsigned i = 0; i < ItlAWDL::IwmDataActivity::kSlots + 2; ++i) {
        const uint8_t mac[6] = {0x02, 0x00, 0x00, 0x00, 0x00, static_cast<uint8_t>(i + 1)};
        act.noteRx(mac, 1000000ULL + i * 10000ULL);
    }

    ItlAWDL::DataPeer out[12]{};
    const unsigned n = act.snapshot(out, 12, 1200000ULL, 2000000ULL);
    assert(n == ItlAWDL::IwmDataActivity::kSlots);
    // Oldest two peers (0x01 and 0x02) must have been evicted; newest (0x0a) present.
    bool saw1 = false, saw2 = false, saw10 = false;
    for (unsigned i = 0; i < n; ++i) {
        if (out[i].addr[5] == 1) saw1 = true;
        if (out[i].addr[5] == 2) saw2 = true;
        if (out[i].addr[5] == 10) saw10 = true;
    }
    assert(!saw1 && !saw2 && saw10);

    // Future timestamps are masked out by snapshot().
    const uint8_t futureMac[6] = {0x02, 0x00, 0x00, 0x00, 0x00, 0x20};
    act.noteRx(futureMac, 5000000ULL);
    assert(act.snapshot(out, 12, 1200000ULL, 2000000ULL) == ItlAWDL::IwmDataActivity::kSlots - 1);

    act.clear();
    assert(act.snapshot(out, 12, 5000000ULL, 2000000ULL) == 0);
}

void testHasRecentRx() {
    ItlAWDL::IwmDataActivity act{};
    const uint8_t zero[6] = {};
    const uint8_t mcast[6] = {0x33, 0x33, 0x00, 0x00, 0x00, 0xfb};
    const uint8_t neighbor[6] = {0x7e, 0x1f, 0x35, 0xbc, 0x10, 0x9b};
    const uint8_t iphone[6] = {0x72, 0x6d, 0x85, 0xbd, 0x68, 0xce};

    assert(!act.hasRecentRx(nullptr, 1000000, 5000000));
    assert(!act.hasRecentRx(zero, 1000000, 5000000));
    assert(!act.hasRecentRx(mcast, 1000000, 5000000));
    assert(!act.hasRecentRx(iphone, 0, 5000000));

    // Unanswered TX probes must never look like recent RX.
    act.noteTx(neighbor, 1000000);
    assert(!act.hasRecentRx(neighbor, 1100000, 5000000));

    // Real unicast RX from iPhone is visible within withinUS and expires after.
    act.noteRx(iphone, 2000000);
    assert(!act.hasRecentRx(iphone, 1999999, 5000000));
    assert(act.hasRecentRx(iphone, 2000000, 5000000));
    assert(act.hasRecentRx(iphone, 6999999, 5000000));
    assert(!act.hasRecentRx(iphone, 7000000, 5000000));
    assert(!act.hasRecentRx(neighbor, 2500000, 5000000));

    act.clear();
    assert(!act.hasRecentRx(iphone, 2500000, 5000000));
}

} // namespace

int main() {
    testFiltersInvalidAddresses();
    testTracksRxAndTxAndFeedsPeerCache();
    testEvictsOldestAndClears();
    testHasRecentRx();
    std::puts("awdl_iwm_data_activity: passed");
    return 0;
}
