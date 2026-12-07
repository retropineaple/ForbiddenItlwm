// SPDX-License-Identifier: GPL-3.0-only
// Owned USB boundary mocks for the actual advertiser dispatch and helpers.
#include <BTLEAdvPresenceOrder.hpp>
#include <vector>
#include <cstring>
#include <cstdlib>
#include <cassert>
#include <cstdio>
using IOReturn = int;
using IOInterruptState = bool;
constexpr int kIOReturnSuccess = 0, kIODirectionOut = 1, kIODirectionIn = 2;
static bool locked = false, interruptsEnabled = true, presenceOrderEnabled = true;
static unsigned locks = 0, publications = 0;
static void *presenceLock = reinterpret_cast<void *>(1), *presenceOwner = nullptr;
static void *presencePublishCall = reinterpret_cast<void *>(1);
static IOInterruptState IOSimpleLockLockDisableInterrupt(void *) {
    assert(!locked);
    const bool before = interruptsEnabled;
    interruptsEnabled = false;
    locked = true;
    ++locks;
    return before;
}
static void IOSimpleLockUnlockEnableInterrupt(void *, IOInterruptState before) {
    assert(locked && !interruptsEnabled);
    locked = false;
    interruptsEnabled = before;
}
static void IOLockLock(void *) { assert(false && "Sleeping mutex in presence path"); }
static void IOLockUnlock(void *) { assert(false && "Sleeping mutex in presence path"); }
static void thread_call_enter(void *) { assert(!locked); ++publications; }
static uint64_t stamp = 40000000001ULL;
static uint64_t nowNanoseconds() { return stamp; }
static bool allocFail = false, bufferFail = false, prepareFail = false;
static bool capturePrepareFail = false, captureShort = false;
static void (*duringPrepare)() = nullptr;
static unsigned allocations = 0, buffers = 0, descriptorPrepares = 0;
static void *IOMalloc(size_t n) {
    assert(!locked);
    if (allocFail) return nullptr;
    ++allocations;
    return malloc(n);
}
static void IOFree(void *p, size_t) { assert(!locked && allocations); --allocations; free(p); }
struct IORegistryEntry {
    int refs = 1;
    void retain() { assert(!locked); ++refs; }
    void release() { assert(!locked && refs > 1); --refs; }
};
struct IOService : IORegistryEntry {};
struct IOMemoryDescriptor {
    std::vector<uint8_t> bytes;
    bool prepared = false;
    virtual ~IOMemoryDescriptor() = default;
    size_t getLength() { return bytes.size(); }
    virtual IOReturn prepare(int) {
        assert(!locked && !prepared);
        ++descriptorPrepares;
        if (capturePrepareFail) return 17;
        prepared = true;
        return 0;
    }
    size_t readBytes(size_t at, void *out, size_t count) {
        assert(!locked && prepared && at + count <= bytes.size());
        const size_t copied = captureShort ? count - 1 : count;
        memcpy(out, bytes.data() + at, copied);
        return copied;
    }
    void complete(int) { assert(!locked && prepared); prepared = false; }
};
struct IOBufferMemoryDescriptor : IOMemoryDescriptor {
    static IOBufferMemoryDescriptor *withBytes(const uint8_t *p, size_t n, int) {
        assert(!locked);
        if (bufferFail) return nullptr;
        auto *buffer = new IOBufferMemoryDescriptor;
        buffer->bytes.assign(p, p + n);
        ++buffers;
        return buffer;
    }
    IOReturn prepare(int) override {
        assert(!locked && !prepared);
        if (prepareFail) return 17;
        prepared = true;
        if (duringPrepare) duringPrepare();
        return 0;
    }
    void release() { assert(!locked && !prepared && buffers); --buffers; delete this; }
};
namespace StandardUSB {
struct DeviceRequest { uint8_t bmRequestType = 0x20, bRequest = 0; uint16_t wValue = 0, wIndex = 0, wLength = 31; };
}
using ActionFn = void (*)(void *, void *, IOReturn, uint32_t);
struct IOUSBHostCompletion { void *owner; ActionFn action; void *parameter; };
static BTLEAdv::PresenceOrderState presenceOrderState {};
static uint32_t presenceWritesPending {};
static unsigned submits = 0, delivered = 0;
static bool reject = false, inlineDone = false, expectReplacement = true;
static IOReturn returnedStatus = 0, deliveredStatus = 0;
static uint32_t deliveredBytes = 0;
static void *deliveredParameter = nullptr;
static std::vector<uint8_t> seenBytes;
static IOUSBHostCompletion pending {};
static IOUSBHostCompletion *ownedCompletionPointer = nullptr;
static bool havePending = false;
static IOReturn fakeSubmit(void *, IOService *, StandardUSB::DeviceRequest &r, void *data,
                           IOMemoryDescriptor *descriptor, unsigned int &length,
                           IOUSBHostCompletion *completion, uint32_t timeout) {
    assert(!locked && timeout == 1234);
    ++submits;
    assert(r.bmRequestType == 0x20 && !r.bRequest && !r.wValue && !r.wIndex && r.wLength == 31);
    if (expectReplacement) {
        assert(!data && descriptor && descriptor->prepared);
        seenBytes = descriptor->bytes;
    } else {
        assert(data || descriptor);
        const auto *bytes = data ? static_cast<uint8_t *>(data) : descriptor->bytes.data();
        seenBytes.assign(bytes, bytes + r.wLength);
    }
    length = r.wLength;
    if (reject) return 23;
    if (returnedStatus != 0) return returnedStatus;
    if (completion) {
        if (inlineDone) {
            const auto copy = *completion;
            const bool before = interruptsEnabled;
            interruptsEnabled = false;
            copy.action(copy.owner, copy.parameter, 0, 19);
            assert(!interruptsEnabled);
            interruptsEnabled = before;
        } else {
            assert(!havePending);
            pending = *completion;
            ownedCompletionPointer = expectReplacement ? completion : nullptr;
            havePending = true;
        }
    }
    return returnedStatus;
}
static auto orig_device_request = fakeSubmit;
#define FunctionCast(fn, original) (original)
