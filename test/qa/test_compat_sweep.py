#!/usr/bin/env python3
"""Tests for the compatibility sweep."""

from __future__ import annotations

import json
import pathlib
import sys
import tempfile
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "tools" / "qa"))

import compat_sweep as cs  # noqa: E402


def probe(text="", h="aa", pc="e000", jam=False, fdc=0, fdc_cmd="00"):
    return {"fields": 1, "hash": h, "pc": pc, "jam": jam, "fdc": fdc,
            "fdc_cmd": fdc_cmd, "text": text}


def rom_image(service: bytes, title=b"JAMMER") -> bytes:
    data = bytearray(16384)
    data[3:3 + len(service)] = service
    data[6] = 0x82
    data[7] = 9 + len(title) + 1
    data[9:9 + len(title)] = title
    data[data[7] + 1:data[7] + 4] = b"(C)"
    return bytes(data)


class ClassifyTest(unittest.TestCase):
    def test_trap_names_the_pc(self):
        cls, info = cs.screen_class([probe(), probe(pc="1234", jam=True)])
        self.assertEqual(cls, "trap")
        self.assertIn("1234", info)

    def test_error_text(self):
        self.assertEqual(cs.screen_class([probe("Bad program | >")])[0], "error_text")

    def test_changing_picture(self):
        probes = [probe("x", h=str(i)) for i in range(8)]
        self.assertEqual(cs.screen_class(probes)[0], "picture_changing")

    def test_prompt_and_cursor_blink(self):
        probes = [probe("BASIC | >", h="ab"[i % 2]) for i in range(8)]
        self.assertEqual(cs.screen_class(probes)[0], "prompt")

    def test_waiting_in_the_operating_system(self):
        self.assertEqual(cs.screen_class([probe("Press SPACE", pc="e4e0")] * 8)[0],
                         "waiting_for_key")

    def test_hang_outside_the_operating_system(self):
        self.assertEqual(cs.screen_class([probe("loading", pc="2000")] * 8)[0], "hang")

    def test_parse_probe_lines(self):
        out = cs.parse_probes("noise\nprobe fields=200 hash=00ff pc=e4e0 jam=1 "
                              "fdc=2:1d text=A | B\n")
        self.assertEqual(out, [{"fields": 200, "hash": "00ff", "pc": "e4e0",
                                "jam": True, "fdc": 2, "fdc_cmd": "1d",
                                "text": "A | B"}])

    def test_unhandled_controller_command_is_a_trap(self):
        cls, info = cs.screen_class([probe("x", fdc=3, fdc_cmd="1d")] * 8)
        self.assertEqual(cls, "trap")
        self.assertIn("1d", info)

    def test_error_words_in_a_moving_picture_are_not_errors(self):
        probes = [probe("Escape to quit", h=str(i)) for i in range(8)]
        self.assertEqual(cs.screen_class(probes)[0], "picture_changing")


class ImageTest(unittest.TestCase):
    def catalogue(self, names, opt):
        data = bytearray(512)
        for i, name in enumerate(names):
            data[8 + 8 * i:15 + 8 * i] = name.encode().ljust(7)
            data[15 + 8 * i] = ord("$")
        data[0x105] = 8 * len(names)
        data[0x106] = opt << 4
        return bytes(data)

    def test_dfs_catalogue(self):
        self.assertEqual(cs.dfs_catalogue(self.catalogue(["!BOOT", "GAME"], 3)),
                         (3, ["$.!BOOT", "$.GAME"]))

    def test_boot_method_follows_the_boot_option(self):
        with tempfile.TemporaryDirectory() as tmp:
            booted = pathlib.Path(tmp) / "a.ssd"
            booted.write_bytes(self.catalogue(["!BOOT"], 3))
            plain = pathlib.Path(tmp) / "b.ssd"
            plain.write_bytes(self.catalogue(["GAME"], 0))
            empty = pathlib.Path(tmp) / "c.ssd"
            empty.write_bytes(self.catalogue([], 0))
            self.assertEqual(cs.boot_steps(booted, "modelb")[0], "shift-break")
            how, steps = cs.boot_steps(plain, "modelb")
            self.assertEqual(how, "run")
            self.assertIn('  type "*RUN $.GAME"', steps)
            self.assertEqual(cs.boot_steps(empty, "modelb")[0], "catalogue")

    def test_rom_title(self):
        self.assertEqual(cs.rom_title(rom_image(b"\x60")), "JAMMER")
        self.assertIsNone(cs.rom_title(bytes(16384)))

    def test_output_inside_the_repository_is_refused(self):
        self.assertEqual(cs.main(["--images", ".", "--out", str(REPO_ROOT / "x")]), 2)


@unittest.skipUnless(cs.HARNESS.is_file() and cs.INDEX.is_file(),
                     "build/bbc-harness and the asset index are needed")
class RunTest(unittest.TestCase):
    def setUp(self):
        self.assets = cs.base_assets()
        if not {"modelb_mos_rom", "basic2_rom", "dnfs120_rom"} <= set(self.assets):
            self.skipTest("Model B ROMs are not in the asset index")
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = pathlib.Path(self.tmp.name)

    def sweep(self, roms: dict[str, bytes]):
        folder = self.root / "roms"
        folder.mkdir()
        for name, data in roms.items():
            (folder / name).write_bytes(data)
        out = self.root / "out"
        self.assertEqual(cs.main(["--roms", str(folder), "--out", str(out),
                                  "--fields", "200"]), 0)
        return {r["image"]: r for r in
                __import__("csv").DictReader(open(out / "sweep.csv"))}

    def test_rom_classes(self):
        rows = self.sweep({"jam.rom": rom_image(b"\x02"),
                           "quiet.rom": rom_image(b"\x60"),
                           "half.rom": rom_image(b"\x60")[:8192],
                           "junk.rom": bytes(16384)})
        self.assertEqual(rows["jam.rom"]["class"], "trap")
        self.assertEqual(rows["quiet.rom"]["class"], "no_help_entry")
        self.assertEqual(rows["junk.rom"]["class"], "no_header")
        self.assertNotEqual(rows["half.rom"]["class"], "harness_error")


if __name__ == "__main__":
    unittest.main()
