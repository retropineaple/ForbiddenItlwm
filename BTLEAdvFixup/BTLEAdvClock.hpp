// The controller's clock for AirPods audio (HCI Read Clock), kept free of kernel types for host tests.
//
// bluetoothd starts every AirPods stream with a Read Clock for the controller's own clock (Which_Clock 0) and puts that
// clock into the audio timestamps. The connection handle in the answer means nothing for that clock, but bluetoothd
// looks the link up by it and throws the clock away when it finds none ("Failed to read BT clock"). The timestamps then
// start at 0, the AirPods stay silent, and the link ends in a supervision timeout (708) about 10 s later (#201).
// An AX201 (8087:0026) answers with handle 0. Seen on macOS 15.8.5 in 3 of 3 starts.
//
// So the handle bluetoothd asked with is put back into the answer. The clock itself is the controller's and stays as
// it is. Answers come in the order of the commands.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include "BTLEAdvInquiry.hpp"       // kEvtCmdComplete, kEvtCmdStatus
namespace BTLEAdv {
enum : uint16_t { kOpReadClock = 0x1407 };
enum : size_t { kReadClockCommandLength = 6, kReadClockEventLength = 14, kReadClockHandleOffset = 6 };
enum : unsigned { kReadClockPending = 8 };
// A command without an answer is forgotten after this, so a later answer can't get its handle.
static constexpr uint64_t kReadClockExpiryNs = 2000000000ULL;

struct ReadClockQueue {
    struct Item { uint16_t handle; bool local; uint64_t sentNs; } items[kReadClockPending];
    unsigned count;
    uint32_t answers, fixes;
    uint8_t lastStatus; uint16_t lastHandle;   // the controller's own, before any change
};
inline void dropReadClocks(ReadClockQueue &q, unsigned n) {
    if (n > q.count) n = q.count;
    for (unsigned i = n; i < q.count; ++i) q.items[i - n] = q.items[i];
    q.count -= n;
}
inline void expireReadClocks(ReadClockQueue &q, uint64_t nowNs) {
    // The time may have been taken just before the newest command was noted, so it can be the earlier one.
    unsigned n = 0;
    while (n < q.count && nowNs > q.items[n].sentNs && nowNs - q.items[n].sentNs > kReadClockExpiryNs) ++n;
    dropReadClocks(q, n);
}
inline bool readClockWaits(const ReadClockQueue &q) { return q.count != 0; }

// Before one of bluetoothd's commands goes out. True when it was a Read Clock; forgetReadClock takes it back when USB
// refused it.
inline bool noteReadClock(ReadClockQueue &q, const uint8_t *hci, size_t length, uint64_t nowNs) {
    if (!hci || length < kReadClockCommandLength || uint16_t(hci[0] | hci[1] << 8) != kOpReadClock || hci[2] != 3)
        return false;
    expireReadClocks(q, nowNs);
    if (q.count == kReadClockPending)   // which answer is whose can't be known any more
        q.count = 0;
    q.items[q.count++] = {uint16_t((hci[3] | hci[4] << 8) & 0x0fff), hci[5] == 0, nowNs};
    return true;
}
inline void forgetReadClock(ReadClockQueue &q) { if (q.count) --q.count; }

enum class ReadClockAnswer { NotOurs, Untouched, Fixed };
// Every event from the controller while a Read Clock waits. Fixed: only the two bytes at kReadClockHandleOffset changed.
inline ReadClockAnswer fixReadClock(ReadClockQueue &q, uint8_t *event, size_t length, uint64_t nowNs) {
    if (!event || length < 6)
        return ReadClockAnswer::NotOurs;
    const bool complete = event[0] == kEvtCmdComplete, refused = event[0] == kEvtCmdStatus;
    const uint8_t *op = complete ? event + 3 : event + 4;   // Command Status has the status first
    if ((!complete && !refused) || uint16_t(op[0] | op[1] << 8) != kOpReadClock)
        return ReadClockAnswer::NotOurs;
    expireReadClocks(q, nowNs);
    ++q.answers;
    q.lastStatus = complete ? event[5] : event[2];
    if (!q.count)
        return ReadClockAnswer::Untouched;
    const ReadClockQueue::Item asked = q.items[0];
    dropReadClocks(q, 1);
    if (!complete || event[5] || length != kReadClockEventLength || size_t(event[1]) + 2u != length)
        return ReadClockAnswer::Untouched;
    q.lastHandle = uint16_t(event[kReadClockHandleOffset] | event[kReadClockHandleOffset + 1] << 8);
    if (!asked.local || q.lastHandle == asked.handle)
        return ReadClockAnswer::Untouched;
    event[kReadClockHandleOffset] = uint8_t(asked.handle & 0xff);
    event[kReadClockHandleOffset + 1] = uint8_t(asked.handle >> 8);
    ++q.fixes;
    return ReadClockAnswer::Fixed;
}
}
