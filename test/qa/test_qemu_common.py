"""The helpers the QEMU scripts share, without starting QEMU."""

from __future__ import annotations

import pathlib
import sys
import tempfile
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "tools"))
sys.path.insert(0, str(REPO_ROOT / "tools" / "qa"))

import fat_image  # noqa: E402
import qemu_common  # noqa: E402


class CardTests(unittest.TestCase):
    def test_config_and_files_reach_the_card(self) -> None:
        with tempfile.TemporaryDirectory() as d:
            scratch = pathlib.Path(d)
            blob = scratch / "blob.bin"
            blob.write_bytes(b"x" * 100)
            card = scratch / "card.img"
            qemu_common.make_card(card, scratch, config="machine = modelb\n",
                                  config_name="config/acorn.ini",
                                  files=((blob, "DATA/BLOB.BIN"),), quiet=True)
            volume = fat_image.FatVolume(card)
            try:
                self.assertIsNotNone(volume.find("config/acorn.ini"))
                self.assertIsNotNone(volume.find("DATA/BLOB.BIN"))
            finally:
                volume.close()


class WaitTests(unittest.TestCase):
    def machine(self, serial: pathlib.Path):
        m = qemu_common.Machine.__new__(qemu_common.Machine)
        m.serial = serial
        m.seen = 0

        class Alive:
            def poll(self) -> None:
                return None

        m.process = Alive()
        return m

    def test_wait_for_continues_after_the_last_match(self) -> None:
        with tempfile.TemporaryDirectory() as d:
            serial = pathlib.Path(d) / "serial.log"
            serial.write_text("boot\nready\nready again\n")
            m = self.machine(serial)
            m.wait_for("ready", timeout=1)
            self.assertEqual(m.seen, len("boot\nready"))
            m.wait_for("ready", timeout=1)
            with self.assertRaises(RuntimeError):
                m.wait_for("ready", timeout=0.3)

    def test_descendants_finds_children(self) -> None:
        import os
        import subprocess
        child = subprocess.Popen(["sleep", "5"])
        try:
            self.assertIn(child.pid, qemu_common.descendants(os.getpid()))
        finally:
            child.kill()
            child.wait()


if __name__ == "__main__":
    unittest.main()
