"""Exercise the hybrid Auto Unlock response parser and key-install path (extracted from ItlIwx.cpp)."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / "itlwm/hal_iwx/ItlIwx.cpp").read_text()

start = source.index("static constexpr size_t kItlHybridResponseLen[3]")
end = source.index("static bool itlHybridTimingConsistent", start)
parser = source[start:end]
median_start = source.index("static int32_t itlHybridMedian3(")
median_end = source.index("\n}\n", median_start) + 3
median = source[median_start:median_end]

program = r'''
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>
''' + parser + median + r'''
static void append(std::vector<uint8_t> &v, const std::vector<uint8_t> &bytes)
{
    v.insert(v.end(), bytes.begin(), bytes.end());
}
static void appendTlv(std::vector<uint8_t> &v, uint8_t tag, const std::vector<uint8_t> &value)
{
    v.push_back(tag);
    v.push_back(uint8_t(value.size()));
    append(v, value);
}
static void appendVendor(std::vector<uint8_t> &v, const std::vector<uint8_t> &nested)
{
    v.push_back(0xdd);
    v.push_back(uint8_t(5 + nested.size()));
    const uint8_t id[5] = {0x00, 0x17, 0xf2, 0x0b, 0x01};
    append(v, std::vector<uint8_t>(id, id + 5));
    append(v, nested);
}
static std::vector<uint8_t> header()
{
    std::vector<uint8_t> v(20, 0);
    v[0] = 9;   // category
    v[1] = 33;  // action
    v[2] = 0x42;
    v[3] = 0x01;
    return v;
}
static std::vector<uint8_t> response0()
{
    std::vector<uint8_t> v = header();
    const uint8_t ce[11] = {0xce, 0x09, 0x00, 0xb2, 0x06, 0x00, 0x00, 0x1c, 0x34, 0x00, 0x00};
    append(v, std::vector<uint8_t>(ce, ce + sizeof(ce)));
    std::vector<uint8_t> nested;
    appendTlv(nested, 3, std::vector<uint8_t>(0x84, 0x5a));
    appendTlv(nested, 2, std::vector<uint8_t>(14, 0x11));
    appendVendor(v, nested);
    assert(v.size() == 188);
    return v;
}
static std::vector<uint8_t> response1()
{
    std::vector<uint8_t> v = header();
    std::vector<uint8_t> nested;
    appendTlv(nested, 2, std::vector<uint8_t>(6, 0x22));
    appendTlv(nested, 3, std::vector<uint8_t>(0x84, 0x33));
    appendVendor(v, nested);
    assert(v.size() == 169);
    return v;
}
static std::vector<uint8_t> response2(uint32_t elapsed)
{
    std::vector<uint8_t> v = header();
    std::vector<uint8_t> first;
    appendTlv(first, 2, std::vector<uint8_t>(6, 0x44));
    appendVendor(v, first);
    assert(v.size() == 35);
    std::vector<uint8_t> value(0x4d, 0);
    value[0] = 1;
    value[4] = 0x47;
    value[12] = uint8_t(elapsed);
    value[13] = uint8_t(elapsed >> 8);
    std::vector<uint8_t> second;
    appendTlv(second, 7, value);
    appendVendor(v, second);
    assert(v.size() == 121);
    return v;
}
static bool parse(const std::vector<uint8_t> &v, uint32_t slot, ItlHybridResponseInfo *info = nullptr)
{
    ItlHybridResponseInfo local;
    return itlHybridParseResponse(v.data(), v.size(), slot, info ? info : &local);
}
int main()
{
    ItlHybridResponseInfo info;
    {
        const auto v = response0();
        assert(parse(v, 0, &info) && info.dialog == 0x42 && info.followup == 1 && !info.hasElapsed);
        auto bad = v; bad[0] = 8; assert(!parse(bad, 0));
        bad = v; bad[1] = 32; assert(!parse(bad, 0));
        bad = v; bad.pop_back(); assert(!parse(bad, 0));
        bad = v; bad[31 + 2 + 2] = 0x18; assert(!parse(bad, 0));   // wrong vendor OUI
        bad = v; bad[20] = 0xcf; assert(!parse(bad, 0));
        bad = v; bad[172] = 9; assert(!parse(bad, 0));              // unknown TLV tag
    }
    {
        const auto v = response1();
        assert(parse(v, 1, &info) && info.dialog == 0x42 && info.followup == 1);
        auto bad = v; bad.resize(168); assert(!parse(bad, 1));
        bad = v; bad[20] = 0x00; assert(!parse(bad, 1));           // not a vendor IE
    }
    {
        const auto v = response2(5000);
        assert(parse(v, 2, &info) && info.hasElapsed && info.elapsedUS == 5000);
        auto bad = v; bad.resize(120); assert(!parse(bad, 2));
        bad = response2(0); assert(!parse(bad, 2));
        bad = response2(5000); bad[35 + 2 + 2 + 4] = 0x48; assert(!parse(bad, 2));
    }
    assert(!itlHybridParseResponse(nullptr, 0, 0, &info));
    assert(!parse(response0(), 3));
    assert(itlHybridMedian3(1, 2, 3) == 2);
    assert(itlHybridMedian3(3, 1, 2) == 2);
    assert(itlHybridMedian3(-5, -1, -3) == -3);
    puts("auto unlock hybrid parser: layouts, bounds and fields OK");
}
'''
with tempfile.TemporaryDirectory(prefix="forbidden-hybrid-parser-") as directory:
    src, out = Path(directory) / "test.cpp", Path(directory) / "test"
    src.write_text(program)
    subprocess.run(["xcrun", "clang++", "-std=c++14", "-fsanitize=address,undefined",
                    str(src), "-o", str(out)], check=True)
    subprocess.run([str(out)], check=True, env={"ASAN_OPTIONS": "detect_leaks=0"})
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
