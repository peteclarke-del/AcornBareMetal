#!/usr/bin/env python3
"""Tests for tools/make_ssd.py."""

from __future__ import annotations

import pathlib
import shutil
import subprocess
import sys
import tempfile
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
TOOL = REPO_ROOT / "tools" / "make_ssd.py"
sys.path.insert(0, str(REPO_ROOT / "tools"))

import make_ssd  # noqa: E402


def catalogue(image: bytes) -> list[tuple[str, int, int, int, int]]:
    """(name, load, execute, length, start sector) for each file."""
    out = []
    for i in range(image[256 + 5] // 8):
        slot = 8 + 8 * i
        name = image[slot:slot + 7].decode().rstrip()
        extra = image[256 + slot + 6]
        load = int.from_bytes(image[256 + slot:256 + slot + 2], "little") | ((extra >> 2) & 3) << 16
        execute = int.from_bytes(image[256 + slot + 2:256 + slot + 4], "little") | ((extra >> 6) & 3) << 16
        length = int.from_bytes(image[256 + slot + 4:256 + slot + 6], "little") | ((extra >> 4) & 3) << 16
        start = image[256 + slot + 7] | (extra & 3) << 8
        out.append((chr(image[slot + 7]) + "." + name, load, execute, length, start))
    return out


BOOT_READER = r"""
#include <stdio.h>
#include <stdlib.h>
#include "acorn_boot.h"
int main(int argc, char **argv) {
    FILE *f = fopen(argv[1], "rb");
    static unsigned char buf[204800];
    size_t n = fread(buf, 1, sizeof buf, f);
    printf("%d\n", acorn_boot_option(buf, n, 0));
    return 0;
}
"""


class MakeSsdTests(unittest.TestCase):
    def folder(self) -> pathlib.Path:
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        return pathlib.Path(tmp.name)

    def test_files_with_and_without_inf(self) -> None:
        d = self.folder()
        (d / "MAIN").write_bytes(b"\x01" * 300)
        (d / "MAIN.inf").write_text("$.MAIN FF2000 FF2010 00012C\n")
        (d / "DATA").write_bytes(b"\x02" * 10)
        image = make_ssd.build(d, "Demo", "exec")
        self.assertEqual(len(image), 200 * 1024)
        self.assertEqual(image[:4], b"Demo")
        self.assertEqual(image[256 + 6] >> 4 & 3, 3)
        cat = catalogue(image)
        self.assertEqual(cat[1], ("$.DATA", 0x1900, 0x1900, 10, 2))
        self.assertEqual(cat[0], ("$.MAIN", 0xFF2000 & 0x3FFFF, 0xFF2010 & 0x3FFFF, 300, 3))
        self.assertEqual(image[3 * 256:3 * 256 + 2], b"\x01\x01")

    def test_directory_letter(self) -> None:
        d = self.folder()
        (d / "X").write_bytes(b"abc")
        (d / "X.inf").write_text("W.NOTES 0 0\n")
        self.assertEqual(catalogue(make_ssd.build(d, "t", "none"))[0][0], "W.NOTES")

    def test_dot_in_host_name(self) -> None:
        d = self.folder()
        (d / "a.txt").write_bytes(b"abc")
        self.assertEqual(catalogue(make_ssd.build(d, "t", "none"))[0][0], "$.a_txt")

    def test_bad_inf(self) -> None:
        d = self.folder()
        (d / "X").write_bytes(b"abc")
        (d / "X.inf").write_text("toolongname.x 0\n")
        with self.assertRaises(ValueError):
            make_ssd.build(d, "t", "none")

    def test_long_host_name_refused(self) -> None:
        d = self.folder()
        (d / "LONGNAME1").write_bytes(b"x")
        with self.assertRaisesRegex(ValueError, "LONGNAME1"):
            make_ssd.build(d, "t")

    def test_boot_file_sets_exec_option(self) -> None:
        d = self.folder()
        (d / "!BOOT").write_bytes(b'*RUN MAIN\r')
        (d / "MAIN").write_bytes(b"x")
        self.assertEqual(make_ssd.build(d, "t")[256 + 6] >> 4 & 3, 3)
        self.assertEqual(make_ssd.build(d, "t", "none")[256 + 6] >> 4 & 3, 0)
        self.assertEqual(make_ssd.build(d, "t", "run")[256 + 6] >> 4 & 3, 2)
        (d / "!BOOT").unlink()
        self.assertEqual(make_ssd.build(d, "t")[256 + 6] >> 4 & 3, 0)

    def test_cycle_number_is_bcd(self) -> None:
        d = self.folder()
        (d / "A").write_bytes(b"x")
        self.assertEqual(make_ssd.build(d, "t", cycle=42)[256 + 4], 0x42)

    def test_emulator_reads_the_boot_option(self) -> None:
        cc = shutil.which("cc") or shutil.which("gcc")
        if not cc:
            self.skipTest("no C compiler")
        d = self.folder()
        exe = d / "reader"
        src = d / "reader.c"
        src.write_text(BOOT_READER)
        shared = REPO_ROOT / "src" / "emulator" / "shared"
        r = subprocess.run([cc, "-I", str(shared), str(src), str(shared / "acorn_boot.c"), "-o", str(exe)],
                           capture_output=True, text=True)
        if r.returncode:
            self.skipTest("reader does not build: " + r.stderr[:200])
        files = d / "disc"
        files.mkdir()
        (files / "!BOOT").write_bytes(b"x")
        for boot, expect in ((None, 3), ("load", 1), ("none", 0)):
            image = d / "t.ssd"
            image.write_bytes(make_ssd.build(files, "t", boot))
            out = subprocess.run([str(exe), str(image)], capture_output=True, text=True).stdout.strip()
            self.assertEqual(out, str(expect), boot)

    def test_long_title_is_refused_and_folder_name_is_cut(self) -> None:
        d = self.folder() / "a_very_long_folder_name"
        d.mkdir()
        (d / "A").write_bytes(b"x")
        with self.assertRaisesRegex(ValueError, "12 characters"):
            make_ssd.build(d, "THIRTEEN CHRS")
        out = d.parent / "o.ssd"
        r = subprocess.run([sys.executable, str(TOOL), str(d), str(out), "--title", "THIRTEEN CHRS"],
                           capture_output=True, text=True)
        self.assertEqual((r.returncode, r.stderr.startswith("make_ssd: ")), (1, True))
        r = subprocess.run([sys.executable, str(TOOL), str(d), str(out)], capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertEqual(out.read_bytes()[:8], b"a_very_l")

    def test_two_letter_directory_is_reported(self) -> None:
        d = self.folder()
        (d / "X").write_bytes(b"abc")
        (d / "X.inf").write_text("$.AB.X 0 0\n")
        r = subprocess.run([sys.executable, str(TOOL), str(d), str(d / "o.ssd")], capture_output=True, text=True)
        self.assertEqual((r.returncode, r.stderr.startswith("make_ssd: ")), (1, True), r.stderr)

    def test_command_line(self) -> None:
        d = self.folder()
        (d / "HELLO").write_bytes(b"hi")
        out = d / "out.ssd"
        r = subprocess.run([sys.executable, str(TOOL), str(d), str(out), "--title", "T"],
                           capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertEqual(catalogue(out.read_bytes())[0][0], "$.HELLO")
        r = subprocess.run([sys.executable, str(TOOL), str(d / "nope"), str(out)],
                           capture_output=True, text=True)
        self.assertEqual(r.returncode, 1)


if __name__ == "__main__":
    unittest.main()
