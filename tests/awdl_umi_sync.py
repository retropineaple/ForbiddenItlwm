#!/usr/bin/env python3
"""Regression test for UMI pending synchronization and timer kick/teardown safety.

Extracts takeUnicastMI, itlAWDLUmiStatusKick, and itlAWDLPeerCacheKick from
ForbiddenItlwm/AirportItlwmV2.cpp (and pins storeUnicastMI and AirportItlwm::releaseAll)
under ASan/UBSan to verify:
- itlAWDLUmiPending is updated strictly while configurationLock is held (no lost-wakeup race)
- itlAWDLUmiStatusKick / itlAWDLPeerCacheKick retain under itlUmiTxLock and call setTimeoutUS
  + release outside the spinlock, and become no-ops once cleared under lock.
"""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
src = (root / "ForbiddenItlwm/AirportItlwmV2.cpp").read_text()

def extract(sig: str) -> str:
    start = src.index(sig)
    depth = 0
    for i in range(start, len(src)):
        if src[i] == "{":
            depth += 1
        elif src[i] == "}":
            depth -= 1
            if depth == 0:
                return src[start:i + 1]
    raise RuntimeError(f"failed to extract {sig}")

store_body = extract("void ItlAWDLInterface::storeUnicastMI(")
take_body = extract("bool ItlAWDLInterface::takeUnicastMI(")
umi_kick_body = extract("void itlAWDLUmiStatusKick()\n{")
peer_kick_body = extract("void itlAWDLPeerCacheKick()\n{")

# Verify releaseAll stops watchdogTimer BEFORE clearing itlUmiStatusTimer / itlPeerCacheTimer under itlUmiTxLock.
release_all = extract("void AirportItlwm::releaseAll()\n{")
assert "IOSimpleLockLock(lock);" in release_all
assert "itlUmiStatusTimer = nullptr;" in release_all
assert "itlPeerCacheTimer = nullptr;" in release_all
assert release_all.index("watchdogTimer->cancelTimeout()") < release_all.index("itlUmiStatusTimer = nullptr;")
assert release_all.index("watchdogTimer->cancelTimeout()") < release_all.index("itlPeerCacheTimer = nullptr;")
# Verify watchdogAction publishes both timers under itlUmiTxLock.
watchdog_action = extract("void AirportItlwm::watchdogAction(")
assert watchdog_action.count("IOSimpleLockLock(lock);") >= 2
assert "itlUmiStatusTimer = timer;" in watchdog_action
assert "itlPeerCacheTimer = timer;" in watchdog_action

# Verify itlAWDLUmiPending is written strictly inside configurationLock in both storeUnicastMI and takeUnicastMI.
assert store_body.index("IOLockLock(configurationLock)") < store_body.index("itlAWDLUmiPending") < store_body.index("IOLockUnlock(configurationLock)")
assert take_body.index("IOLockLock(configurationLock)") < take_body.index("itlAWDLUmiPending") < take_body.index("IOLockUnlock(configurationLock)")

harness = f'''
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

struct IOSimpleLock {{
    bool held = false;
    unsigned locks = 0;
}};
static void IOSimpleLockLock(IOSimpleLock *l) {{ assert(!l->held); l->held = true; ++l->locks; }}
static void IOSimpleLockUnlock(IOSimpleLock *l) {{ assert(l->held); l->held = false; }}

struct IOLock {{
    bool held = false;
}};
static void IOLockLock(IOLock *l) {{ assert(!l->held); l->held = true; }}
static void IOLockUnlock(IOLock *l) {{ assert(l->held); l->held = false; }}

static void *IOMalloc(size_t n) {{ return std::malloc(n); }}
static void IOFree(void *p, size_t) {{ std::free(p); }}

struct IOTimerEventSource {{
    IOSimpleLock *spinlock = nullptr;
    int refcount = 1;
    unsigned retainsInLock = 0;
    unsigned timeoutsOutOfLock = 0;
    unsigned releasesOutOfLock = 0;
    void retain() {{
        assert(spinlock && spinlock->held);
        ++refcount;
        ++retainsInLock;
    }}
    void setTimeoutUS(uint32_t) {{
        assert(spinlock && !spinlock->held);
        assert(refcount >= 2);
        ++timeoutsOutOfLock;
    }}
    void release() {{
        assert(spinlock && !spinlock->held);
        assert(refcount > 0);
        --refcount;
        ++releasesOutOfLock;
    }}
}};

static IOSimpleLock *itlUmiTxLock = nullptr;
static IOTimerEventSource *itlUmiStatusTimer = nullptr;
static IOTimerEventSource *itlPeerCacheTimer = nullptr;
static volatile uint32_t itlAWDLUmiPending = 0;

{umi_kick_body}
{peer_kick_body}

struct ItlAWDLInterface {{
    IOLock *configurationLock = nullptr;
    uint8_t umiBody[256]{{}};
    size_t umiLength = 0;
    uint8_t umiPeer[6]{{}};
    uint64_t umiAtUS = 0;
    uint32_t umiStale = 0, umiBuildFailed = 0;
    unsigned statusNotes = 0;
    uint8_t lastBuildIwmChannel = 0;

    void publishUnicastMI() {{}}
    void noteUnicastMIStatus(const uint8_t *, bool) {{ ++statusNotes; }}
    bool buildMITLVs(const uint8_t *mi, size_t len, uint8_t *out, size_t cap, size_t *written, const uint8_t *, uint8_t iwmChannel = 0) {{
        lastBuildIwmChannel = iwmChannel;
        if (len > cap) return false;
        memcpy(out, mi, len);
        *written = len;
        return true;
    }}
    bool takeUnicastMI(uint8_t *output, size_t capacity, size_t *written, uint8_t peer[6], uint64_t nowUS,
                       const uint8_t *execSlots, uint8_t iwmChannel = 0);
}};

{take_body}

int main() {{
    IOSimpleLock lock;
    IOTimerEventSource umiTimer, peerTimer;
    umiTimer.spinlock = &lock;
    peerTimer.spinlock = &lock;
    itlUmiTxLock = &lock;
    itlUmiStatusTimer = &umiTimer;
    itlPeerCacheTimer = &peerTimer;

    // 1. Kicks retain under lock, setTimeoutUS + release outside lock.
    itlAWDLUmiStatusKick();
    itlAWDLPeerCacheKick();
    assert(umiTimer.refcount == 1 && umiTimer.retainsInLock == 1 &&
           umiTimer.timeoutsOutOfLock == 1 && umiTimer.releasesOutOfLock == 1);
    assert(peerTimer.refcount == 1 && peerTimer.retainsInLock == 1 &&
           peerTimer.timeoutsOutOfLock == 1 && peerTimer.releasesOutOfLock == 1);

    // 2. After clearing under lock (teardown), kicks are no-ops.
    IOSimpleLockLock(&lock);
    itlUmiStatusTimer = nullptr;
    itlPeerCacheTimer = nullptr;
    IOSimpleLockUnlock(&lock);
    itlAWDLUmiStatusKick();
    itlAWDLPeerCacheKick();
    assert(umiTimer.timeoutsOutOfLock == 1 && peerTimer.timeoutsOutOfLock == 1);

    // 3. takeUnicastMI clears itlAWDLUmiPending inside configurationLock.
    IOLock cfgLock;
    ItlAWDLInterface awdl;
    awdl.configurationLock = &cfgLock;
    const uint8_t peer[6] = {{1, 2, 3, 4, 5, 6}};
    const uint8_t payload[8] = {{0xaa, 0xbb, 0xcc, 0xdd, 1, 2, 3, 4}};
    memcpy(awdl.umiBody, payload, sizeof(payload));
    memcpy(awdl.umiPeer, peer, 6);
    awdl.umiLength = sizeof(payload);
    awdl.umiAtUS = 1000000ULL;
    itlAWDLUmiPending = 1;

    uint8_t out[32]{{}};
    uint8_t outPeer[6]{{}};
    size_t written = 0;
    assert(awdl.takeUnicastMI(out, sizeof(out), &written, outPeer, 1001000ULL, nullptr));
    assert(itlAWDLUmiPending == 0 && written == sizeof(payload) && memcmp(outPeer, peer, 6) == 0 && !cfgLock.held);
    assert(awdl.lastBuildIwmChannel == 0);

    // 4. takeUnicastMI forwards iwmChannel into buildMITLVs.
    memcpy(awdl.umiBody, payload, sizeof(payload));
    memcpy(awdl.umiPeer, peer, 6);
    awdl.umiLength = sizeof(payload);
    awdl.umiAtUS = 1002000ULL;
    itlAWDLUmiPending = 1;
    written = 0;
    memset(out, 0, sizeof(out));
    memset(outPeer, 0, sizeof(outPeer));
    assert(awdl.takeUnicastMI(out, sizeof(out), &written, outPeer, 1003000ULL, nullptr, 149));
    assert(itlAWDLUmiPending == 0 && written == sizeof(payload) && memcmp(outPeer, peer, 6) == 0 && !cfgLock.held);
    assert(awdl.lastBuildIwmChannel == 149);

    std::puts("awdl_umi_sync: UMI pending lock ordering and timer kick/teardown passed (host mocks only)");
    return 0;
}}
'''

with tempfile.TemporaryDirectory(prefix="forbidden-umi-sync-") as d:
    cpp = Path(d) / "test.cpp"
    exe = Path(d) / "test"
    cpp.write_text(harness)
    subprocess.run([
        "xcrun", "clang++", "-std=c++14", "-fsanitize=address,undefined",
        str(cpp), "-o", str(exe),
    ], check=True)
    subprocess.run([str(exe)], check=True)
