#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Exercise iwm's -itlawdlunassoc standalone path against host firmware stubs.

Compiles the same extracted production methods as awdl_iwm_lifecycle.py, this
time with ITL_AWDL_NATIVE and AIRPORT_VTD defined so the standalone branch of
iwm_awdl_tick() is included. Checks that, with no network joined, the listener
is rebuilt after the short settle, that no scan is started by the tick itself,
that a pending WCL scan or join keeps the listener off, and that recent AWDL
data marks the interface busy for WCL.
"""

from pathlib import Path
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]


class IwmUnassocTests(unittest.TestCase):
    def test_compiled_standalone_path(self):
        source = (ROOT / "itlwm/hal_iwm/ItlIwm.cpp").read_text()
        methods = []
        for signature in (
            "bool ItlIwm::iwm_awdl_multi_phy_setup(",
            "bool ItlIwm::iwm_awdl_active(",
            "void ItlIwm::iwm_awdl_fault(",
            "void ItlIwm::iwm_awdl_reset(",
            "int ItlIwm::iwm_awdl_remove(",
            "int ItlIwm::iwm_awdl_leave(",
            "void ItlIwm::iwm_awdl_tick(",
        ):
            start = source.index(signature)
            end = source.index("\n}\n", start) + 3
            methods.append(source[start:end])

        fixture = (ROOT / "tests/awdl_iwm_lifecycle_host.cpp").read_text()
        with tempfile.TemporaryDirectory(prefix="forbiddenitlwm-iwm-unassoc-") as directory:
            cpp = Path(directory) / "test.cpp"
            executable = Path(directory) / "test"
            cpp.write_text(fixture.replace("// DRIVER_IMPLEMENTATIONS", "\n".join(methods)))
            subprocess.run([
                "xcrun", "clang++", "-std=c++14", "-Wall", "-Wextra", "-Werror",
                "-DITL_AWDL_NATIVE=1", "-DAIRPORT_VTD=1",
                "-fsanitize=address,undefined", "-I", str(ROOT / "include"), str(cpp),
                "-o", str(executable),
            ], check=True)
            subprocess.run([str(executable)], check=True, timeout=10)


if __name__ == "__main__":
    unittest.main()
