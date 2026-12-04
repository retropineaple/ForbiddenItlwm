// Host checks for the per-second listener timeline (AWDLTimeline.hpp): deltas per second, empty buckets for silent
// seconds, the ring, wrap of the cumulative counters, and the text form.
#include <AWDLTimeline.hpp>
#include <cassert>
#include <cstdio>
#include <cstring>
using namespace ItlAWDL;

int main() {
    unsigned cases = 0;
    static Timeline t;
    t.reset();
    const uint32_t s0 = 1796366915;   // 2026-12-04 06:48:35 UTC
    TimelineCounters c{100, 200, 90, 5000, 40, 38, 2};
    assert(!t.tick(s0, c, kTimelineAdded));          // first sample opens the second
    assert(t.count == 0);
    c.peerAction += 12; c.action += 15; c.forwarded += 12; c.data += 300; c.txSubmitted += 10; c.txOk += 9; c.txFailed += 1;
    assert(!t.tick(s0, c, kTimelineAdded | kTimelineShared));   // same second: nothing closed
    assert(t.tick(s0 + 1, c, kTimelineAdded));
    assert(t.count == 1);
    const TimelineBucket &b0 = t.buckets[0];
    assert(b0.second == s0 && b0.peerAction == 12 && b0.action == 15 && b0.forwarded == 12 && b0.data == 300);
    assert(b0.txSubmitted == 10 && b0.txOk == 9 && b0.txFailed == 1);
    assert(b0.flags == (kTimelineAdded | kTimelineShared));   // shared at any point in the second
    cases += 4;

    // An 11 s silence: the next sample comes at s0+13, with only our own frames sent meanwhile.
    c.txSubmitted += 50; c.txOk += 50;
    assert(t.tick(s0 + 13, c, kTimelineAdded | kTimelineShared));
    assert(t.count == 13);   // s0, s0+1 (with the change), s0+2 .. s0+12 empty
    const TimelineBucket &b1 = t.buckets[1];
    assert(b1.second == s0 + 1 && b1.peerAction == 0 && b1.txSubmitted == 50);
    for (unsigned i = 2; i < 13; ++i) {
        assert(t.buckets[i].second == s0 + i);
        assert(t.buckets[i].peerAction == 0 && t.buckets[i].txSubmitted == 0);
        assert(t.buckets[i].flags == kTimelineAdded);   // listener state carried, share not claimed
    }
    cases += 3;

    // A clock that steps back restarts the open second without writing.
    const unsigned before = t.count;
    assert(!t.tick(s0 + 5, c, kTimelineAdded));
    assert(t.count == before && t.second == s0 + 5);
    cases += 1;

    // Wrap of a cumulative counter, and the 0xffff cap.
    t.reset();
    TimelineCounters w{0xfffffff0u, 0, 0, 0, 0, 0, 0};
    t.tick(10, w, 0);
    w.peerAction += 0x20;   // wraps to 0x10
    w.data = 0x20000;
    t.tick(11, w, 0);
    assert(t.buckets[0].peerAction == 0x20 && t.buckets[0].data == 0xffff);
    cases += 1;

    // The ring keeps the last kTimelineBuckets seconds; a gap longer than the ring is capped.
    t.reset();
    TimelineCounters r{};
    t.tick(1000, r, 0);
    t.tick(1000 + 500, r, 0);
    assert(t.count == kTimelineBuckets);
    {
        const unsigned first = (t.head + kTimelineBuckets - t.count) % kTimelineBuckets;
        const unsigned last = (t.head + kTimelineBuckets - 1) % kTimelineBuckets;
        assert(t.buckets[last].second == 1499);
        assert(t.buckets[first].second == 1499 - kTimelineBuckets + 1);
    }
    cases += 2;

    // Text form, oldest first, and a short buffer stops at a whole entry.
    t.reset();
    TimelineCounters f{0, 0, 0, 0, 0, 0, 0};
    t.tick(s0, f, kTimelineAdded);
    f.peerAction = 3; f.action = 4; f.forwarded = 3; f.data = 7; f.txSubmitted = 2; f.txOk = 1; f.txFailed = 1;
    t.tick(s0 + 1, f, kTimelineAdded | kTimelineShared);
    t.tick(s0 + 2, f, kTimelineAdded);
    char out[512];
    t.format(out, sizeof(out));
    assert(!strcmp(out, "06:48:35 peer 3 act 4 fwd 3 data 7 tx 2/1/1 A; 06:48:36 peer 0 act 0 fwd 0 data 0 tx 0/0/0 S A"));
    char small[60];
    t.format(small, sizeof(small));
    assert(!strcmp(small, "06:48:35 peer 3 act 4 fwd 3 data 7 tx 2/1/1 A"));
    assert(t.format(out, 0) == 0);
    cases += 3;

    printf("awdl_timeline: %u cases passed\n", cases);
    return 0;
}
