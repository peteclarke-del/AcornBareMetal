from __future__ import annotations

import contextlib
import io
import os
import pathlib
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

from acorn_installer import privileged, write_helper
from acorn_installer.card import make_card

NODE = {"name": "sdb", "type": "disk", "size": 20 * 1024 * 1024, "rm": True,
        "tran": "usb", "model": "SD Reader", "mountpoints": [None]}


class Helper(unittest.TestCase):
    def setUp(self) -> None:
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.tmp = pathlib.Path(tmp.name)
        self.image = self.tmp / "card.img"
        self.image.write_bytes(os.urandom(3 * 1024 * 1024))
        self.target = self.tmp / "target"
        self.target.write_bytes(b"\0" * NODE["size"])
        self.node = dict(NODE, path=str(self.target))
        self.addCleanup(setattr, make_card, "PROGRESS_JSON", False)

    def run_main(self, *argv: str, env=None) -> tuple[int, str, str]:
        out, err = io.StringIO(), io.StringIO()
        with contextlib.ExitStack() as stack:
            stack.enter_context(mock.patch.object(
                make_card, "find_device",
                return_value=(self.target, self.node)))
            stack.enter_context(mock.patch.object(
                make_card, "lsblk_devices", return_value=[self.node]))
            stack.enter_context(mock.patch.dict(os.environ, env or {}))
            stack.enter_context(contextlib.redirect_stdout(out))
            stack.enter_context(contextlib.redirect_stderr(err))
            code = write_helper.main(list(argv), require_root=False)
        return code, out.getvalue(), err.getvalue()

    def test_writes_and_verifies(self) -> None:
        code, out, _ = self.run_main(
            "--image", str(self.image), "--device", "/dev/sdb",
            "--progress-json")
        self.assertEqual(code, 0)
        self.assertIn("written and verified", out)
        self.assertEqual(
            self.target.read_bytes()[:self.image.stat().st_size],
            self.image.read_bytes())
        self.assertIn('"verify"', out)

    def test_mismatch_is_reported(self) -> None:
        real = os.posix_fadvise

        def corrupt(fd, *rest):
            os.pwrite(fd, bytes([os.pread(fd, 1, 5)[0] ^ 0xFF]), 5)
            return real(fd, *rest)

        with mock.patch.object(os, "posix_fadvise", corrupt):
            code, _, err = self.run_main(
                "--image", str(self.image), "--device", "/dev/sdb")
        self.assertEqual(code, 2)
        self.assertIn("verification failed", err)

    def test_refuses_a_link_a_directory_and_a_missing_image(self) -> None:
        link = self.tmp / "link.img"
        link.symlink_to(self.image)
        for bad in (link, self.tmp, self.tmp / "none.img"):
            code, _, err = self.run_main(
                "--image", str(bad), "--device", "/dev/sdb")
            self.assertEqual(code, 2, bad)
            self.assertIn("error:", err)
        self.assertEqual(self.target.read_bytes(), b"\0" * NODE["size"])

    def test_refuses_a_disk_other_than_the_confirmed_one(self) -> None:
        for flag, value in (("--size", str(NODE["size"] + 1)),
                            ("--model", "Other Reader")):
            code, _, err = self.run_main(
                "--image", str(self.image), "--device", "/dev/sdb",
                flag, value)
            self.assertEqual(code, 2, flag)
            self.assertIn("not the disk that was confirmed", err)
        self.assertEqual(self.target.read_bytes(), b"\0" * NODE["size"])
        code, _, _ = self.run_main(
            "--image", str(self.image), "--device", "/dev/sdb",
            "--size", str(NODE["size"]), "--model", "SD Reader")
        self.assertEqual(code, 0)

    def test_write_command_carries_the_confirmed_disk(self) -> None:
        command = privileged.write_command(
            pathlib.Path("/c/card.img"), "/dev/sdb", 123, "SD Reader")
        self.assertEqual(command[-4:], ["--size", "123", "--model", "SD Reader"])

    def test_refuses_an_image_that_is_not_the_callers(self) -> None:
        code, _, err = self.run_main(
            "--image", str(self.image), "--device", "/dev/sdb",
            env={"PKEXEC_UID": str(os.getuid() + 1)})
        self.assertEqual(code, 2)
        self.assertIn("not your file", err)
        code, *_ = self.run_main(
            "--image", str(self.image), "--device", "/dev/sdb",
            env={"PKEXEC_UID": str(os.getuid())})
        self.assertEqual(code, 0)

    def test_refused_disk_is_not_written(self) -> None:
        self.node["rm"] = False
        self.node["tran"] = "sata"
        with mock.patch.object(make_card, "find_device",
                               side_effect=make_card.CardError("refusing")):
            code, _, err = self.run_main(
                "--image", str(self.image), "--device", "/dev/sda")
        self.assertEqual(code, 2)
        self.assertIn("refusing", err)

    def test_needs_root(self) -> None:
        if os.geteuid() == 0:
            self.skipTest("running as root")
        done = subprocess.run(
            [sys.executable, "-I", "-B", str(privileged.WRITE_HELPER),
             "--image", str(self.image), "--device", "/dev/null"],
            capture_output=True, text=True)
        self.assertEqual(done.returncode, 2)
        self.assertIn("pkexec", done.stderr)

    def test_accepts_only_its_three_options(self) -> None:
        for extra in (["--force-large"], ["--yes"], ["--list"]):
            with contextlib.redirect_stderr(io.StringIO()), \
                    self.assertRaises(SystemExit):
                write_helper.parse(["--image", "a", "--device", "b", *extra])
        with contextlib.redirect_stderr(io.StringIO()), \
                self.assertRaises(SystemExit):
            write_helper.parse(["--image", "a"])


class Command(unittest.TestCase):
    def test_write_command_runs_the_helper_under_pkexec(self) -> None:
        command = privileged.write_command(pathlib.Path("/c/card.img"), "/dev/sdb")
        self.assertEqual(command[0], "pkexec")
        self.assertEqual(command[2:4], ["-I", "-B"])
        self.assertTrue(command[4].endswith("acorn_installer/write_helper.py"))
        self.assertEqual(command[5:], ["--image", "/c/card.img", "--device",
                                       "/dev/sdb", "--progress-json"])


if __name__ == "__main__":
    unittest.main()
