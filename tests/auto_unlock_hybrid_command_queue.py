"""Exercise the hybrid Auto Unlock command ring (extracted from ItlIwx.cpp)."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / "itlwm/hal_iwx/ItlIwx.cpp").read_text()
cmd_start = source.index("struct ItlHybridCmd {")
cmd_end = source.index("};", cmd_start) + 2
cmd_type = source[cmd_start:cmd_end]
globals_start = source.index("static constexpr uint32_t kItlHybridCmdQueueLen")
globals_end = source.index("static volatile uint32_t itlHybridCmdDropped;", globals_start) + len("static volatile uint32_t itlHybridCmdDropped;")
queue_globals = source[globals_start:globals_end]
funcs_start = source.index("static bool itlHybridReadCmd(")
funcs_end = source.index("static void itlHybridPublish()", funcs_start)
queue_funcs = source[funcs_start:funcs_end]

program = r"""
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
static void itlHybridWipe(void *ptr, size_t len) {
    volatile uint8_t *p = static_cast<volatile uint8_t *>(ptr);
    while (len--) *p++ = 0;
}
""" + cmd_type + "\n" + queue_globals + "\n" + queue_funcs + r"""
int main() {
    ItlHybridCmd cmd, out;
    memset(&cmd, 0, sizeof(cmd));
    cmd.sessionId = 1;
    cmd.channel = 6;
    cmd.peer[0] = 0x42;
    cmd.key[0] = 0xaa;
    assert(itlHybridPushCmd(&cmd));
    memset(&cmd, 0, sizeof(cmd));
    cmd.sessionId = 2;
    cmd.cancel = 1;
    assert(itlHybridPushCmd(&cmd));
    assert(itlHybridReadCmd(&out) && out.sessionId == 1 && out.channel == 6 && out.key[0] == 0xaa);
    itlHybridPopCmd();
    assert(itlHybridReadCmd(&out) && out.sessionId == 2 && out.cancel == 1);
    itlHybridPopCmd();
    assert(!itlHybridReadCmd(&out));

    for (unsigned i = 0; i < kItlHybridCmdQueueLen; ++i) {
        memset(&cmd, 0, sizeof(cmd));
        cmd.sessionId = 100 + i;
        assert(itlHybridPushCmd(&cmd));
    }
    memset(&cmd, 0, sizeof(cmd));
    cmd.sessionId = 999;
    assert(!itlHybridPushCmd(&cmd));
    assert(itlHybridCmdDropped == 1);
    for (unsigned i = 0; i < kItlHybridCmdQueueLen; ++i) {
        assert(itlHybridReadCmd(&out) && out.sessionId == 100 + i);
        itlHybridPopCmd();
    }
    assert(!itlHybridReadCmd(&out));
    assert(itlHybridPushCmd(&cmd));
    assert(itlHybridReadCmd(&out) && out.sessionId == 999);
    itlHybridPopCmd();
    assert(!itlHybridPushCmd(nullptr));
    memset(&cmd, 0, sizeof(cmd));
    assert(!itlHybridPushCmd(&cmd));
    puts("auto unlock hybrid command queue: FIFO, wrap and overflow OK");
}
"""
with tempfile.TemporaryDirectory(prefix="forbidden-hybrid-queue-") as directory:
    src, out = Path(directory) / "test.cpp", Path(directory) / "test"
    src.write_text(program)
    subprocess.run(["xcrun", "clang++", "-std=c++14", "-fsanitize=address,undefined",
                    str(src), "-o", str(out)], check=True)
    subprocess.run([str(out)], check=True, env={"ASAN_OPTIONS": "detect_leaks=0"})
