"""tools/pi_test.py against the host control server."""

from __future__ import annotations

import pathlib
import subprocess
import sys
import unittest

from hostserver import HostServerCase

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
TOOL = REPO_ROOT / "tools" / "pi_test.py"
sys.path.insert(0, str(REPO_ROOT / "tools"))

import pi_test  # noqa: E402


class PiTestTests(HostServerCase):
    def run_tool(self, c, *args: str) -> subprocess.CompletedProcess:
        return subprocess.run(
            [sys.executable, str(TOOL), "--host", "127.0.0.1", "--port",
             str(c.sock.getpeername()[1]), "--logs", str(self.root / "logs"),
             *args], capture_output=True, text=True, timeout=120)

    def test_refuses_a_card_that_is_not_a_development_card(self) -> None:
        c = self.start()
        r = self.run_tool(c, "--no-kernel")
        self.assertEqual(r.returncode, 2, r.stderr)
        self.assertIn("not a development card", r.stderr)

    def test_runs_the_suite_without_a_kernel(self) -> None:
        c = self.start("--firmware")
        r = self.run_tool(c, "--no-kernel", "--only", "boot_electron")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("boot_electron  SKIP", r.stdout)
        r = self.run_tool(c, "--no-kernel", "--only", "nonesuch")
        self.assertEqual(r.returncode, 2)

    def test_sends_a_kernel_and_waits_for_the_restart(self) -> None:
        c = self.start("--firmware")
        kernel = self.root.parent / "test-kernel.img"
        kernel.write_bytes(b"\0" * 100 + b"ACORNBUILD:host\0" + b"\0" * 100)
        self.addCleanup(kernel.unlink)
        r = self.run_tool(c, "--kernel", str(kernel), "--only", "boot_electron")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("build host", r.stdout)
        self.assertEqual((self.root / "kernel8-rpi4.img").read_bytes(),
                         kernel.read_bytes())

    def test_a_kernel_with_another_build_is_refused(self) -> None:
        c = self.start("--firmware")
        kernel = self.root.parent / "test-kernel2.img"
        kernel.write_bytes(b"ACORNBUILD:other build\0")
        self.addCleanup(kernel.unlink)
        r = self.run_tool(c, "--kernel", str(kernel))
        self.assertEqual(r.returncode, 2)
        self.assertIn("not other build", r.stderr)

    def test_build_id_of_an_image(self) -> None:
        self.assertEqual(pi_test.kernel_build_id(b"xxACORNBUILD:v1 2026\0yy"),
                         "v1 2026")
        with self.assertRaises(pi_test.Refused):
            pi_test.kernel_build_id(b"no marker here")


if __name__ == "__main__":
    unittest.main()
