"""Execute actual presence dispatch: unchanged fallback and callback ownership."""
from pathlib import Path
import tempfile, subprocess
root = Path(__file__).resolve().parents[1]
prefix = (root / 'tests/fixtures/btleadv_presence_usb.cpp').read_text()
source = (root / 'BTLEAdvFixup/kern_start.cpp').read_text()
a = source.index('static void resetPresenceController(')
b = source.index('// APFS\'s check of file data', a)
metadata = source[a:b]
a = source.index('struct PresenceOrderRequest {')
b = source.index('\nstatic IOReturn patched_device_request(', a)
helpers = source[a:b]
body = source[b:]
a = body.index('    IOReturn result;')
b = body.index('    if (advLogOn && hciLength >= 3)', a)
dispatch = body[a:b]
assert 'presenceOrderEnabled &&' in dispatch and 'tryPresenceOrder(' in dispatch
# The ordinary production function must not own either large scratch object;
# the compiler is explicitly forbidden to inline their separate opt-in frame.
main = source[source.index('\nstatic IOReturn patched_device_request(', source.index('struct PresenceOrderRequest {')):]
main = main[:main.index('\nstatic ', 1)]
assert 'PresenceOrderPlan ' not in main and 'presenceBytes[' not in main
assert '__attribute__((noinline)) static bool tryPresenceOrder(' in source
program = prefix + metadata + helpers + r'''
static uint8_t data[] = {0x37,0x20,28,2,3,1,24,23,0xff,0x4c,0,5,18,0x40,1,2,3,0,0,0,0,3,1,2,3,4,5,6,7,8,0};
static IORegistryEntry device, other;
static IOService provider;
static int ownerCookie, paramCookie, overrideCookie;
static void received(void *owner, void *parameter, IOReturn status, uint32_t bytes) {
    assert(!locked && owner == &ownerCookie);
    ++delivered;
    deliveredStatus = status;
    deliveredBytes = bytes;
    deliveredParameter = parameter;
}
static IOReturn dispatchOriginal(void *that, IOService *provider, StandardUSB::DeviceRequest &request,
                                 void *data, IOMemoryDescriptor *descriptor, unsigned int &length,
                                 IOUSBHostCompletion *completion, uint32_t timeout) {
    const uint8_t *hci = data ? static_cast<const uint8_t *>(data) : descriptor->bytes.data();
    const size_t hciLength = request.wLength;
''' + dispatch + r'''
    return result;
}
static void reset() {
    assert(!havePending && !allocations && !buffers && !presenceWritesPending);
    assert(device.refs == 1 && provider.refs == 1 && !locked && interruptsEnabled);
    presenceOrderState = {};
    presenceOwner = &device;
    presenceOrderEnabled = true;
    stamp = 40000000001ULL;
    locks = publications = submits = delivered = descriptorPrepares = 0;
    reject = inlineDone = false;
    expectReplacement = true;
    returnedStatus = 0;
    allocFail = bufferFail = prepareFail = capturePrepareFail = captureShort = false;
    duringPrepare = nullptr;
    ownedCompletionPointer = nullptr;
}
static void ack(uint16_t op, uint64_t at) {
    uint8_t e[] = {0x0e,4,1,uint8_t(op),uint8_t(op >> 8),0};
    BTLEAdv::notePresenceOrderEvents(presenceOrderState, e, sizeof(e), at);
}
static void address(uint8_t id, uint64_t at) {
    uint8_t b[] = {0x35,0x20,7,2,id,2,3,4,5,0x40};
    BTLEAdv::notePresenceOrderCommand(presenceOrderState, b, sizeof(b), sizeof(b), at);
    ack(0x2035, at + 1);
}
static IOReturn invoke(bool async = true, bool raw = true, bool withProvider = true) {
    StandardUSB::DeviceRequest request;
    unsigned length = 99;
    IOUSBHostCompletion completion {&ownerCookie, received, &paramCookie};
    IOMemoryDescriptor borrowed;
    borrowed.bytes.assign(data, data + sizeof(data));
    const auto before = borrowed.bytes;
    uint8_t bytes[sizeof(data)];
    memcpy(bytes, data, sizeof(data));
    const auto result = dispatchOriginal(&device, withProvider ? &provider : nullptr, request,
        raw ? bytes : nullptr, raw ? nullptr : &borrowed, length, async ? &completion : nullptr, 1234);
    assert(length == sizeof(data) && !memcmp(bytes, data, sizeof(data)) && borrowed.bytes == before);
    assert(!borrowed.prepared);
    return result;
}
static void drain(IOReturn status = 0, uint32_t bytes = 31, void *parameter = &paramCookie) {
    assert(havePending);
    // The real replacement completion structure must survive returning from
    // submitPresenceOrder; retaining its pointer catches stack wrappers in ASan.
    const auto callback = ownedCompletionPointer ? *ownedCompletionPointer : pending;
    havePending = false;
    ownedCompletionPointer = nullptr;
    const bool before = interruptsEnabled;
    interruptsEnabled = false;
    callback.action(callback.owner, parameter, status, bytes);
    assert(!interruptsEnabled && !locked);
    interruptsEnabled = before;
}
static void initializeMetadata() {
    address(1, 1);
    uint8_t p[28] = {0x36,0x20,25,2,0x12};
    p[13] = 1;
    BTLEAdv::notePresenceOrderCommand(presenceOrderState, p, sizeof(p), sizeof(p), 3);
    ack(0x2036, 4);
}
static void prepareRewrite() {
    initializeMetadata();
    expectReplacement = false;
    assert(invoke(false) == 0 && submits == 1);
    address(2, stamp + 1);
    stamp += 3;
    expectReplacement = true;
}
static void changeGeneration() { ++presenceOrderState.sets[2].generation; }
int main() {
    reset();
    presenceOrderEnabled = false;
    expectReplacement = false;
    assert(invoke() == 0 && submits == 1 && !locks && !publications && !descriptorPrepares);
    assert(!allocations && !buffers && pending.owner == &ownerCookie);
    drain(7, 11, &overrideCookie);
    assert(deliveredStatus == 7 && deliveredBytes == 11 && deliveredParameter == &overrideCookie);
    reset();
    initializeMetadata();
    expectReplacement = false;
    assert(invoke() == 0 && !allocations && !buffers);
    drain();
    assert(!presenceOrderState.stats.USBCompleted);
    reset();
    prepareRewrite();
    assert(invoke() == 0 && havePending && allocations == 1 && buffers == 1);
    assert(provider.refs == 2 && device.refs == 2 && seenBytes != std::vector<uint8_t>(data, data + sizeof(data)));
    drain(0, 31, &overrideCookie);
    assert(delivered == 1 && deliveredParameter == &overrideCookie && !allocations && !buffers);
    assert(presenceOrderState.stats.USBCompleted == 1 && !presenceOrderState.stats.USBFailed);
    reset();
    prepareRewrite();
    inlineDone = true;
    assert(invoke() == 0 && delivered == 1 && deliveredBytes == 19 && !allocations && !buffers);
    assert(presenceOrderState.stats.USBFailed == 1);
    reset();
    prepareRewrite();
    assert(invoke(false, false, false) == 0 && !delivered && !allocations && !buffers);
    reset();
    prepareRewrite();
    reject = true;
    assert(invoke() == 23 && submits == 2 && !havePending && !allocations && !buffers);
    reset();
    prepareRewrite();
    returnedStatus = 8;
    assert(invoke(false) == 8 && submits == 2);
    // Every pre-submit optimization failure must submit the original once,
    // preserving its callback and result, without leaking holds or extra sends.
    for (unsigned failure = 0; failure < 7; ++failure) {
        reset();
        prepareRewrite();
        const auto before = submits;
        expectReplacement = false;
        allocFail = failure == 0;
        bufferFail = failure == 1;
        prepareFail = failure == 2;
        if (failure == 3) presenceWritesPending = 4;
        if (failure == 4) duringPrepare = changeGeneration;
        capturePrepareFail = failure == 5;
        captureShort = failure == 6;
        assert(invoke(true, failure < 5) == 0 && submits == before + 1);
        assert(havePending && pending.owner == &ownerCookie && !allocations && !buffers);
        assert(seenBytes == std::vector<uint8_t>(data, data + sizeof(data)));
        assert(presenceOrderState.stats.resourceFailed == 1);
        assert(!presenceOrderState.sets[2].addressKnown);
        drain(9, 17, &overrideCookie);
        assert(deliveredStatus == 9 && deliveredBytes == 17 && deliveredParameter == &overrideCookie);
        if (failure == 3) presenceWritesPending = 0;
    }
    reset();
    prepareRewrite();
    expectReplacement = false;
    bufferFail = true;
    returnedStatus = 29;
    assert(invoke(false) == 29 && submits == 2 && !havePending);
    reset();
    initializeMetadata();
    const auto epoch = presenceOrderState.epoch;
    assert(!abandonPresenceOrder(&other) && presenceOrderState.epoch == epoch);
    assert(!abandonPresenceOrder(&device, epoch + 1) && presenceOrderState.epoch == epoch);
    reset();
    puts("Actual presence dispatch: flag-off no scratch capture/locks/allocations; original command/callback once on capture/allocation/prepare/cap/stale fallback; real USB errors never retried; heap completion lifetime, IRQ-disabled callback, sync/async/null-provider/inline/error ownership passed");
}
'''
with tempfile.TemporaryDirectory(prefix='presence-usb-') as directory:
    p = Path(directory)
    (p / 'test.cpp').write_text(program)
    subprocess.run(['xcrun', 'clang++', '-std=c++17', '-fsanitize=address,undefined',
                    '-fsanitize-address-use-after-return=always', '-I', str(root / 'BTLEAdvFixup'),
                    str(p / 'test.cpp'), '-o', str(p / 'test')], check=True)
    subprocess.run([str(p / 'test')], check=True)
