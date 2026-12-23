#!/usr/bin/env python3
"""Tests for tools/make_card.py: device safety, config and image contents."""

from __future__ import annotations

import pathlib
import sys
import tempfile
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "tools"))
sys.path.insert(0, str(REPO_ROOT / "tools" / "qa"))

import fat_image  # noqa: E402
import make_card  # noqa: E402
import make_sd  # noqa: E402


def disk(**over) -> dict:
    node = {"name": "sdb", "path": "/dev/sdb", "size": 32_000_000_000,
            "rm": True, "tran": "usb", "type": "disk", "model": "SD Reader",
            "mountpoints": [None], "children": [
                {"name": "sdb1", "path": "/dev/sdb1", "type": "part",
                 "mountpoints": [None]}]}
    node.update(over)
    return node


class DeviceChecks(unittest.TestCase):
    def test_removable_card_ok(self):
        self.assertEqual(make_card.check_device(disk()), [])

    def test_mmc_card_ok(self):
        node = disk(name="mmcblk0", path="/dev/mmcblk0", rm=False, tran=None)
        self.assertEqual(make_card.check_device(node), [])

    def test_string_flags_from_old_lsblk(self):
        self.assertEqual(make_card.check_device(disk(rm="1", tran=None)), [])

    def test_system_disk_refused(self):
        node = disk(name="sda", path="/dev/sda", rm=False, tran="sata")
        node["children"][0]["mountpoints"] = ["/", "/boot/efi"]
        reasons = make_card.check_device(node)
        self.assertTrue(any("running system" in r for r in reasons))
        self.assertTrue(any("not removable" in r for r in reasons))

    def test_mounted_partition_refused(self):
        node = disk()
        node["children"][0]["mountpoints"] = ["/media/card"]
        reasons = make_card.check_device(node)
        self.assertEqual(len(reasons), 1)
        self.assertIn("unmount", reasons[0])

    def test_partition_refused(self):
        node = disk(type="part", path="/dev/sdb1")
        self.assertTrue(any("whole disk" in r
                            for r in make_card.check_device(node)))

    def test_too_large_refused_unless_forced(self):
        node = disk(size=2_000_000_000_000)
        self.assertEqual(len(make_card.check_device(node)), 1)
        self.assertEqual(make_card.check_device(node, force_large=True), [])

    def test_non_removable_refused(self):
        node = disk(rm=False, tran="sata")
        self.assertTrue(any("not removable" in r
                            for r in make_card.check_device(node)))

    def test_regular_file_refused(self):
        with tempfile.TemporaryDirectory() as tmp:
            image = pathlib.Path(tmp) / "card.img"
            image.write_bytes(b"x" * 1024)
            target = pathlib.Path(tmp) / "target"
            target.write_bytes(b"")
            for device in (str(target), "/dev/null"):
                with self.assertRaises(make_card.CardError):
                    make_card.write_device(image, device, True, False,
                                           devices=[disk()])
            self.assertEqual(target.read_bytes(), b"")


class Config(unittest.TestCase):
    def args(self, *extra: str):
        return make_card.parse_args(list(extra))

    def test_generated(self):
        args = self.args("--machine", "bplus", "--remote", "on",
                         "--remote-password", "pw", "--hostname", "beeb",
                         "--ip", "10.0.0.5", "--dns", "10.0.0.1")
        text = make_card.generate_config(args, {0: "DISCS/A.SSD"})
        self.assertEqual(text.splitlines(), [
            "# Acorn machine configuration", "machine = bplus",
            "drive0 = DISCS/A.SSD", "remote = on", "remote_password = pw",
            "hostname = beeb", "ip = 10.0.0.5", "dns = 10.0.0.1"])

    def test_make_sd_mmb_config(self):
        text = make_sd.mmb_config({"MMFS.ROM", "MAMMFS.ROM", "DFS223.ROM"})
        lines = text.splitlines()
        self.assertEqual(lines[:2], ["# Acorn machine configuration",
                                     "mmb = MMC/BEEB.MMB"])
        self.assertIn("slot8 = MAMMFS.ROM", lines)
        self.assertIn("slot13 = DFS223.ROM", lines)
        self.assertNotIn("slot13 = DNFS.ROM", lines)
        self.assertEqual(make_sd.mmb_config(set()).count("["), 0)

    def test_make_sd_mmb_config_electron(self):
        lines = make_sd.mmb_config({"EMMFS.ROM", "ELECTRON.ROM"}).splitlines()
        self.assertIn("[electron]", lines)
        self.assertIn("slot4 = EMMFS.ROM", lines)
        self.assertIn("ap5 = on", lines)
        self.assertNotIn("ap5 = on", make_sd.mmb_config({"EMMFS.ROM"}))

    def test_not_wanted_by_default(self):
        self.assertFalse(make_card.wants_config(self.args(), {}))
        self.assertTrue(make_card.wants_config(self.args("--hostname", "x"), {}))
        self.assertTrue(make_card.wants_config(self.args(), {1: "DISCS/A.SSD"}))

    def test_disc_names_unique_and_8_3(self):
        taken: set[str] = set()
        a = make_card.disc_card_name(pathlib.Path("Elite Plus Long.ssd"), taken)
        b = make_card.disc_card_name(pathlib.Path("ELITEPLU.SSD"), taken)
        self.assertEqual(a, "ELITE_PL.SSD")
        self.assertEqual(b, "ELITEPLU.SSD")
        c = make_card.disc_card_name(pathlib.Path("Elite Plus Long.ssd"), taken)
        self.assertNotEqual(c, a)
        fat_image.short_name(c)


def write_firmware(folder, content):
    for name in make_card.FIRMWARE_FILES + [make_card.ARMSTUB]:
        path = folder / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(content(name))


def answers(*lines: str):
    queue = list(lines)
    return lambda prompt: queue.pop(0)


def card_args(*argv: str):
    return make_card.parse_args(list(argv))


class Prompts(unittest.TestCase):
    def test_defaults(self):
        args = card_args()
        make_card.prompt_settings(args, ["modelb", "electron"],
                                  answers("", "", "", ""))
        self.assertEqual((args.machine, args.remote, args.remote_password,
                          args.hostname), ("modelb", "on", None, "acorn"))

    def test_first_machine_without_model_b(self):
        args = card_args()
        make_card.prompt_settings(args, ["electron"], answers("", "n"))
        self.assertEqual((args.machine, args.remote), ("electron", "off"))

    def test_answers_used_and_bad_ones_asked_again(self):
        args = card_args()
        make_card.prompt_settings(
            args, ["modelb", "master128"],
            answers("c64", "Master128", "maybe", "yes", "123456789", "secret",
                    "bad name", "beeb"))
        self.assertEqual((args.machine, args.remote, args.remote_password,
                          args.hostname),
                         ("master128", "on", "secret", "beeb"))
        text = make_card.generate_config(args, {})
        for line in ("machine = master128", "remote = on",
                     "remote_password = secret", "hostname = beeb"):
            self.assertIn(line, text)

    def test_no_remote_skips_password_and_hostname(self):
        args = card_args()
        make_card.prompt_settings(args, ["modelb"], answers("", "no"))
        self.assertEqual((args.remote, args.remote_password, args.hostname),
                         ("off", None, None))

    def test_no_machine_question_without_roms(self):
        args = card_args()
        make_card.prompt_settings(args, [], answers("yes", "", ""))
        self.assertIsNone(args.machine)

    def test_only_at_a_terminal_without_options(self):
        class Tty:
            def isatty(self):
                return True
        old = sys.stdin, sys.stdout
        try:
            sys.stdin = sys.stdout = Tty()
            self.assertTrue(make_card.should_prompt(card_args()))
            for argv in (["--no-prompt"], ["--machine", "bplus"],
                         ["--remote", "off"], ["--config", "x.ini"],
                         ["--hostname", "beeb"], ["--remote-password", "x"],
                         ["--ip", "10.0.0.2", "--netmask", "255.0.0.0"]):
                self.assertFalse(make_card.should_prompt(card_args(*argv)))
        finally:
            sys.stdin, sys.stdout = old
        self.assertFalse(make_card.should_prompt(card_args()))


class Image(unittest.TestCase):
    def build(self, tmp, *extra):
        fw = tmp / "fw"
        fw.mkdir()
        write_firmware(fw, lambda name: b"f")
        roms = tmp / "roms"
        roms.mkdir()
        kernel = tmp / "k.img"
        kernel.write_bytes(b"k")
        image = tmp / "card.img"
        args = make_card.parse_args([
            "--image", str(image), "--size-mb", "64", "--firmware", str(fw),
            "--kernel", str(kernel), "--roms", str(roms), *extra])
        make_card.build_image(args)
        volume = fat_image.FatVolume(image)
        try:
            data = volume.find("config/acorn.ini")
            return None if data is None else volume.read_file(
                "config/acorn.ini").decode()
        finally:
            volume.close()

    def test_remote_off_written(self):
        with tempfile.TemporaryDirectory() as tmp:
            text = self.build(pathlib.Path(tmp), "--remote", "off")
        self.assertIn("remote = off", text)

    def test_prompt_answers_reach_the_card(self):
        old = make_card.should_prompt, make_card.prompt_settings
        orig = make_card.prompt_settings
        try:
            make_card.should_prompt = lambda a: True
            make_card.prompt_settings = lambda a, m: orig(
                a, m, answers("yes", "pw", "beeb"))
            with tempfile.TemporaryDirectory() as tmp:
                text = self.build(pathlib.Path(tmp))
        finally:
            make_card.should_prompt, make_card.prompt_settings = old
        for line in ("remote = on", "remote_password = pw",
                     "hostname = beeb"):
            self.assertIn(line, text)

    def test_open_remote_warning(self):
        self.assertTrue(make_card.open_remote(card_args()))
        for argv in (["--remote", "off"], ["--remote-password", "x"],
                     ["--config", "x.ini"]):
            self.assertFalse(make_card.open_remote(card_args(*argv)))

    def test_build(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp = pathlib.Path(tmp)
            fw = tmp / "fw"
            fw.mkdir()
            write_firmware(fw, lambda name: name.encode() * 10)
            roms = tmp / "roms"
            roms.mkdir()
            (roms / "os12.rom").write_bytes(b"\x01" * 16384)
            (roms / "BASIC2.ROM").write_bytes(b"\x02" * 16384)
            (tmp / "mine.bin").write_bytes(b"\x03" * 100)
            kernel = tmp / "kernel8.img"
            kernel.write_bytes(b"KERNEL" * 1000)
            disc = tmp / "game.ssd"
            disc.write_bytes(b"\x04" * 2560)
            image = tmp / "card.img"
            argv = ["--image", str(image), "--size-mb", "64",
                    "--firmware", str(fw), "--kernel", str(kernel),
                    "--roms", str(roms), "--rom", f"EXTRA.ROM={tmp / 'mine.bin'}",
                    "--machine", "modelb", "--remote", "on",
                    "--drive0", str(disc)]
            args = make_card.parse_args(argv)
            make_card.build_image(args)
            volume = fat_image.FatVolume(image)
            try:
                self.assertEqual(volume.read_file("bootcode.bin"),
                                 b"bootcode.bin" * 10)
                self.assertEqual(volume.read_file("kernel8.img"),
                                 kernel.read_bytes())
                self.assertIn(b"kernel=kernel8.img",
                              volume.read_file("config.txt"))
                self.assertIn(b"width=1280", volume.read_file("cmdline.txt"))
                self.assertEqual(volume.read_file("OS12.ROM"), b"\x01" * 16384)
                self.assertEqual(volume.read_file("BASIC2.ROM"),
                                 b"\x02" * 16384)
                self.assertEqual(volume.read_file("EXTRA.ROM"), b"\x03" * 100)
                self.assertEqual(volume.read_file("DISCS/GAME.SSD"),
                                 b"\x04" * 2560)
                ini = volume.read_file("config/acorn.ini").decode()
                self.assertIn("drive0 = DISCS/GAME.SSD", ini)
                self.assertIn("remote = on", ini)
            finally:
                volume.close()

    def test_rom_tree_keeps_machine_folders(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp = pathlib.Path(tmp)
            boot = tmp / "boot.rom"
            boot.write_bytes(b"\x01" * 16384)
            for folder, name, fill in (
                    ("Electron", "Plus 1 v1.0.rom", 5),
                    ("BBC Shared", "BASIC2 (1982).rom", 6),
                    ("BBC Shared", "BOOT.rom", 1),
                    ("Elsewhere", "Other.rom", 7)):
                (tmp / "tree" / folder).mkdir(parents=True, exist_ok=True)
                (tmp / "tree" / folder / name).write_bytes(
                    bytes([fill]) * 16384)
            (tmp / "tree" / "Electron" / "notes.txt").write_text("x")
            found = make_card.tree_roms(tmp / "tree", {"OS12.ROM": boot})
            self.assertEqual([n for n, _ in found], [
                "roms/BBC Shared/BASIC2 (1982).rom",
                "roms/Electron/Plus 1 v1.0.rom"])

    def test_every_board_boots(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp = pathlib.Path(tmp)
            fw = tmp / "fw"
            write_firmware(fw, lambda name: name.encode())
            kernels = {}
            image = tmp / "card.img"
            argv = ["--image", str(image), "--size-mb", "64",
                    "--firmware", str(fw), "--roms", str(tmp)]
            for flag, name in (("--kernel", "kernel8.img"),
                               ("--kernel-pi4", "kernel8-rpi4.img"),
                               ("--kernel-pi5", "kernel_2712.img")):
                kernels[name] = tmp / name
                kernels[name].write_bytes(name.encode())
                argv += [flag, str(kernels[name])]
            make_card.build_image(make_card.parse_args(argv))
            volume = fat_image.FatVolume(image)
            try:
                for name in kernels:
                    self.assertEqual(volume.read_file(name), name.encode())
                for name in ("start4.elf", "fixup4.dat", "armstub8-rpi4.bin",
                             "bcm2711-rpi-4-b.dtb", "bcm2712-rpi-5-b.dtb",
                             "bcm2712d0-rpi-5-b.dtb", "bcm2712-rpi-500.dtb",
                             "overlays/bcm2712d0.dtbo"):
                    self.assertEqual(volume.read_file(name), name.encode())
                config = volume.read_file("config.txt").decode()
                for line in ("[pi3+]", "temp_soft_limit=70", "[pi4]",
                             "armstub=armstub8-rpi4.bin",
                             "kernel=kernel8-rpi4.img", "[pi5]",
                             "kernel=kernel_2712.img"):
                    self.assertIn(line, config.splitlines())
                self.assertIn(b"socmaxtemp=75", volume.read_file("cmdline.txt"))
            finally:
                volume.close()

    def test_only_named_kernels_get_sections(self):
        text = make_card.config_txt(["pi4"])
        self.assertIn("[pi4]", text)
        self.assertNotIn("[pi3]", text)
        self.assertNotIn("kernel_2712.img", text)
        self.assertTrue(text.endswith("[all]\n"))
        full = make_card.config_txt(list(make_card.KERNELS))
        self.assertLess(full.index("[pi3]"), full.index("[pi4]"))
        self.assertLess(full.index("[pi4]"), full.index("[pi5]"))

    def test_no_config_without_options(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp = pathlib.Path(tmp)
            fw = tmp / "fw"
            fw.mkdir()
            write_firmware(fw, lambda name: b"f")
            roms = tmp / "roms"
            roms.mkdir()
            kernel = tmp / "k.img"
            kernel.write_bytes(b"k")
            image = tmp / "card.img"
            args = make_card.parse_args([
                "--image", str(image), "--size-mb", "64", "--firmware",
                str(fw), "--kernel", str(kernel), "--roms", str(roms)])
            make_card.build_image(args)
            volume = fat_image.FatVolume(image)
            try:
                self.assertIsNone(volume.find("config/acorn.ini"))
                self.assertEqual(make_card.bootable_machines({}), [])
                self.assertEqual(
                    make_card.bootable_machines(
                        {"ELECTRON.ROM": pathlib.Path("x")}), ["electron"])
            finally:
                volume.close()

    def test_missing_firmware_fails(self):
        with tempfile.TemporaryDirectory() as tmp:
            args = make_card.parse_args([
                "--image", f"{tmp}/c.img", "--firmware", tmp,
                "--kernel", f"{tmp}/k"])
            with self.assertRaises(make_card.CardError):
                make_card.build_image(args)


if __name__ == "__main__":
    unittest.main()
