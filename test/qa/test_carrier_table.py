#!/usr/bin/env python3
"""Checks on the generated table of carrier ROM images."""

from __future__ import annotations

import pathlib
import re
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
TABLE = REPO_ROOT / "src" / "emulator" / "bbc" / "bbc_carriers.inc"
ROW = re.compile(
    r'^\{"(?P<name>[^"]+)", (?P<size>\d+)u, 0x(?P<crc>[0-9a-f]{8})u, '
    r'(?P<carrier>NULL|"[a-z0-9]+"), (?P<whole>NULL|"[^"]+"), 0x(?P<head>[0-9a-f]{8})u\},$')
CARRIERS = {"cciword", "ccibase", "ccispell", "palqst", "palwap", "palted",
            "palabep", "palabe", "palmo2", "trilogy", "genie", "datagem",
            "ramagic", "dfse00", "pmsrtc", "stlrtc"}


class CarrierTable(unittest.TestCase):
    def rows(self):
        lines = TABLE.read_text().splitlines()[1:]
        out = []
        for line in lines:
            m = ROW.match(line)
            self.assertIsNotNone(m, line)
            out.append(m.groupdict())
        return out

    def test_sorted_and_unique(self):
        crcs = [int(r["crc"], 16) for r in self.rows()]
        self.assertEqual(crcs, sorted(set(crcs)))

    def test_sizes_and_carriers(self):
        for r in self.rows():
            self.assertIn(int(r["size"]), {0x4000, 0x8000, 0x10000, 0x20000,
                                           0x2000, 0x6000}, r["name"])
            if r["carrier"] != "NULL":
                self.assertIn(r["carrier"].strip('"'), CARRIERS)
                self.assertEqual(r["whole"], "NULL")
            else:
                self.assertEqual(r["size"], "16384")

    def test_head_crc_only_above_32k(self):
        for r in self.rows():
            if int(r["size"]) > 0x8000:
                self.assertNotEqual(r["head"], "00000000", r["name"])
            else:
                self.assertEqual(r["head"], "00000000", r["name"])

    def test_wholes_exist(self):
        rows = self.rows()
        titles = {r["name"] for r in rows if r["carrier"] != "NULL"}
        for r in rows:
            if r["whole"] != "NULL":
                self.assertIn(r["whole"].strip('"'), titles, r["name"])

    def test_known_images(self):
        by_crc = {r["crc"]: r for r in self.rows()}
        self.assertEqual(by_crc["a72e2e59"]["carrier"], '"cciword"')
        self.assertEqual(by_crc["b8ab60bd"]["whole"], '"AMX Design"')


if __name__ == "__main__":
    unittest.main()
