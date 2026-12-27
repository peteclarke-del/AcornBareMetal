#!/usr/bin/env python3
"""Tests for the host side of tools/qa/qemu_perf.py."""

from __future__ import annotations

import pathlib
import sys
import tempfile
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "tools" / "qa"))

import qemu_perf  # noqa: E402


def ppm(path: pathlib.Path, pixels: list[tuple[int, int, int]],
        width: int) -> None:
    height = len(pixels) // width
    path.write_bytes(b"P6\n%d %d\n255\n" % (width, height)
                     + b"".join(bytes(p) for p in pixels))


class BootDiscTests(unittest.TestCase):
    def test_boot_option_and_files(self) -> None:
        disc = qemu_perf.boot_disc("10 PRINT 1\nRUN\n")
        self.assertEqual(disc[256 + 6] >> 4 & 3, 3)
        self.assertEqual(disc[256 + 5], 2 * 8)
        # The catalogue lists the last file saved first, as DFS does.
        self.assertEqual(disc[8:11], b"BIG")
        self.assertEqual(disc[16:21], b"!BOOT")
        self.assertEqual(disc[512:527], b"10 PRINT 1\rRUN\r")


class ScreenTests(unittest.TestCase):
    def test_difference_and_colours(self) -> None:
        with tempfile.TemporaryDirectory() as scratch:
            a = pathlib.Path(scratch) / "a.ppm"
            b = pathlib.Path(scratch) / "b.ppm"
            ppm(a, [(0, 0, 0)] * 8, 4)
            ppm(b, [(0, 0, 0)] * 6 + [(255, 0, 0), (0, 255, 0)], 4)
            self.assertEqual(qemu_perf.differing_pixels(a, b), 2)
            self.assertEqual(qemu_perf.colours(a), 1)
            self.assertEqual(qemu_perf.colours(b), 3)


class EstimateTests(unittest.TestCase):
    def test_time_per_field(self) -> None:
        # 14M instructions at 1.4 GHz and IPC 0.8 take 12.5 ms.
        self.assertEqual(qemu_perf.estimates(14e6)["Pi 3B+ 1.4 GHz"], 12.5)


if __name__ == "__main__":
    unittest.main()
