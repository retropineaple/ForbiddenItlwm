"""Exercise the hybrid Auto Unlock key-install path (extracted from ItlIwx.cpp)."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / "itlwm/hal_iwx/ItlIwx.cpp").read_text()

# Key-install retries must retain the session key until a retry succeeds or teardown wipes it.
key_start = source.index("static bool itlHybridInstallKey(ItlIwx *that, struct iwx_softc *sc, const uint8_t *key)")
depth = 0
key_end = key_start
for i in range(key_start, len(source)):
    if source[i] == "{":
        depth += 1
    elif source[i] == "}":
        depth -= 1
        if depth == 0:
            key_end = i + 1
            break
key_fn = source[key_start:key_end]

key_program = r"""
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#define IWX_MONITOR_STA_ID 12
struct ItlIwx;
struct iwx_softc;
struct {
    bool pnInit = true;
    uint64_t nextPn = 1;
    uint8_t key[16] = {};
    bool keyInstalled = false;
    bool txKeyAttempted = false;
    bool rxKeyInstalled = false;
    int32_t rxSlot = -1;
    uint8_t rxStaId = 0;
    uint8_t peer[6] = {};
} itlHybrid;
static int txFail, attachFail, rxFail, releaseCalls, txInstalls, rxInstalls;
static void itlHybridInitPnSeed() { itlHybrid.pnInit = true; }
static void itlHybridWipe(void *ptr, size_t len) {
    volatile uint8_t *p = static_cast<volatile uint8_t *>(ptr);
    while (len--) *p++ = 0;
}
static bool itlHybridInstallKeyOn(ItlIwx *, iwx_softc *, uint8_t staId, const uint8_t *, uint64_t) {
    if (staId == IWX_MONITOR_STA_ID) {
        if (txFail) return false;
        ++txInstalls;
    } else {
        if (rxFail) return false;
        ++rxInstalls;
    }
    return true;
}
static bool itlHybridAttachRxStation(ItlIwx *, iwx_softc *) {
    if (attachFail) return false;
    itlHybrid.rxSlot = 1;
    itlHybrid.rxStaId = 6;
    return true;
}
static bool itlHybridReleaseKey(ItlIwx *, iwx_softc *) {
    ++releaseCalls;
    if (itlHybrid.keyInstalled || itlHybrid.txKeyAttempted) itlHybrid.txKeyAttempted = false;
    itlHybrid.keyInstalled = false;
    itlHybrid.rxKeyInstalled = false;
    itlHybridWipe(itlHybrid.key, sizeof(itlHybrid.key));
    return true;
}
""" + key_fn + r"""
static void reset() {
    memset(&itlHybrid, 0, sizeof(itlHybrid));
    itlHybrid.pnInit = true;
    itlHybrid.rxSlot = -1;
    for (unsigned i = 0; i < 16; ++i) itlHybrid.key[i] = uint8_t(i + 1);
    txFail = attachFail = rxFail = releaseCalls = txInstalls = rxInstalls = 0;
}
int main() {
    reset();
    txFail = 1;
    assert(!itlHybridInstallKey(nullptr, nullptr, itlHybrid.key));
    assert(itlHybrid.txKeyAttempted && !itlHybrid.keyInstalled);
    assert(itlHybrid.key[0] == 1 && itlHybrid.key[15] == 16);   // kept for the bounded retry
    txFail = 0;
    assert(itlHybridInstallKey(nullptr, nullptr, itlHybrid.key));
    assert(itlHybrid.keyInstalled && itlHybrid.rxKeyInstalled && !itlHybrid.txKeyAttempted);
    assert(txInstalls == 1 && rxInstalls == 1);
    assert(!memcmp(itlHybrid.key, "\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 16));
    reset(); attachFail = 1;
    assert(!itlHybridInstallKey(nullptr, nullptr, itlHybrid.key));
    assert(releaseCalls == 1);
    reset(); rxFail = 1;
    assert(!itlHybridInstallKey(nullptr, nullptr, itlHybrid.key));
    assert(releaseCalls == 1 && rxInstalls == 0);
    puts("auto unlock hybrid key install: retry key kept and failures cleaned up OK");
}
"""
with tempfile.TemporaryDirectory(prefix="forbidden-hybrid-key-") as directory:
    src, out = Path(directory) / "test.cpp", Path(directory) / "test"
    src.write_text(key_program)
    subprocess.run(["xcrun", "clang++", "-std=c++14", "-fsanitize=address,undefined",
                    str(src), "-o", str(out)], check=True)
    subprocess.run([str(out)], check=True, env={"ASAN_OPTIONS": "detect_leaks=0"})
