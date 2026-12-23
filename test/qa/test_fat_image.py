#!/usr/bin/env python3
"""Tests for the SD image writer used by the QEMU runs."""

from __future__ import annotations

import pathlib
import shutil
import subprocess
import sys
import tempfile
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "tools" / "qa"))

import fat_image  # noqa: E402


def have_tools() -> bool:
    try:
        fat_image.find_tool("sfdisk")
        fat_image.find_tool("mkfs.vfat")
    except RuntimeError:
        return False
    return True


@unittest.skipUnless(have_tools(), "sfdisk and mkfs.vfat are needed")
class FatImageTest(unittest.TestCase):
    def setUp(self) -> None:
        self._temp = tempfile.TemporaryDirectory()
        self.addCleanup(self._temp.cleanup)
        self.image = pathlib.Path(self._temp.name) / "sd.img"
        fat_image.create_image(self.image, 64)

    def test_files_read_back(self) -> None:
        files = {
            "BIG.BIN": bytes(range(256)) * 300,
            "SMALL.TXT": b"hello",
            "EMPTY.TXT": b"",
        }
        # Enough entries to grow the root directory past one cluster.
        for i in range(100):
            files[f"F{i:03d}.DAT"] = bytes([i]) * (i * 37)
        volume = fat_image.FatVolume(self.image)
        for name, data in files.items():
            volume.add_file(name, data)
        volume.close()

        volume = fat_image.FatVolume(self.image)
        try:
            for name, data in files.items():
                self.assertEqual(volume.read_file(name.lower()), data, name)
        finally:
            volume.close()

    def test_rejects_duplicates(self) -> None:
        volume = fat_image.FatVolume(self.image)
        try:
            volume.add_file("ONCE.TXT", b"x")
            with self.assertRaises(FileExistsError):
                volume.add_file("once.txt", b"y")
        finally:
            volume.close()

    def test_long_names(self) -> None:
        names = ["bcm2711-rpi-4-b.dtb", "bcm2711-rpi-400.dtb",
                 "overlays/bcm2712d0.dtbo", "Long Name Here.txt"]
        volume = fat_image.FatVolume(self.image)
        for i, name in enumerate(names):
            volume.add_file(name, bytes([i]) * 700)
        with self.assertRaises(FileExistsError):
            volume.add_file("BCM2711-RPI-4-B.DTB", b"x")
        volume.close()

        volume = fat_image.FatVolume(self.image)
        try:
            for i, name in enumerate(names):
                self.assertEqual(volume.read_file(name), bytes([i]) * 700)
        finally:
            volume.close()

    def test_folders(self) -> None:
        volume = fat_image.FatVolume(self.image)
        volume.add_file("ROMS/BBCB/OS12.ROM", b"os" * 8192)
        volume.add_file("ROMS/BASIC2.ROM", b"basic")
        for i in range(30):
            volume.add_file(f"DISCS/D{i:02d}.SSD", bytes([i]) * 2560)
        volume.close()

        volume = fat_image.FatVolume(self.image)
        try:
            self.assertEqual(volume.read_file("roms/bbcb/os12.rom"),
                             b"os" * 8192)
            self.assertEqual(volume.read_file("ROMS/BASIC2.ROM"), b"basic")
            self.assertEqual(volume.read_file("DISCS/D29.SSD"),
                             bytes([29]) * 2560)
            self.assertIsNone(volume.find("DISCS/NONE.SSD"))
            self.assertIsNone(volume.find("NONE/X.SSD"))
            with self.assertRaises(NotADirectoryError):
                volume.add_file("ROMS/BASIC2.ROM/X.ROM", b"x")
        finally:
            volume.close()

    @unittest.skipUnless(shutil.which("fsck.fat")
                         or pathlib.Path("/usr/sbin/fsck.fat").exists(),
                         "fsck.fat is needed")
    def test_fsck_finds_no_errors(self) -> None:
        volume = fat_image.FatVolume(self.image)
        for i in range(40):
            volume.add_file(f"T{i:02d}.BIN", bytes(1000 * i))
        for i in range(30):
            volume.add_file(f"A/B/F{i:02d}.BIN", bytes(100 * i))
        for i in range(30):
            volume.add_file(f"long-folder/a-long-file-name-{i:02d}.bin",
                            bytes(100 * i))
        volume.close()
        part = pathlib.Path(self._temp.name) / "part.img"
        with open(self.image, "rb") as src, open(part, "wb") as dst:
            src.seek(fat_image.PARTITION_START * fat_image.SECTOR)
            shutil.copyfileobj(src, dst)
        fsck = shutil.which("fsck.fat") or "/usr/sbin/fsck.fat"
        result = subprocess.run([fsck, "-n", str(part)], capture_output=True,
                                text=True, check=False)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)


if __name__ == "__main__":
    unittest.main()
