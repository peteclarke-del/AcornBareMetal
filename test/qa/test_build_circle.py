"""tools/build_circle.sh copies Circle into build/ and builds the copy, never
the source, even when external/circle or the destination is a symlink. The
toolchain and Circle's scripts are stubs."""
import os
import pathlib
import shutil
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
SCRIPT = ROOT / "tools" / "build_circle.sh"

STUB_CONFIGURE = "#!/bin/sh\necho configured > configured.txt\n"
STUB_MAKEALL = "#!/bin/sh\n:\n"
PATCH = """--- a/Rules.mk
+++ b/Rules.mk
@@ -0,0 +1 @@
+patched
"""


class BuildCircle(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        tmp = pathlib.Path(self.tmp.name)
        self.top = tmp / "top"
        (self.top / "tools" / "circle-patches").mkdir(parents=True)
        (self.top / "tools" / "circle-patches" / "x.patch").write_text(PATCH)
        shutil.copy(SCRIPT, self.top / "tools" / "build_circle.sh")
        self.real = tmp / "real-circle"
        for d in ("addon/SDCard", "addon/fatfs"):
            (self.real / d).mkdir(parents=True)
            (self.real / d / "Makefile").write_text("all:\n")
        (self.real / "Rules.mk").write_text("")
        for name, text in (("configure", STUB_CONFIGURE),
                           ("makeall", STUB_MAKEALL)):
            f = self.real / name
            f.write_text(text)
            f.chmod(0o755)
        self.bin = tmp / "bin"
        self.bin.mkdir()
        gcc = self.bin / "fake-gcc"
        gcc.write_text("#!/bin/sh\n")
        gcc.chmod(0o755)
        (self.top / "external").mkdir()

    def build(self):
        env = dict(os.environ, PREFIX64="fake-",
                   PATH=f"{self.bin}{os.pathsep}{os.environ['PATH']}")
        done = subprocess.run(
            [str(self.top / "tools" / "build_circle.sh"), "qemu"], env=env,
            capture_output=True, text=True, timeout=120)
        self.assertEqual(done.returncode, 0, done.stderr)

    def test_symlinked_source_is_copied_not_built_in_place(self):
        (self.top / "external" / "circle").symlink_to(self.real)
        self.build()
        dest = self.top / "build" / "circle-qemu"
        self.assertFalse(dest.is_symlink())
        self.assertTrue((dest / "configured.txt").exists())
        self.assertEqual((dest / "Rules.mk").read_text(), "patched\n")
        self.assertEqual((self.real / "Rules.mk").read_text(), "")
        self.assertFalse((self.real / "configured.txt").exists())

    def test_symlinked_destination_is_replaced(self):
        shutil.copytree(self.real, self.top / "external" / "circle",
                        symlinks=True)
        elsewhere = pathlib.Path(self.tmp.name) / "elsewhere"
        elsewhere.mkdir()
        (elsewhere / "keep.txt").write_text("x")
        (self.top / "build").mkdir()
        (self.top / "build" / "circle-qemu").symlink_to(elsewhere)
        self.build()
        dest = self.top / "build" / "circle-qemu"
        self.assertFalse(dest.is_symlink())
        self.assertTrue((dest / "configured.txt").exists())
        self.assertEqual([p.name for p in elsewhere.iterdir()], ["keep.txt"])


if __name__ == "__main__":
    unittest.main()
