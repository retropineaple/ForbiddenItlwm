"""Run the driver's -itlawdlfakeranging code (#85) against host stubs.

The hybrid path arms a protected Watch exchange and only delivers a synthetic measurement after
the ranging engine reports four authenticated response bursts whose hardware RSSI passes the gate.
These tests cover the driver-side session, authentication, gate and lifetime rules; they do not
exercise macOS or a Watch.
"""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / "ForbiddenItlwm/AirportItlwmV2.cpp").read_text()
start = source.index("namespace AutoUnlockRanging {\n")
second = source.index("namespace AutoUnlockRanging {\n", start + 1)
end = source.index("} // namespace AutoUnlockRanging", second) + len("} // namespace AutoUnlockRanging")
body = source[start:end] + "\n"

program = r'''
#include <AWDLHybridEngine.hpp>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <strings.h>
#include <vector>
#define __MAC_26_0 260000
#define __IO80211_TARGET __MAC_26_0
#define AIRPORT_WCL
#define APPLE80211_M_AWDL_AVAILABILITY_WINDOW_START 41
typedef int IOReturn;
enum { kIOReturnSuccess = 0, kIOReturnUnsupported = 1, kIOReturnInvalid = 2, kIOReturnBadArgument = 3 };
struct IOLock { bool held; };
static int locks;
static IOLock *IOLockAlloc() { ++locks; return new IOLock{false}; }
static void IOLockFree(IOLock *l) { assert(!l->held); --locks; delete l; }
static void IOLockLock(IOLock *l) { assert(!l->held); l->held = true; }
static void IOLockUnlock(IOLock *l) { assert(l->held); l->held = false; }
struct OSObject { int refs = 1; virtual ~OSObject() {} void retain() { ++refs; } void release() { --refs; } };
struct IOService : OSObject {
    std::map<std::string, std::string> props;
    void setProperty(const char *k, const char *v) { props[k] = v; }
};
struct IOTimerEventSource : OSObject {
    typedef void (*Action)(OSObject *, IOTimerEventSource *);
    OSObject *owner; Action action; int due = 0; bool attached = false;
    static IOTimerEventSource *timerEventSource(OSObject *o, Action a) {
        auto t = new IOTimerEventSource; t->owner = o; t->action = a; return t;
    }
    void setTimeoutMS(int ms) { due = ms; }
    void cancelTimeout() { due = 0; }
};
static IOTimerEventSource *timer;
struct IO80211WorkQueue {
    int addEventSource(IOTimerEventSource *t) { timer = t; t->attached = true; return kIOReturnSuccess; }
    void removeEventSource(IOTimerEventSource *t) { assert(t->attached); t->attached = false; }
};
static IO80211WorkQueue queue;
static IO80211WorkQueue *_fWorkloop = &queue;
struct IO80211SkywalkInterface : OSObject {};
struct IO80211VirtualInterface : IO80211SkywalkInterface {};
struct Posted { unsigned message; std::vector<uint8_t> data; bool null; };
static std::vector<Posted> posted;
struct AirportItlwm : IOService {
    IO80211VirtualInterface awdl;
    IO80211VirtualInterface *awdlRangingInterface() { return &awdl; }
    void postMessage(IO80211SkywalkInterface *, unsigned m, void *p, unsigned long n, bool) {
        auto b = static_cast<uint8_t *>(p);
        posted.push_back({m, b ? std::vector<uint8_t>(b, b + n) : std::vector<uint8_t>(), !p});
    }
};
#define OSDynamicCast(T, x) dynamic_cast<T *>(x)
#define OSSafeReleaseNULL(x) do { if (x) (x)->release(); (x) = nullptr; } while (0)
static bool OSCompareAndSwapPtr(void *o, void *n, void *volatile *p) { if (*p != o) return false; *p = n; return true; }
static int ml_at_interrupt_context() { return 0; }
static uint64_t nowUS = 100000000;
static uint64_t itlAWDLUptimeUS() { return nowUS; }
static bool verified = true;
static bool itlAWDLBuildVerified() { return verified; }
static std::map<std::string, int> args;
static bool PE_parse_boot_argn(const char *n, void *v, int) {
    auto i = args.find(n); if (i == args.end()) return false; *static_cast<int *>(v) = i->second; return true;
}
struct ItlHybridRangingSample {
    int32_t rssi;
    int32_t snr;
    uint32_t channel;
};
struct ItlHybridRangingResult {
    uint32_t sessionId;
    uint32_t state;
    uint32_t reason;
    uint32_t frameCount;
    uint32_t sampleCount;
    int32_t aggregateRssi;
    struct ItlHybridRangingSample samples[4];
};
enum {
    kItlHybridRangingPending = 0,
    kItlHybridRangingSuccess = 1,
    kItlHybridRangingFailed = 2,
    kItlHybridRangingCancelled = 3,
};
static int armCalls, cancelCalls;
static uint32_t armedSession = 0;
static uint8_t armedPeer[6], armedKey[16], armedChannel;
static ItlHybridRangingResult fakeResult;
static void itlHybridRangingArm(const uint8_t *peer, const uint8_t *key16, uint32_t sessionId,
                                uint8_t channel) {
    ++armCalls;
    armedSession = sessionId;
    armedChannel = channel;
    memcpy(armedPeer, peer, 6);
    memcpy(armedKey, key16, 16);
    memset(&fakeResult, 0, sizeof(fakeResult));
    fakeResult.sessionId = sessionId;
    fakeResult.state = kItlHybridRangingPending;
}
static void itlHybridRangingCancel(uint32_t sessionId) {
    if (armedSession && sessionId == armedSession)
        ++cancelCalls;
}
static int itlHybridRangingPoll(uint32_t sessionId, ItlHybridRangingResult *out) {
    if (!out || !sessionId)
        return -1;
    if (sessionId != armedSession)
        return 0;
    *out = fakeResult;
    return 1;
}
struct SHA2_CTX { uint8_t h[32]; };
static void SHA256Init(SHA2_CTX *ctx) { memset(ctx, 0, sizeof(*ctx)); ctx->h[0] = 0x5a; }
static void SHA256Update(SHA2_CTX *ctx, const void *data, size_t len) {
    const uint8_t *p = static_cast<const uint8_t *>(data);
    for (size_t i = 0; i < len; ++i) {
        const uint8_t v = uint8_t(p[i] + i + len);
        for (size_t j = 0; j < 32; ++j)
            ctx->h[j] = uint8_t(ctx->h[j] * 33u + v + j);
    }
}
static void SHA256Final(uint8_t *out, SHA2_CTX *ctx) { memcpy(out, ctx->h, 32); }
''' + body + r'''
using namespace AutoUnlockRanging;
static const uint8_t watch[6] = {2, 1, 2, 3, 4, 5}, other[6] = {2, 9, 9, 9, 9, 9};
static int steps;
static void run() {
    steps = 0;
    while (timer && timer->due && steps++ < 1000) {
        timer->due = 0;
        timer->action(timer->owner, timer);
    }
}
static void makeResult(int32_t rssi) {
    memset(&fakeResult, 0, sizeof(fakeResult));
    fakeResult.sessionId = armedSession;
    fakeResult.state = kItlHybridRangingSuccess;
    fakeResult.frameCount = 12;
    fakeResult.sampleCount = 4;
    fakeResult.aggregateRssi = rssi;
    for (unsigned i = 0; i < 4; ++i) {
        fakeResult.samples[i].rssi = rssi;
        fakeResult.samples[i].snr = 20;
        fakeResult.samples[i].channel = 6;
    }
}
static void fillAuth(uint8_t *d, const uint8_t *peer, uint32_t role, uint16_t keyLen, uint8_t seed) {
    memset(d, 0, 0x1c8);
    memcpy(d + 4, &role, 4);
    memcpy(d + 0x22, peer, 6);
    memcpy(d + 0x70, &keyLen, 2);
    for (unsigned i = 0; i < 16; ++i)
        d[0x30 + i] = uint8_t(seed + i);
}
static IOReturn authenticate(IOService *s, uint8_t seed, const uint8_t *peer = watch,
                             uint32_t role = 3, uint16_t keyLen = 64) {
    uint8_t d[0x1c8];
    fillAuth(d, peer, role, keyLen, seed);
    posted.clear();
    return handleAuthenticate(s, d);
}
static bool unlocked() {
    bool data = false, done = false;
    for (auto &p : posted) {
        if (p.message != 85)
            continue;
        if (p.null)
            done = true;
        else if (p.data.size() == 0x1c0)
            data = true;
    }
    return data && done;
}
static IOReturn session(IOService *s, uint32_t on, const uint8_t *peer = watch, uint8_t channel = 6) {
    uint8_t d[0x718] = {};
    uint32_t need = 1;
    memcpy(d + 4, &on, 4);
    memcpy(d + 0x14, &need, 4);
    memcpy(d + 0x32, peer, 6);
    d[0x38] = channel;
    return handleStart(s, d);
}
static IOReturn enable(IOService *s, uint32_t on) {
    uint8_t d[0x710] = {};
    memcpy(d + 4, &on, 4);
    return handleEnable(s, d);
}
int main() {
    uint8_t zero[0x718] = {};
    { AirportItlwm d; init(&d);
      assert(!enabled() && !locks && !itlAutoUnlockRangingActive());
      assert(handleEnable(&d, zero) == kIOReturnUnsupported);
      cleanup(&d); assert(!locks); }
    args["-itlawdlfakeranging"] = 1;
    { AirportItlwm d; init(&d);
      assert(enabled() && locks == 1 && !itlAutoUnlockRangingActive());
      verified = false;
      assert(!enabled() && authenticate(&d, 1) == kIOReturnUnsupported);
      verified = true;
      // macOS's wifid-assisted-discovery registration moves the listener before RANGING_ENABLE/START.
      const uint64_t savedNow = nowUS;
      noteAssistedDiscovery(true);
      assert(itlAutoUnlockRangingActive() && itlAutoUnlockRangingChannel() == 6);
      nowUS += kAssistedDiscoveryMaxUS - 1;
      assert(itlAutoUnlockRangingActive() && itlAutoUnlockRangingChannel() == 6);
      nowUS += 1;
      assert(!itlAutoUnlockRangingActive() && itlAutoUnlockRangingChannel() == 0);
      nowUS = savedNow;
      noteAssistedDiscovery(true);
      noteAssistedDiscovery(false);
      assert(!itlAutoUnlockRangingActive() && itlAutoUnlockRangingChannel() == 0);
      noteAssistedDiscovery(true);
      assert(enable(&d, 1) == kIOReturnSuccess && itlAutoUnlockRangingActive() &&
             itlAutoUnlockRangingChannel() == 6);
      // The bounded assisted-discovery window expiring does not end an explicit ranging session.
      nowUS += kAssistedDiscoveryMaxUS;
      assert(itlAutoUnlockRangingActive() && itlAutoUnlockRangingChannel() == 6);
      nowUS = savedNow;
      // Disabling ranging ends the assisted-discovery activation too.
      assert(enable(&d, 0) == kIOReturnSuccess && !itlAutoUnlockRangingActive() &&
             itlAutoUnlockRangingChannel() == 0);
      noteAssistedDiscovery(true);
      assert(session(&d, 1, watch, 149) == kIOReturnSuccess && itlAutoUnlockRangingActive() &&
             itlAutoUnlockRangingChannel() == 149);
      noteAssistedDiscovery(false);
      assert(itlAutoUnlockRangingActive() && itlAutoUnlockRangingChannel() == 149);
      assert(session(&d, 0) == kIOReturnSuccess && !itlAutoUnlockRangingActive() &&
             itlAutoUnlockRangingChannel() == 0);
      assert(enable(&d, 1) == kIOReturnSuccess && itlAutoUnlockRangingActive());
      assert(enable(&d, 1) == kIOReturnSuccess && itlAutoUnlockRangingActive());
      assert(session(&d, 1) == kIOReturnSuccess && itlAutoUnlockRangingActive() &&
             itlAutoUnlockRangingChannel() == 6 && session(&d, 1) == kIOReturnBadArgument);
      // Validation before arming.
      assert(authenticate(&d, 1, watch, 3, 0) == kIOReturnInvalid);
      assert(authenticate(&d, 1, watch, 3, 31) == kIOReturnInvalid);
      assert(authenticate(&d, 1, other) == kIOReturnInvalid);   // differs from the started peer
      assert(armCalls == 0);
      assert(session(&d, 0) == kIOReturnSuccess && !itlAutoUnlockRangingActive() &&
             session(&d, 0) == kIOReturnBadArgument);
      assert(session(&d, 1) == kIOReturnSuccess && itlAutoUnlockRangingActive());
      assert(authenticate(&d, 2) == kIOReturnSuccess && armCalls == 1);
      assert(memcmp(armedPeer, watch, 6) == 0 && armedKey[0] == 2 && armedChannel == 6);
      noteAssistedDiscovery(true);
      assert(itlAutoUnlockRangingActive());
      makeResult(-60);
      run();
      assert(unlocked());
      // Finishing the ranging attempt clears both the attempt and assisted-discovery state.
      assert(!itlAutoUnlockRangingActive() && itlAutoUnlockRangingChannel() == 0);
      auto &measurement = posted[posted.size() - 2];
      assert(measurement.data.size() == 0x1c0);
      assert(memcmp(measurement.data.data() + 0x1a, watch, 6) == 0);
      assert(measurement.data[0x1b2] == 4 && measurement.data[0x1b3] == 4);
      // The same key cannot arm another session.
      assert(authenticate(&d, 2) == kIOReturnInvalid);
      // RSSI gate: below the default -68 dBm is blocked, on the limit is allowed.
      assert(authenticate(&d, 3) == kIOReturnSuccess);
      makeResult(-69);
      const int cancelsBefore = cancelCalls;
      run();
      assert(!unlocked() && cancelCalls == cancelsBefore + 1);
      assert(authenticate(&d, 4) == kIOReturnSuccess);
      makeResult(-68);
      run();
      assert(unlocked());
      assert(session(&d, 0) == kIOReturnSuccess && !itlAutoUnlockRangingActive());
      assert(authenticate(&d, 5) == kIOReturnSuccess);          // peer bound before start
      assert(session(&d, 1, other) == kIOReturnInvalid);
      assert(session(&d, 1) == kIOReturnSuccess && itlAutoUnlockRangingActive());
      // Disabling ends an open session.
      assert(enable(&d, 0) == kIOReturnSuccess && !itlAutoUnlockRangingActive() &&
             enable(&d, 1) == kIOReturnSuccess);
      assert(session(&d, 1) == kIOReturnSuccess && itlAutoUnlockRangingActive());
      assert(session(&d, 0) == kIOReturnSuccess && !itlAutoUnlockRangingActive());
      { AirportItlwm second; init(&second); stop(&second); cleanup(&second); }
      assert(enabled() && locks == 1);
      // A losing probe instance must not stop or free the owner's session.
      assert(authenticate(&d, 6) == kIOReturnSuccess);
      auto pending = timer;
      stop(&d);
      assert(!pending->attached && !pending->due && !enabled() && !itlAutoUnlockRangingActive());
      posted.clear();
      pending->action(&d, pending);
      assert(posted.empty());
      cleanup(&d);
      assert(!locks && d.refs == 1);
      cleanup(&d);
    }
    timer = nullptr;
    args["itlrange_min_rssi"] = -120;
    { AirportItlwm d; init(&d);
      assert(authenticate(&d, 7) == kIOReturnSuccess);
      makeResult(-60);
      run();
      assert(unlocked());
      cleanup(&d); assert(!locks); }
    timer = nullptr;
    args["itlrange_min_rssi"] = 40;   // clamped to -20
    { AirportItlwm d; init(&d);
      assert(authenticate(&d, 8) == kIOReturnSuccess);
      makeResult(-21);
      run();
      assert(!unlocked());
      assert(authenticate(&d, 9) == kIOReturnSuccess);
      makeResult(-20);
      run();
      assert(unlocked());
      cleanup(&d); assert(!locks); }
    timer = nullptr;
    { AirportItlwm d; init(&d);
      assert(session(&d, 1, watch, 149) == kIOReturnSuccess);
      assert(itlAutoUnlockRangingChannel() == 149);
      assert(authenticate(&d, 10) == kIOReturnSuccess && armedChannel == 149);
      cleanup(&d); assert(!locks); }
    puts("auto unlock ranging: exchange, gate, sessions and lifetime OK");
}
'''
with tempfile.TemporaryDirectory(prefix="forbidden-ranging-") as directory:
    src, out = Path(directory) / "test.cpp", Path(directory) / "test"
    src.write_text(program)
    subprocess.run(["xcrun", "clang++", "-std=c++14", "-Wno-unused-function",
                    "-I" + str(root / "include"), "-fsanitize=address,undefined",
                    str(src), "-o", str(out)], check=True)
    subprocess.run([str(out)], check=True, env={"ASAN_OPTIONS": "detect_leaks=0"})
