#!/usr/bin/env python3
"""The joined Instant Mini Office II image the scenario uses matches the
carrier table. Skipped when the four MAME files are absent."""

from __future__ import annotations

import pathlib
import unittest
import zlib

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
SET = REPO_ROOT / "roms" / "BBC Shared" / "MAME" / "bbc_rom" / "moffice2"
# File n of the set sits at the offset for its place, last file first.
PARTS = (("MiniOfficeII-4.rom", 0x0), ("MiniOfficeII-3.rom", 0x8000),
         ("MiniOfficeII-2.rom", 0x10000), ("MiniOfficeII-1.rom", 0x18000))
TABLE = REPO_ROOT / "src" / "emulator" / "bbc" / "bbc_carriers.inc"


class MiniOfficeJoin(unittest.TestCase):
    def test_join_matches_table(self):
        if not all((SET / name).is_file() for name, _ in PARTS):
            self.skipTest("Mini Office II files not present")
        image = bytearray(0x20000)
        for name, offset in PARTS:
            data = (SET / name).read_bytes()
            image[offset:offset + len(data)] = data
        crc = "0x%08xu" % zlib.crc32(bytes(image))
        head = "0x%08xu" % zlib.crc32(bytes(image[:0x8000]))
        row = [ln for ln in TABLE.read_text().splitlines()
               if '"Instant Mini Office II"' in ln]
        self.assertEqual(len(row), 1)
        self.assertIn(crc, row[0])
        self.assertTrue(row[0].endswith(head + "},"))


if __name__ == "__main__":
    unittest.main()
