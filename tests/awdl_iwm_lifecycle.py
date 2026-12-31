# SPDX-License-Identifier: GPL-2.0-or-later
"""Exercise the production iwm AWDL lifecycle against host firmware stubs."""

from pathlib import Path
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]


class IwmAwdlLifecycleTests(unittest.TestCase):
    def test_compiled_lifecycle(self):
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
        with tempfile.TemporaryDirectory(prefix="forbiddenitlwm-iwm-lifecycle-") as directory:
            cpp = Path(directory) / "test.cpp"
            executable = Path(directory) / "test"
            cpp.write_text(fixture.replace("// DRIVER_IMPLEMENTATIONS", "\n".join(methods)))
            subprocess.run([
                "xcrun", "clang++", "-std=c++14", "-Wall", "-Wextra", "-Werror",
                "-fsanitize=address,undefined", "-I", str(ROOT / "include"), str(cpp),
                "-o", str(executable),
            ], check=True)
            subprocess.run([str(executable)], check=True, timeout=10)


if __name__ == "__main__":
    unittest.main()
