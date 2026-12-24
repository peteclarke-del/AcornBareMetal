"""tools/build_pi_phase0.sh keeps builds with and without the Wi-Fi driver in
separate stage folders. The toolchain, make and Circle are replaced by stubs
that record what the script generated."""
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

    def run_build(self, driver=None):
        env = dict(os.environ)
        env["PATH"] = f"{self.bin}{os.pathsep}{env['PATH']}"
        env["PREFIX64"] = "fake-"
        env["BUILD_DIR"] = str(self.build)
        env.pop("WIFI_DRIVER", None)
        if driver is not None:
            env["WIFI_DRIVER"] = driver
        done = subprocess.run([str(SCRIPT), str(self.circle)], env=env,
                              capture_output=True, text=True, timeout=120)
        self.assertEqual(done.returncode, 0, done.stderr)

    def makefile(self, name):
        return (self.build / name / "generated.mk").read_text()

    def test_unknown_setting_is_refused(self):
        env = dict(os.environ, WIFI_DRIVER="off", BUILD_DIR=str(self.build),
                   PREFIX64="fake-",
                   PATH=f"{self.bin}{os.pathsep}{os.environ['PATH']}")
        done = subprocess.run([str(SCRIPT), str(self.circle)], env=env,
                              capture_output=True, text=True, timeout=120)
        self.assertEqual(done.returncode, 2)
        self.assertIn("WIFI_DRIVER must be 0 or 1", done.stderr)

    def test_each_setting_has_its_own_stage(self):
        self.run_build()
        self.run_build("0")
        with_driver = self.makefile("pi-phase0-pi4")
        without = self.makefile("pi-phase0-pi4-nowifi")
        self.assertIn("-DBBC_WIFI=1", with_driver)
        self.assertIn("libwlan.a", with_driver)
        self.assertNotIn("BBC_WIFI", without)
        self.assertNotIn("libwlan.a", without)

    def test_second_build_leaves_the_other_stage_alone(self):
        self.run_build()
        marker = self.build / "pi-phase0-pi4" / "object.o"
        marker.touch()
        self.run_build("0")
        self.assertTrue(marker.exists())
        self.run_build("0")
        self.assertTrue(marker.exists())

    def test_driver_build_still_needs_the_libraries(self):
        (self.circle / WLAN[0]).unlink()
        env = dict(os.environ, BUILD_DIR=str(self.build))
        env["PATH"] = f"{self.bin}{os.pathsep}{env['PATH']}"
        env["PREFIX64"] = "fake-"
        done = subprocess.run([str(SCRIPT), str(self.circle)], env=env,
                              capture_output=True, text=True, timeout=120)
        self.assertEqual(done.returncode, 2)
        self.run_build("0")


if __name__ == "__main__":
    unittest.main()
