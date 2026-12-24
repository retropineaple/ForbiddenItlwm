// Host tests for -btleadvclock (BTLEAdvFixup/BTLEAdvClock.hpp): the answer to bluetoothd's Read Clock for the
// controller's own clock gets the connection handle bluetoothd asked with.
#include <BTLEAdvClock.hpp>
#include <cassert>
#include <cstdio>
#include <cstring>
using namespace BTLEAdv;

static const uint64_t ms = 1000000ULL;
static const uint8_t ask[] = {0x07, 0x14, 3, 0x00, 0x02, 0}, askPiconet[] = {0x07, 0x14, 3, 0x00, 0x02, 1},
                     askOther[] = {0x07, 0x14, 3, 0x01, 0x02, 0};
static const uint8_t answer[] = {0x0e, 12, 1, 0x07, 0x14, 0, 0x00, 0x00, 0x11, 0x22, 0x33, 0x04, 0x00, 0x00};   // handle 0
static uint8_t e[32];

// Loads an event and gives it to the driver; the rest of the buffer must stay as it is.
static ReadClockAnswer give(ReadClockQueue &q, const uint8_t *event, size_t length, uint64_t now) {
    memset(e, 0xee, sizeof(e));
    memcpy(e, event, length);
    const ReadClockAnswer result = fixReadClock(q, e, length, now);
    for (size_t i = length; i < sizeof(e); ++i) assert(e[i] == 0xee);
    if (result != ReadClockAnswer::Fixed) assert(!memcmp(e, event, length));
    return result;
}

int main() {
    ReadClockQueue q {};
    // Handle 0 comes back as the one asked with; everything else, the clock included, is untouched.
    assert(noteReadClock(q, ask, 6, 0) && readClockWaits(q));
    assert(give(q, answer, 14, ms) == ReadClockAnswer::Fixed);
    assert(e[6] == 0x00 && e[7] == 0x02 && !memcmp(e, answer, 6) && !memcmp(e + 8, answer + 8, 6));
    assert(!readClockWaits(q) && q.fixes == 1 && q.answers == 1 && q.lastStatus == 0 && q.lastHandle == 0);
    // Nothing asked: passes through.
    assert(give(q, answer, 14, ms) == ReadClockAnswer::Untouched);
    // A controller that answers with the right handle already.
    uint8_t right[14];
    memcpy(right, answer, 14); right[6] = 0x01; right[7] = 0x02;
    noteReadClock(q, askOther, 6, 0);
    assert(give(q, right, 14, ms) == ReadClockAnswer::Untouched && q.lastHandle == 0x201 && q.fixes == 1);
    // The handle does mean something for a piconet clock: never changed.
    noteReadClock(q, askPiconet, 6, 0);
    assert(give(q, answer, 14, ms) == ReadClockAnswer::Untouched && !readClockWaits(q));
    // Two links: each answer gets its own handle, in order.
    noteReadClock(q, ask, 6, 0); noteReadClock(q, askOther, 6, 0);
    assert(give(q, answer, 14, ms) == ReadClockAnswer::Fixed && e[6] == 0x00 && e[7] == 0x02);
    assert(give(q, answer, 14, ms) == ReadClockAnswer::Fixed && e[6] == 0x01 && e[7] == 0x02);
    // A refusal, in either event, uses up its question.
    uint8_t failed[14];
    memcpy(failed, answer, 14); failed[5] = 0x12;
    noteReadClock(q, ask, 6, 0);
    assert(give(q, failed, 14, ms) == ReadClockAnswer::Untouched && !readClockWaits(q) && q.lastStatus == 0x12);
    const uint8_t refused[] = {0x0f, 4, 0x01, 1, 0x07, 0x14};
    noteReadClock(q, ask, 6, 0);
    assert(give(q, refused, 6, ms) == ReadClockAnswer::Untouched && !readClockWaits(q) && q.lastStatus == 0x01);
    // Cut short, or a length that doesn't fit.
    noteReadClock(q, ask, 6, 0);
    assert(give(q, answer, 13, ms) == ReadClockAnswer::Untouched && !readClockWaits(q));
    uint8_t framed[14];
    memcpy(framed, answer, 14); framed[1] = 11;
    noteReadClock(q, ask, 6, 0);
    assert(give(q, framed, 14, ms) == ReadClockAnswer::Untouched);
    // Other events don't use the question up.
    noteReadClock(q, ask, 6, 0);
    const uint8_t reset[] = {0x0e, 4, 1, 0x03, 0x0c, 0}, meta[] = {0x3e, 4, 1, 0x07, 0x14, 0};
    assert(give(q, reset, 6, ms) == ReadClockAnswer::NotOurs && give(q, meta, 6, ms) == ReadClockAnswer::NotOurs);
    assert(fixReadClock(q, nullptr, 14, ms) == ReadClockAnswer::NotOurs && fixReadClock(q, e, 0, ms) == ReadClockAnswer::NotOurs);
    assert(q.count == 1);
    // USB refused the command.
    forgetReadClock(q); assert(!readClockWaits(q));
    forgetReadClock(q); assert(!readClockWaits(q));
    // An old question is forgotten. A time taken just before the command was noted doesn't make it an old one.
    noteReadClock(q, ask, 6, 0);
    assert(give(q, answer, 14, kReadClockExpiryNs + 1) == ReadClockAnswer::Untouched && !readClockWaits(q));
    noteReadClock(q, ask, 6, 5 * ms);
    assert(give(q, answer, 14, 5 * ms - 1) == ReadClockAnswer::Fixed);
    // Too many without an answer: which answer is whose can't be known, so it starts over.
    for (unsigned i = 0; i < kReadClockPending; ++i) assert(noteReadClock(q, ask, 6, ms));
    assert(q.count == kReadClockPending && noteReadClock(q, askOther, 6, ms) && q.count == 1 && q.items[0].handle == 0x201);
    // Not a Read Clock.
    q.count = 0;
    const uint8_t other[] = {0x05, 0x14, 3, 0x00, 0x02, 0}, wrongLength[] = {0x07, 0x14, 2, 0x00, 0x02, 0};
    assert(!noteReadClock(q, ask, 5, ms) && !noteReadClock(q, nullptr, 6, ms) && !noteReadClock(q, other, 6, ms) &&
           !noteReadClock(q, wrongLength, 6, ms) && !readClockWaits(q));
    puts("BTLEAdvFixup Read Clock: passed (host only)");
}
