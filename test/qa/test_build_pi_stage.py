"""tools/build_pi_phase0.sh stages board kernels with the Wi-Fi driver. The
toolchain, make and Circle are replaced by stubs that record what the script
generated."""
import os
import pathlib
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
SCRIPT = ROOT / "tools" / "build_pi_phase0.sh"

LIBS = ["lib/libcircle.a", "lib/usb/libusb.a", "lib/input/libinput.a",
        "lib/fs/libfs.a", "lib/sound/libsound.a", "lib/sched/libsched.a",
        "lib/net/libnet.a", "addon/SDCard/libsdcard.a",
        "addon/fatfs/libfatfs.a", "Rules.mk", "circle.ld",
        "include/circle/startup.h"]
WLAN = ["addon/wlan/libwlan.a",
        "addon/wlan/hostap/wpa_supplicant/libwpa_supplicant.a"]

STUB_MAKE = """#!/bin/sh
# make -C STAGE ...: keep the generated Makefile where the test can see it.
cp "$2/Makefile" "$2/generated.mk"
"""
STUB_SIZE = """#!/bin/sh
printf 'text data bss dec hex\\n1 2 3 4 5\\n'
"""


class StageFolders(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        tmp = pathlib.Path(self.tmp.name)
        self.circle = tmp / "circle"
        for name in LIBS + WLAN:
            path = self.circle / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.touch()
        (self.circle / "Config.mk").write_text(
            "RASPPI = 4\nDEFINE += -DARM_ALLOW_MULTI_CORE\n")
        self.bin = tmp / "bin"
        self.bin.mkdir()
        for name, text in (("make", STUB_MAKE), ("fake-size", STUB_SIZE),
                           ("fake-gcc", "#!/bin/sh\n")):
            stub = self.bin / name
            stub.write_text(text)
            stub.chmod(0o755)
        self.build = tmp / "build"

    def run_build(self):
        env = dict(os.environ)
        env["PATH"] = f"{self.bin}{os.pathsep}{env['PATH']}"
        env["PREFIX64"] = "fake-"
        env["BUILD_DIR"] = str(self.build)
        done = subprocess.run([str(SCRIPT), str(self.circle)], env=env,
                              capture_output=True, text=True, timeout=120)
        self.assertEqual(done.returncode, 0, done.stderr)

    def makefile(self, name):
        return (self.build / name / "generated.mk").read_text()

    def test_board_stage_links_the_driver(self):
        self.run_build()
        text = self.makefile("pi-phase0-pi4")
        self.assertIn("-DBBC_WIFI=1", text)
        self.assertIn("libwlan.a", text)

    def test_build_needs_the_driver_libraries(self):
        (self.circle / WLAN[0]).unlink()
        env = dict(os.environ, BUILD_DIR=str(self.build))
        env["PATH"] = f"{self.bin}{os.pathsep}{env['PATH']}"
        env["PREFIX64"] = "fake-"
        done = subprocess.run([str(SCRIPT), str(self.circle)], env=env,
                              capture_output=True, text=True, timeout=120)
        self.assertEqual(done.returncode, 2)
        self.assertIn("libwlan.a", done.stderr)


if __name__ == "__main__":
    unittest.main()
