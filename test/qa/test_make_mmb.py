#!/usr/bin/env python3
"""Tests for tools/make_mmb.py."""

from __future__ import annotations

import pathlib
import subprocess
import sys
import tempfile
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
TOOL = REPO_ROOT / "tools" / "make_mmb.py"
sys.path.insert(0, str(REPO_ROOT / "tools"))

import make_mmb  # noqa: E402


class BuildMmbTests(unittest.TestCase):
    def test_header_and_disc_placement(self) -> None:
        a = make_mmb.dfs_disc("ALPHA")
        b = make_mmb.dfs_disc("BRAVO",
                              [("$.FILE", 0x1900, 0x8023, b"x" * 300)])
        data = make_mmb.build_mmb([("ALPHA", a), ("BRAVO", b)], total=3)

        self.assertEqual(len(data), 8192 + 3 * 204800)
        self.assertEqual(data[0:8], bytes([0, 1, 2, 0, 0, 0, 0, 0]))
        self.assertEqual(data[16:28], b"ALPHA\0\0\0\0\0\0\0")
        self.assertEqual(data[16 + 15], make_mmb.UNLOCKED)
        self.assertEqual(data[32:37], b"BRAVO")
        self.assertEqual(data[48 + 15], make_mmb.UNFORMATTED)
        self.assertEqual(data[8192:8192 + 204800], a)
        self.assertEqual(data[8192 + 204800:8192 + 2 * 204800], b)
        self.assertEqual(data[8192 + 2 * 204800:], bytes(204800))

    def test_dfs_catalogue_of_a_file(self) -> None:
        disc = make_mmb.dfs_disc("T", [("W.NAME", 0x30000 | 0x1900,
                                        0x20000 | 0x8023, b"y" * 513)])
        self.assertEqual(disc[256 + 5], 8)
        self.assertEqual(disc[8:15], b"NAME   ")
        self.assertEqual(disc[15], ord("W"))
        info = disc[256 + 8:256 + 16]
        self.assertEqual(info[0:2], (0x1900).to_bytes(2, "little"))
        self.assertEqual(info[2:4], (0x8023).to_bytes(2, "little"))
        self.assertEqual(info[4:6], (513).to_bytes(2, "little"))
        self.assertEqual(info[7], 2)
        self.assertEqual(info[6] >> 6, 2)
        self.assertEqual((info[6] >> 2) & 3, 3)
        self.assertEqual(disc[2 * 256:2 * 256 + 513], b"y" * 513)

    @staticmethod
    def parse(image: bytes) -> dict:
        """An independent DFS catalogue reader: entries as listed, the
        title, cycle number (decoded from BCD), boot option and size."""
        names, cat = image[0:8] + image[256:260], image[256:]
        entries = []
        for i in range(cat[5] // 8):
            n, e = image[8 + 8 * i:16 + 8 * i], cat[8 + 8 * i:16 + 8 * i]
            entries.append((chr(n[7]) + "." + n[:7].decode().rstrip(),
                            e[0] | e[1] << 8 | (e[6] >> 2 & 3) << 16,
                            e[4] | e[5] << 8 | (e[6] >> 4 & 3) << 16,
                            e[7] | (e[6] & 3) << 8))
        return {"title": names.rstrip(b"\0 ").decode(),
                "cycle": (cat[4] >> 4) * 10 + (cat[4] & 15),
                "boot": cat[6] >> 4 & 3,
                "sectors": cat[7] | (cat[6] & 3) << 8, "entries": entries}

    def test_catalogue_lists_highest_sector_first(self) -> None:
        disc = make_mmb.dfs_disc("ORDER", [
            ("$.FIRST", 0x1900, 0x1900, b"a" * 300),
            ("W.SECOND", 0x2000, 0x2000, b"b" * 10),
            ("$.THIRD", 0x3000, 0x3000, b"c" * 256)], boot=3, cycle=12)
        cat = self.parse(disc)
        self.assertEqual([e[0] for e in cat["entries"]],
                         ["$.THIRD", "W.SECOND", "$.FIRST"])
        self.assertEqual([e[3] for e in cat["entries"]], [5, 4, 2])
        self.assertEqual(cat["boot"], 3)
        self.assertEqual(cat["cycle"], 12)
        self.assertEqual(disc[256 + 4], 0x12)
        self.assertEqual(cat["sectors"], 800)
        self.assertEqual(cat["title"], "ORDER")
        self.assertEqual(disc[5 * 256:6 * 256], b"c" * 256)

    def test_catalogue_bytes(self) -> None:
        image = make_mmb.dfs_disc("TITLE", [("$.A", 0x1900, 0x1900, b"x" * 10),
                                            ("W.BB", 0x2000, 0x2010, b"y" * 300)],
                                  boot=2, cycle=7)
        self.assertEqual(image[0:8], b"TITLE\0\0\0")
        self.assertEqual(image[8:24], b"BB     W" + b"A      $")
        self.assertEqual(image[256:260], b"\0\0\0\0")
        self.assertEqual(image[260:264], bytes([0x07, 16, 0x23, 0x20]))
        self.assertEqual(image[264:272], bytes([0x00, 0x20, 0x10, 0x20, 0x2C, 0x01, 0x00, 0x03]))
        self.assertEqual(image[272:280], bytes([0x00, 0x19, 0x00, 0x19, 0x0A, 0x00, 0x00, 0x02]))
        self.assertEqual(image[2 * 256:2 * 256 + 10], b"x" * 10)
        self.assertEqual(image[3 * 256:3 * 256 + 300], b"y" * 300)

    def test_bad_names_are_a_value_error(self) -> None:
        for name in ("AB.X", "$.AB.X", "$.caf\u00e9"):
            with self.assertRaisesRegex(ValueError, "DFS name"):
                make_mmb.dfs_disc("D", [(name, 0, 0, b"")])
        with self.assertRaisesRegex(ValueError, "not ASCII"):
            make_mmb.dfs_disc("caf\u00e9")

    def test_duplicate_names_are_refused(self) -> None:
        with self.assertRaisesRegex(ValueError, "duplicate file name \\$.hello"):
            make_mmb.dfs_disc("D", [("$.HELLO", 0, 0, b""),
                                    ("$.hello", 0, 0, b"")])
        make_mmb.dfs_disc("D", [("$.HELLO", 0, 0, b""),
                                ("W.HELLO", 0, 0, b"")])

    def test_long_names_and_titles_are_refused(self) -> None:
        with self.assertRaisesRegex(ValueError, "1 to 7 characters"):
            make_mmb.dfs_disc("D", [("$.EIGHTCHR", 0, 0, b"")])
        with self.assertRaisesRegex(ValueError, "12 characters"):
            make_mmb.dfs_disc("THIRTEEN CHRS")
        with self.assertRaisesRegex(ValueError, "0 to 99"):
            make_mmb.dfs_disc("D", cycle=100)

    def test_rejects_bad_sizes(self) -> None:
        with self.assertRaises(ValueError):
            make_mmb.build_mmb([])
        with self.assertRaises(ValueError):
            make_mmb.build_mmb([("A", bytes(204801))])
        with self.assertRaises(ValueError):
            make_mmb.build_mmb([("A", b"")] * 3, total=2)

    def test_command_line(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = pathlib.Path(tmp)
            (root / "one.ssd").write_bytes(make_mmb.dfs_disc("ONE"))
            (root / "two.ssd").write_bytes(bytes(204800))
            out = root / "out.mmb"
            proc = subprocess.run(
                [sys.executable, str(TOOL), "-o", str(out), "--discs", "4",
                 str(root / "one.ssd"), str(root / "two.ssd")],
                capture_output=True, text=True, check=False)
            self.assertEqual(proc.returncode, 0, proc.stderr)
            data = out.read_bytes()
            self.assertEqual(len(data), 8192 + 4 * 204800)
            self.assertEqual(data[16:19], b"ONE")
            self.assertEqual(data[32:36], b"two\0")

    def run_tool(self, *args: str) -> subprocess.CompletedProcess:
        return subprocess.run([sys.executable, str(TOOL), *args],
                              capture_output=True, text=True, check=False)

    def test_existing_output_needs_force(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = pathlib.Path(tmp)
            (root / "one.ssd").write_bytes(make_mmb.dfs_disc("ONE"))
            out = root / "out.mmb"
            out.write_bytes(b"precious")
            proc = self.run_tool("-o", str(out), str(root / "one.ssd"))
            self.assertEqual(proc.returncode, 1)
            self.assertIn("--force", proc.stderr)
            self.assertEqual(out.read_bytes(), b"precious")
            proc = self.run_tool("-o", str(out), "--force",
                                 str(root / "one.ssd"))
            self.assertEqual(proc.returncode, 0, proc.stderr)
            self.assertEqual(len(out.read_bytes()), 8192 + 204800)
            self.assertEqual(sorted(p.name for p in root.iterdir()),
                             ["one.ssd", "out.mmb"])

    def test_output_may_not_be_an_input(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = pathlib.Path(tmp)
            image = root / "one.ssd"
            image.write_bytes(make_mmb.dfs_disc("ONE"))
            before = image.read_bytes()
            proc = self.run_tool("-o", str(image), "--force", str(image))
            self.assertEqual(proc.returncode, 1)
            self.assertIn("also an input", proc.stderr)
            self.assertEqual(image.read_bytes(), before)

    def test_failed_build_leaves_no_file(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = pathlib.Path(tmp)
            (root / "big.ssd").write_bytes(bytes(204801))
            proc = self.run_tool("-o", str(root / "out.mmb"),
                                 str(root / "big.ssd"))
            self.assertEqual(proc.returncode, 1)
            self.assertEqual([p.name for p in root.iterdir()], ["big.ssd"])


if __name__ == "__main__":
    unittest.main()
