"""The helpers the QEMU scripts share, without starting QEMU."""

from __future__ import annotations

import json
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
            # A stand-in for the one ROM the card builder insists on, so the
            # check runs without the private ROM set.
            (scratch / "os.rom").write_bytes(bytes(16384))
            index = scratch / "index.json"
            index.write_text(json.dumps(
                {"assets": {"modelb_mos_rom": {"path": "os.rom"}}}))
            card = scratch / "card.img"
            qemu_common.make_card(card, scratch, config="machine = modelb\n",
                                  config_name="config/acorn.ini",
                                  files=((blob, "DATA/BLOB.BIN"),),
                                  args=("--asset-index", str(index),
                                        "--asset-root", str(scratch)),
                                  quiet=True)
            volume = fat_image.FatVolume(card)
            try:
                self.assertIsNotNone(volume.find("config/acorn.ini"))
                self.assertIsNotNone(volume.find("DATA/BLOB.BIN"))
            finally:
                volume.close()


def ppm(width: int, height: int, lit: list[tuple[int, int]]) -> bytes:
    data = bytearray(width * height * 3)
    for x, y in lit:
        at = (y * width + x) * 3
        data[at:at + 3] = b"\xff\xff\xff"
    return b"P6\n%d %d\n255\n" % (width, height) + bytes(data)


class LogColumnTests(unittest.TestCase):
    def test_counts_only_the_left_strip_above_the_foot(self) -> None:
        lit = [(x, 100) for x in range(50)]
        lit += [(400, 100), (5, 700), (qemu_common.LOG_STRIP_WIDTH, 100)]
        self.assertEqual(qemu_common.log_column_pixels(ppm(1280, 720, lit)), 50)

    def test_an_empty_screen_is_not_a_drawn_column(self) -> None:
        self.assertEqual(qemu_common.log_column_pixels(ppm(1280, 720, [])), 0)
        self.assertFalse(qemu_common.log_column_intact(0, 0))

    def test_intact_means_present_and_not_collapsed(self) -> None:
        self.assertTrue(qemu_common.log_column_intact(0, 40))
        self.assertTrue(qemu_common.log_column_intact(100, 60))
        self.assertFalse(qemu_common.log_column_intact(100, 40))
        self.assertFalse(qemu_common.log_column_intact(10, 29))
        self.assertFalse(qemu_common.log_column_intact(100, 400))
        self.assertTrue(qemu_common.log_column_intact(0, 291))
        self.assertTrue(qemu_common.log_column_intact(100, 250))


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
