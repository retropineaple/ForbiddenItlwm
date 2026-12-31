#include <AWDLIwmRxReorder.hpp>
#include <cassert>
#include <cstdio>
#include <vector>

namespace {

struct FakePacket {
    uint16_t sn;
    bool alive;
};

struct Harness {
    ItlAWDL::RxReorderBuffer<FakePacket *> buf{};
    std::vector<FakePacket *> pool;
    std::vector<uint16_t> delivered;
    uint32_t freedCount = 0;

    FakePacket *make(uint16_t sn) {
        auto *p = new FakePacket{sn, true};
        pool.push_back(p);
        return p;
    }

    void deliver(FakePacket *p, size_t len) {
        assert(p && p->alive && len == 100);
        delivered.push_back(p->sn);
        p->alive = false;
        ++freedCount;
    }

    void drop(FakePacket *p) {
        assert(p && p->alive);
        p->alive = false;
        ++freedCount;
    }

    void insert(uint16_t sn, uint16_t nssn, bool oldSn, uint64_t nowUS) {
        buf.insert(
            make(sn), 100, sn, nssn, oldSn, nowUS,
            [this](FakePacket *p, size_t len) { deliver(p, len); },
            [this](FakePacket *p) { drop(p); });
    }

    void bar(uint16_t nssn) {
        buf.barRelease(nssn, [this](FakePacket *p, size_t len) { deliver(p, len); });
    }

    bool expire(uint64_t nowUS) {
        return buf.expire(nowUS, ItlAWDL::kIwmRxReorderTimeoutUS,
                          [this](FakePacket *p, size_t len) { deliver(p, len); });
    }

    void reset() {
        buf.reset([this](FakePacket *p) { drop(p); });
    }

    void checkNoLeaks() {
        reset();
        assert(freedCount == pool.size());
        for (auto *p : pool) {
            assert(!p->alive);
            delete p;
        }
        pool.clear();
        delivered.clear();
        freedCount = 0;
    }
};

void testInOrderFastPath() {
    Harness h;
    h.buf.start(0, 0, 10, 64, [&](FakePacket *p) { h.drop(p); });
    h.insert(10, 11, false, 1000);
    h.insert(11, 12, false, 1001);
    h.insert(12, 13, false, 1002);
    assert((h.delivered == std::vector<uint16_t>{10, 11, 12}));
    assert(h.buf.numStored == 0);
    assert(h.buf.headSn == 13);
    assert(h.buf.stats.deliveredDirect == 3);
    assert(h.buf.stats.buffered == 0);
    h.checkNoLeaks();
}

void testOutOfOrderAndDuplicates() {
    Harness h;
    h.buf.start(1, 0, 100, 64, [&](FakePacket *p) { h.drop(p); });
    // Hole at 100: 101..103 arrive first with NSSN still 100.
    h.insert(101, 100, false, 1000);
    h.insert(102, 100, false, 1005);
    h.insert(103, 100, false, 1010);
    // Duplicate of buffered 102 must be dropped cleanly.
    h.insert(102, 100, false, 1015);
    assert(h.delivered.empty());
    assert(h.buf.numStored == 3);
    assert(h.buf.stats.dupDropped == 1);

    // Retransmitted 100 arrives and firmware advances NSSN to 104.
    h.insert(100, 104, false, 2000);
    assert((h.delivered == std::vector<uint16_t>{100, 101, 102, 103}));
    assert(h.buf.numStored == 0);
    assert(h.buf.headSn == 104);

    // Duplicate of already-delivered 101 must be dropped.
    h.insert(101, 104, false, 2010);
    assert(h.buf.stats.dupDropped == 2);
    assert(h.delivered.size() == 4);
    h.checkNoLeaks();
}

void testWrapAround4096() {
    Harness h;
    h.buf.start(2, 0, 4094, 64, [&](FakePacket *p) { h.drop(p); });
    h.insert(4095, 4094, false, 1000);
    h.insert(1, 4094, false, 1005);
    h.insert(0, 4094, false, 1010);
    h.insert(2, 4094, false, 1015);
    assert(h.delivered.empty());
    assert(h.buf.numStored == 4);

    h.insert(4094, 3, false, 1500);
    assert((h.delivered == std::vector<uint16_t>{4094, 4095, 0, 1, 2}));
    assert(h.buf.headSn == 3);
    assert(h.buf.numStored == 0);
    h.checkNoLeaks();
}

void testTimeoutAndStaleNssn() {
    Harness h;
    h.buf.start(0, 0, 50, 64, [&](FakePacket *p) { h.drop(p); });
    // 50 lost, 51 & 52 buffered at t=1000; 53 lost, 54 buffered at t=45000.
    h.insert(51, 50, false, 1000);
    h.insert(52, 50, false, 1005);
    h.insert(54, 50, false, 45000);
    assert(!h.expire(40000));
    assert(h.delivered.empty());

    // At t=52000: 51 & 52 expire (>=50ms), 54 is only 7ms old behind hole 53 so it stays!
    assert(h.expire(52000));
    assert((h.delivered == std::vector<uint16_t>{51, 52}));
    assert(h.buf.headSn == 53);
    assert(h.buf.numStored == 1);
    assert(h.buf.stats.timeouts == 1);

    // Late frame 53 arrives while firmware NSSN is still stale at 50 (behind headSn=53).
    // Contiguous drain releases 53 and 54 in order without regressing headSn!
    h.insert(53, 50, false, 53000);
    assert((h.delivered == std::vector<uint16_t>{51, 52, 53, 54}));
    assert(h.buf.headSn == 55);
    assert(h.buf.numStored == 0);
    h.checkNoLeaks();
}

void testBarAndLargeWindowJump() {
    Harness h;
    h.buf.start(0, 0, 10, 64, [&](FakePacket *p) { h.drop(p); });
    h.insert(11, 10, false, 1000);
    h.insert(13, 10, false, 1005);
    h.insert(14, 10, false, 1010);

    // BAR advances NSSN to 13 -> delivers 11, then drains contiguous 13 & 14!
    h.bar(13);
    assert((h.delivered == std::vector<uint16_t>{11, 13, 14}));
    assert(h.buf.headSn == 15);
    assert(h.buf.numStored == 0);
    assert(h.buf.stats.barReleases == 1);

    // Large window jump (>64 frames ahead) must drain buffered frames without leaking.
    h.insert(16, 15, false, 2000);
    h.insert(18, 15, false, 2005);
    h.insert(200, 201, false, 3000);
    assert((h.delivered == std::vector<uint16_t>{11, 13, 14, 16, 18, 200}));
    assert(h.buf.headSn == 201);
    assert(h.buf.numStored == 0);
    assert(h.buf.stats.winJumps >= 1);
    h.checkNoLeaks();
}

void testOldSnBeforeAndAfterValid() {
    Harness h;
    h.buf.start(0, 0, 200, 64, [&](FakePacket *p) { h.drop(p); });
    // Pre-session OLD_SN frame passes through directly without touching headSn.
    h.insert(190, 200, true, 1000);
    assert((h.delivered == std::vector<uint16_t>{190}));
    assert(!h.buf.valid);
    assert(h.buf.headSn == 200);

    // First valid frame activates window.
    h.insert(200, 201, false, 1100);
    assert(h.buf.valid);
    assert(h.buf.headSn == 201);

    // Subsequent OLD_SN frame is dropped.
    h.insert(199, 201, true, 1200);
    assert(h.buf.stats.dupDropped == 1);
    assert((h.delivered == std::vector<uint16_t>{190, 200}));
    h.checkNoLeaks();
}

void testFlushAndReset() {
    Harness h;
    h.buf.start(3, 7, 500, 64, [&](FakePacket *p) { h.drop(p); });
    h.insert(502, 500, false, 1000);
    h.insert(501, 500, false, 1005);
    assert(h.buf.numStored == 2);
    h.buf.flushAll([&](FakePacket *p, size_t len) { h.deliver(p, len); });
    assert((h.delivered == std::vector<uint16_t>{501, 502}));
    assert(h.buf.numStored == 0);
    // Restarting with un-flushed frames must free them without leaks.
    h.insert(570, 564, false, 2000);
    assert(h.buf.numStored == 1);
    h.buf.start(4, 0, 0, 64, [&](FakePacket *p) { h.drop(p); });
    assert(h.buf.numStored == 0);
    assert(h.buf.baid == 4);
    h.checkNoLeaks();
}

} // namespace

int main() {
    testInOrderFastPath();
    testOutOfOrderAndDuplicates();
    testWrapAround4096();
    testTimeoutAndStaleNssn();
    testBarAndLargeWindowJump();
    testOldSnBeforeAndAfterValid();
    testFlushAndReset();
    std::puts("awdl_iwm_rx_reorder: passed");
    return 0;
}
