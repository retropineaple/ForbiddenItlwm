"""Exercise ItlIwx::enable and ItlIwx::iwx_activate directly under ASan/UBSan."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
cpp = (root / "itlwm/hal_iwx/ItlIwx.cpp").read_text()

sigs = (
    "IOReturn ItlIwx::enable(IONetworkInterface *netif)",
    "int ItlIwx::\niwx_activate(struct iwx_softc *sc, int act)",
)
bodies = []
for sig in sigs:
    i = cpp.index(sig)
    bodies.append(cpp[i:cpp.index("\n}", i) + 2])

with tempfile.TemporaryDirectory(prefix="forbidden-iwx-wakeup-") as d:
    path = Path(d)
    (path / "iwx_enable_wakeup.inc").write_text("\n\n".join(bodies))
    for label, extra in (("wcl", ["-DAIRPORT_WCL=1"]), ("non-wcl", [])):
        prog = path / f"test-{label}"
        subprocess.run(
            [
                "xcrun", "clang++", "-std=c++14", "-Wall", "-Wextra", "-Werror",
                "-Wno-unused-parameter", "-fsanitize=address,undefined",
                *extra, "-I", d,
                str(root / "tests/iwx_enable_wakeup_host.cpp"),
                "-o", str(prog),
            ],
            check=True,
        )
        subprocess.run([str(prog)], check=True, timeout=10)
