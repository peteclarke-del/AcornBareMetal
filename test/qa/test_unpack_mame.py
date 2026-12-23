import pathlib
import sys
import tempfile
import unittest
import zipfile

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[2] / "tools" / "qa"))
import unpack_mame  # noqa: E402


class UnpackMameTest(unittest.TestCase):
    def test_extracts_members_flat(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = pathlib.Path(tmp)
            with zipfile.ZipFile(root / "set1.zip", "w") as zf:
                zf.writestr("adfs.rom", b"abc")
                zf.writestr("sub/inner.bin", b"xy")
                zf.writestr("../evil.bin", b"no")
            out = root / "out"
            self.assertEqual(unpack_mame.main([str(root), "--dest", str(out), "set1"]), 0)
            self.assertEqual((out / "set1" / "adfs.rom").read_bytes(), b"abc")
            self.assertEqual((out / "set1" / "inner.bin").read_bytes(), b"xy")
            self.assertEqual((out / "set1" / "evil.bin").read_bytes(), b"no")
            self.assertFalse((root / "evil.bin").exists())

    def test_missing_set(self):
        with tempfile.TemporaryDirectory() as tmp:
            self.assertEqual(unpack_mame.main([tmp, "nothere"]), 1)


if __name__ == "__main__":
    unittest.main()
