#!/usr/bin/env python3
"""The Read Clock answer (-btleadvclock) in BTLEAdvFixup/kern_start.cpp, run as it is in the source.

Takes rewriteCompletion()'s Read Clock block out of kern_start.cpp and compiles it with a simulated USB buffer, then
checks where patched_device_request notes the command, and that nothing of it runs without the flag.
"""
import subprocess
import tempfile
from pathlib import Path

root = Path(__file__).resolve().parents[1]
src = (root / "BTLEAdvFixup/kern_start.cpp").read_text()


def braces(text: str, start: int) -> str:
    depth = 0
    for i in range(text.index("{", start), len(text)):
        depth += {"{": 1, "}": -1}.get(text[i], 0)
        if depth == 0:
            return text[start:i + 1]
    raise RuntimeError("unbalanced")


def function(signature: str) -> str:
    pos = 0
    while True:
        start = src.index(signature, pos)
        if src.index("{", start) < src.index(";", start):
            return braces(src, start)
        pos = start + 1


completion = function("static void rewriteCompletion(")
block = braces(completion, completion.index("if (patchClock && held && bytesTransferred >= 6) {"))
request = function("static IOReturn patched_device_request(")

harness = r'''
#include <BTLEAdvClock.hpp>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#include <algorithm>
using std::min;
static int locked = 0;
struct IOSimpleLock {} lockObject, *lengthLock = &lockObject;
static void IOSimpleLockLock(IOSimpleLock *) { assert(!locked); locked = 1; }
static void IOSimpleLockUnlock(IOSimpleLock *) { assert(locked); locked = 0; }
static std::map<std::string, uint32_t> notes;
static void noteHook(const char *key, uint32_t value) { assert(!locked); notes[key] = value; }
static void noteChanged(const char *key, uint32_t value, uint32_t &seen) { if (value != seen) { seen = value; noteHook(key, value); } }
static uint32_t bumpCounter(uint32_t &c) { return ++c; }
static uint64_t now = 7000000000ULL;
static uint64_t nowNanoseconds() { return now; }
static bool patchClock = true;
static BTLEAdv::ReadClockQueue clockQueue {};
static uint32_t clockFailures {}, clockReadsSeen {}, clockFixesSeen {}, clockStatusSeen = UINT32_MAX, clockHandleSeen = UINT32_MAX;
static int writes = 0;
struct IOMemoryDescriptor {
    std::vector<uint8_t> d;
    size_t readBytes(size_t o, void *p, size_t n) { assert(!locked && o + n <= d.size()); memcpy(p, &d[o], n); return n; }
    size_t writeBytes(size_t o, const void *p, size_t n) { assert(!locked && o + n <= d.size()); ++writes; memcpy(&d[o], p, n); return n; }
};
static std::vector<uint8_t> complete(std::vector<uint8_t> event, bool held = true) {
    IOMemoryDescriptor storage {event}, *buffer = &storage;
    const uint32_t bytesTransferred = uint32_t(event.size());
    writes = 0;
    (void)buffer;
    BLOCK
    return storage.d;
}
int main() {
    typedef std::vector<uint8_t> E;
    const uint8_t ask[] = {0x07, 0x14, 3, 0x00, 0x02, 0};
    const E answer {0x0e, 12, 1, 0x07, 0x14, 0, 0, 0, 1, 2, 3, 4, 0, 0}, fixed {0x0e, 12, 1, 0x07, 0x14, 0, 0, 2, 1, 2, 3, 4, 0, 0};
    BTLEAdv::noteReadClock(clockQueue, ask, 6, now);
    // Events that aren't the answer, whatever their length, and a read this call has no hold on.
    for (E e : {E {1, 1, 0}, E {0x0e, 4, 1, 3, 12, 0}, E {0x0f, 4, 0, 1, 1, 4}, E(40, 0x3e)})
        assert(complete(e) == e && !writes);
    E longer = answer; longer.push_back(9);
    assert(complete(longer) == longer && complete(answer, false) == answer && !writes && notes.empty());
    // The answer: two bytes written, and what the controller said is published.
    assert(complete(answer) == fixed && writes == 1);
    assert(notes["BTLEAdvClockReads"] == 1 && notes["BTLEAdvClockFixes"] == 1 && !notes["BTLEAdvClockStatus"] &&
           notes.count("BTLEAdvClockHandle") && !notes["BTLEAdvClockHandle"] && !notes.count("BTLEAdvClockFailures"));
    // Without the flag nothing is read or changed.
    patchClock = false;
    BTLEAdv::noteReadClock(clockQueue, ask, 6, now);
    assert(complete(answer) == answer && !writes && clockQueue.count == 1);
    puts("btleadv clock hook: ok");
}
'''
with tempfile.TemporaryDirectory() as tmp:
    cpp = Path(tmp) / "clock_hook.cpp"
    cpp.write_text(harness.replace("BLOCK", block))
    exe = Path(tmp) / "clock_hook"
    subprocess.run(["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-Wno-unused-const-variable",
                    "-fsanitize=address,undefined", "-I" + str(root / "BTLEAdvFixup"), str(cpp), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)

# Noted before the command goes out, since its answer can arrive before the call returns, and only with the flag.
forward = request.index("const IOReturn result = FunctionCast(patched_device_request, orig_device_request)")
assert request.index("if (patchClock && lengthLock && forwardOp == BTLEAdv::kOpReadClock) {") < \
    request.index("clockNoted = BTLEAdv::noteReadClock(clockQueue") < forward < request.index("BTLEAdv::forgetReadClock(clockQueue)")
assert src.count("noteReadClock(clockQueue") == 1
# A reset and another controller start over, and an answer is looked at while one is waited for.
assert request.count("clockQueue.count = 0;") == 2
assert "|| BTLEAdv::readClockWaits(clockQueue);" in completion
assert 'patchClock = checkKernelArgument("-btleadvclock");' in src and "static bool patchClock {};" in src
