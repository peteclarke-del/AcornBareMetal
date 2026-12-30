"""tools/pi_test.py against the host control server."""

from __future__ import annotations

import pathlib
import subprocess
import sys
import unittest
from unittest import mock

from hostserver import HostServerCase

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
TOOL = REPO_ROOT / "tools" / "pi_test.py"
sys.path.insert(0, str(REPO_ROOT / "tools"))

import pi_perf  # noqa: E402
import pi_suite  # noqa: E402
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

    def test_the_old_kernel_is_kept(self) -> None:
        c = self.start("--firmware")
        old = self.root / "kernel8-rpi4.img"
        old.write_bytes(b"old kernel")
        kernel = self.root.parent / "test-kernel3.img"
        kernel.write_bytes(b"ACORNBUILD:host\0")
        self.addCleanup(kernel.unlink)
        r = self.run_tool(c, "--kernel", str(kernel), "--only", "boot_electron")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertEqual((self.root / "kernel8-rpi4.img.prev").read_bytes(),
                         b"old kernel")

    def test_a_kernel_with_another_build_is_refused(self) -> None:
        c = self.start("--firmware")
        kernel = self.root.parent / "test-kernel2.img"
        kernel.write_bytes(b"ACORNBUILD:other build\0")
        self.addCleanup(kernel.unlink)
        r = self.run_tool(c, "--kernel", str(kernel))
        self.assertEqual(r.returncode, 2)
        self.assertIn("not other build", r.stderr)

    def test_a_board_that_did_not_restart_is_not_taken_for_one_that_did(self) -> None:
        class Sock:
            def settimeout(self, _t): pass
            def recv(self, _n): return b""

        class Old:
            sock = Sock()
            def health(self): return {"uptime_s": "0"}
            def command(self, *_w): return "ok"
            def close(self): pass

        class Fresh:
            def __init__(self, up): self.up = up
            def health(self): return {"uptime_s": str(self.up)}
            def close(self): pass

        clock = iter(x * 1.0 for x in range(0, 2000, 4))
        with mock.patch.object(pi_test.time, "monotonic", lambda: next(clock)), \
                mock.patch.object(pi_test.time, "sleep"), \
                mock.patch.object(pi_test, "RESTART_SECONDS", 40):
            # Still counting from before the request: not restarted.
            ups = iter(range(100, 4000, 20))
            with mock.patch.object(pi_test.acorn_ctl, "connect",
                                   lambda *a: Fresh(next(ups))):
                with self.assertRaises(pi_test.Refused):
                    pi_test.restart(Old(), "h", 1, None)
            with mock.patch.object(pi_test.acorn_ctl, "connect",
                                   lambda *a: Fresh(3)):
                self.assertEqual(pi_test.restart(Old(), "h", 1, None).up, 3)

    def test_a_folder_left_by_a_dead_run_is_swept(self) -> None:
        c = self.start("--firmware")
        c.command("mkdir", "pitest")
        c.put("pitest/old.bin", b"left over")
        run = pi_suite.Run(c, machines=[], full=False)
        run.send("new.bin", b"x")
        self.assertEqual([n for n, _s, _d in c.ls("pitest")], ["new.bin"])
        self.assertEqual(run.clean(), [])
        self.assertFalse((self.root / "pitest").exists())

    def test_build_id_of_an_image(self) -> None:
        self.assertEqual(pi_test.kernel_build_id(b"xxACORNBUILD:v1 2026\0yy"),
                         "v1 2026")
        with self.assertRaises(pi_test.Refused):
            pi_test.kernel_build_id(b"no marker here")


class SoakJudgeTests(unittest.TestCase):
    GOOD = {"fields": "250", "late_ms": "0.40", "resyncs": "0", "throttled": "0x0"}

    def test_a_clean_window_passes(self) -> None:
        self.assertEqual(pi_perf.judge_window(self.GOOD), [])
        # Flags from before the window are history, not a fault now.
        self.assertEqual(pi_perf.judge_window({**self.GOOD, "throttled": "0x50000"}), [])

    def test_each_fault_is_named(self) -> None:
        self.assertIn("firmware throttle 0x5",
                      pi_perf.judge_window({**self.GOOD, "throttled": "0x5"})[0])
        self.assertIn("50 Hz missed",
                      pi_perf.judge_window({**self.GOOD, "fields": "200"})[0])
        self.assertIn("late", pi_perf.judge_window({**self.GOOD, "late_ms": "9.00"})[0])
        self.assertIn("resyncs", pi_perf.judge_window({**self.GOOD, "resyncs": "2"})[0])


if __name__ == "__main__":
    unittest.main()
