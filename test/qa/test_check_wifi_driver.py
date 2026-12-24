"""tools/check_wifi_driver.py: marker and symbol checks on kernel images."""

from __future__ import annotations

import pathlib
import sys
import tempfile
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "tools"))

import check_wifi_driver as cwd  # noqa: E402

IN = b"ACORN-WIFI-DRIVER:IN\0"
OUT = b"ACORN-WIFI-DRIVER:OUT\0"


class Check(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.dir = pathlib.Path(self.tmp.name)

    def write(self, name, data):
        path = self.dir / name
        path.write_bytes(data)
        return path

    def test_marker_states(self):
        self.assertEqual(cwd.marker_state(b"xx" + IN + b"yy"), "in")
        self.assertEqual(cwd.marker_state(b"xx" + OUT), "out")
        self.assertIsNone(cwd.marker_state(b"no marker"))
        self.assertIsNone(cwd.marker_state(IN + OUT))
        self.assertIsNone(cwd.marker_state(b"ACORN-WIFI-DRIVER:MAYBE\0"))

    def test_image_without_driver_passes_out(self):
        img = self.write("k.img", b"\0" * 8 + OUT)
        self.assertEqual(cwd.check(img, "out"), [])
        self.assertTrue(cwd.check(img, "in"))

    def test_elf_with_driver_symbol_fails_out(self):
        elf = self.write("k.elf", b"\x7fELF" + OUT + b"_ZN13CBcm4343DeviceC1E")
        problems = cwd.check(elf, "out")
        self.assertTrue(any("CBcm4343Device" in p for p in problems))

    def test_marker_alone_is_not_enough_for_driver_in_elf(self):
        elf = self.write("k.elf", b"\x7fELF" + IN)
        self.assertTrue(cwd.check(elf, "in"))
        elf = self.write("k2.elf", b"\x7fELF" + IN + b"CBcm4343Device")
        self.assertEqual(cwd.check(elf, "in"), [])

    def test_wrong_marker_in_a_kernel_for_release_is_refused(self):
        img = self.write("k.img", IN)
        self.assertEqual(cwd.main(["--expect", "out", str(img)]), 1)

    def test_copy_only_after_everything_passes(self):
        good = self.write("a.img", OUT)
        bad = self.write("b.img", IN)
        dest = self.dir / "release"
        self.assertEqual(cwd.main(
            ["--expect", "out", "--copy-to", str(dest), str(good),
             str(bad)]), 1)
        self.assertFalse(dest.exists())
        self.assertEqual(cwd.main(
            ["--expect", "out", "--copy-to", str(dest), str(good)]), 0)
        self.assertTrue((dest / "a.img").is_file())

    def test_missing_file_fails(self):
        self.assertEqual(cwd.main(
            ["--expect", "out", str(self.dir / "none.img")]), 1)


if __name__ == "__main__":
    unittest.main()
