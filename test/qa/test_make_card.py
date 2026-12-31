#!/usr/bin/env python3
"""Tests for tools/make_card.py: device safety, config and image contents."""

from __future__ import annotations

import contextlib
import io
import json
import os
import pathlib
import re
import sys
import tempfile
import zipfile
import unittest
from unittest import mock

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "tools"))
sys.path.insert(0, str(REPO_ROOT / "tools" / "qa"))

import assets  # noqa: E402
import case_presets  # noqa: E402
import fat_image  # noqa: E402
import make_card  # noqa: E402
import make_sd  # noqa: E402
import wifi_firmware  # noqa: E402

# The repository's own roms/ must not leak into the images these tests build.
make_card.ROM_TREE = pathlib.Path("/nonexistent/roms")
make_card.MMB_DEFAULT = pathlib.Path("/nonexistent/BEEB.MMB")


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


JSON_LINE = re.compile(r'\r\{"type": .*\}\n')


def events(text: str) -> list[dict]:
    return [json.loads(m[1:]) for m in JSON_LINE.findall(text)]


class ProgressEvents(unittest.TestCase):
    def tearDown(self):
        make_card.PROGRESS_JSON = False

    def write(self, flag):
        make_card.PROGRESS_JSON = flag
        with tempfile.TemporaryDirectory() as tmp:
            tmp = pathlib.Path(tmp)
            image = tmp / "card.img"
            image.write_bytes(os.urandom(9 * 1024 * 1024))
            target = tmp / "target"
            target.write_bytes(b"\0" * (10 * 1024 * 1024))
            out = io.StringIO()
            node = disk(path=str(target))
            with mock.patch.object(make_card, "find_device",
                                   return_value=(target, node)), \
                    contextlib.redirect_stdout(out):
                make_card.write_device(image, str(target), True, False,
                                       devices=[node])
            self.assertEqual(target.read_bytes()[:image.stat().st_size],
                             image.read_bytes())
        return out.getvalue()

    def test_write_events_and_unchanged_text(self):
        plain = self.write(False)
        text = self.write(True)
        self.assertEqual(events(plain), [])
        self.assertTrue(plain.startswith("target: "))
        seen = events(text)
        self.assertEqual([e["value"] for e in seen if e["type"] == "step"],
                         ["write", "verify"])
        for step in ("write", "verify"):
            fractions = []
            current = None
            for e in seen:
                if e["type"] == "step":
                    current = e["value"]
                elif current == step:
                    fractions.append(e["value"])
            self.assertEqual(fractions, sorted(fractions))
            self.assertEqual(fractions[-1], 1.0)
        stripped = JSON_LINE.sub("", text)
        norm = lambda t: re.sub(r"/\S*/target", "T", t)  # noqa: E731
        self.assertEqual(norm(stripped), norm(plain))

    def test_build_steps_and_partial_image_removed(self):
        make_card.PROGRESS_JSON = True
        out = io.StringIO()
        with tempfile.TemporaryDirectory() as tmp:
            tmp = pathlib.Path(tmp)
            fw = tmp / "fw"
            fw.mkdir()
            write_firmware(fw, lambda name: b"f")
            kernel = tmp / "k.img"
            kernel.write_bytes(b"k")
            image = tmp / "card.img"
            args = make_card.parse_args([
                "--image", str(image), "--size-mb", "64", "--firmware",
                str(fw), "--kernel", str(kernel), "--roms", str(tmp),
                "--no-prompt"])
            with contextlib.redirect_stdout(out):
                make_card.build_image(args)
            self.assertTrue(image.is_file())
            with mock.patch.object(make_card.fat_image.FatVolume, "add_file",
                                   side_effect=KeyboardInterrupt), \
                    contextlib.redirect_stdout(io.StringIO()):
                with self.assertRaises(KeyboardInterrupt):
                    make_card.build_image(args)
            self.assertFalse(image.exists())
        self.assertEqual([e["value"] for e in events(out.getvalue())],
                         ["firmware", "image"])

    def test_kernel_output_is_passed_on(self):
        make_card.PROGRESS_JSON = True
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            code = make_card.run_step(["echo", "building"])
        self.assertEqual(code, 0)
        self.assertEqual(out.getvalue(), "building\n")


class DiskList(unittest.TestCase):
    def test_disks_gives_reasons_and_list_prints_them(self):
        system = disk(path="/dev/sda", rm=False, tran="sata")
        part = {"name": "sdc1", "path": "/dev/sdc1", "type": "part"}
        nodes = [disk(), system, part]
        found = make_card.disks(nodes)
        self.assertEqual([n["path"] for n, _ in found],
                         ["/dev/sdb", "/dev/sda"])
        self.assertEqual(found[0][1], [])
        self.assertTrue(found[1][1])
        out = io.StringIO()
        with mock.patch.object(make_card, "lsblk_devices",
                               return_value=nodes), \
                contextlib.redirect_stdout(out):
            make_card.list_devices()
        lines = out.getvalue().splitlines()
        self.assertEqual(lines[0], "/dev/sdb  32.0 GB  SD Reader  [ok]")
        self.assertIn("[refused: ", lines[1])
        self.assertEqual(len(lines), 2)

    def test_available_machines_follows_the_boot_roms(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp = pathlib.Path(tmp)
            (tmp / "OS12.ROM").write_bytes(b"x")
            args = make_card.parse_args(["--roms", str(tmp)])
            self.assertEqual(make_card.available_machines(args),
                             make_card.bootable_machines(
                                 make_card.find_roms(args)))
            self.assertIn("modelb", make_card.available_machines(args))
            self.assertNotIn("master", make_card.available_machines(args))


class Plus3Rom(unittest.TestCase):
    def test_electron_without_adfs_is_warned(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp = pathlib.Path(tmp)
            (tmp / "ELECTRON.ROM").write_bytes(b"x")
            roms = make_card.find_roms(make_card.parse_args(
                ["--roms", str(tmp)]))
            self.assertIn("ELKADFS.ROM", make_card.plus3_warning(roms))
            (tmp / "ELKADFS.ROM").write_bytes(b"x")
            roms = make_card.find_roms(make_card.parse_args(
                ["--roms", str(tmp)]))
            self.assertIsNone(make_card.plus3_warning(roms))

    def test_no_electron_no_warning(self):
        self.assertIsNone(make_card.plus3_warning({"OS12.ROM": None}))

    def test_users_adfs_file_is_the_boot_rom(self):
        name = pathlib.PurePosixPath(
            "Electron/ADFS v1.00 (1983)(Acorn).rom")
        self.assertEqual(assets.builtin_alias(name), "electron_adfs_rom")


class ElectronDfsRom(unittest.TestCase):
    def test_users_dfs_file_is_a_card_rom(self):
        name = pathlib.PurePosixPath("Electron/DFS v2.20 (1986)(ACP).rom")
        self.assertEqual(assets.builtin_alias(name), "electron_dfs_rom")
        self.assertIn(("electron_dfs_rom", "ELKDFS.ROM", False),
                      make_sd.CARD_ROMS)

    def test_dfs_rom_reaches_the_card_from_a_rom_folder(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp = pathlib.Path(tmp)
            (tmp / "ELKDFS.ROM").write_bytes(b"x")
            roms = make_card.find_roms(make_card.parse_args(
                ["--roms", str(tmp)]))
            self.assertIn("ELKDFS.ROM", roms)


class DeviceFlow(unittest.TestCase):
    """The command line around --device: what is refused before a build, and
    which process does the write."""

    def run_main(self, argv, euid=1000, env=None, devices=None):
        calls = []
        err = io.StringIO()
        patches = [
            mock.patch.object(make_card, "build_image",
                              side_effect=lambda a: calls.append("build")),
            mock.patch.object(make_card, "lsblk_devices",
                              return_value=devices or [disk()]),
            mock.patch.object(pathlib.Path, "is_block_device",
                              return_value=True),
            mock.patch.object(make_card.os, "geteuid", return_value=euid),
            mock.patch.dict(make_card.os.environ, env or {}, clear=False),
            mock.patch.object(
                make_card.subprocess, "run",
                side_effect=lambda c, **k: calls.append(c) or
                mock.Mock(returncode=0)),
            contextlib.redirect_stderr(err),
        ]
        with contextlib.ExitStack() as stack:
            for patch in patches:
                stack.enter_context(patch)
            code = make_card.main(argv)
        return code, calls, err.getvalue()

    def test_bad_device_is_refused_before_the_build(self):
        mounted = disk(path="/dev/null")
        mounted["children"][0]["mountpoints"] = ["/media/card"]
        code, calls, err = self.run_main(
            ["--device", "/dev/null", "--no-prompt"], devices=[mounted])
        self.assertEqual(code, 2)
        self.assertEqual(calls, [])
        self.assertIn("unmount", err)
        self.assertIn("udisksctl unmount -b", err)

    def test_empty_reader_is_refused(self):
        self.assertTrue(make_card.check_device(disk(size=0)))

    def test_sudo_python_writes_no_bytecode(self):
        _, calls, _ = self.run_main(
            ["--device", "/dev/null", "--yes", "--no-prompt"],
            devices=[disk(path="/dev/null")])
        self.assertIn("-B", calls[1][:3])

    def test_user_builds_then_sudo_writes(self):
        code, calls, _ = self.run_main(
            ["--device", "/dev/null", "--yes", "--no-prompt"],
            devices=[disk(path="/dev/null")])
        self.assertEqual(code, 0)
        self.assertEqual(calls[0], "build")
        command = calls[1]
        self.assertEqual(command[0], "sudo")
        self.assertIn("--write-image", command)
        self.assertEqual(command[command.index("--device") + 1], "/dev/null")
        self.assertIn("--yes", command)

    def test_sudo_is_not_used_to_build(self):
        code, calls, err = self.run_main(
            ["--device", "/dev/null", "--no-prompt"], euid=0,
            env={"SUDO_USER": "someone"}, devices=[disk(path="/dev/null")])
        self.assertEqual(code, 2)
        self.assertEqual(calls, [])
        self.assertIn("without sudo", err)

    def test_write_image_needs_a_device(self):
        code, calls, err = self.run_main(["--write-image", "card.img"])
        self.assertEqual(code, 2)
        self.assertIn("needs --device", err)

    def test_write_waits_for_the_device_name(self):
        with tempfile.TemporaryDirectory() as tmp:
            image = pathlib.Path(tmp) / "card.img"
            image.write_bytes(b"x" * 1024)
            with mock.patch.object(pathlib.Path, "is_block_device",
                                   return_value=True), \
                    mock.patch("builtins.input", return_value="/dev/sdx"), \
                    mock.patch.object(make_card.os, "open") as opened, \
                    contextlib.redirect_stdout(io.StringIO()):
                with self.assertRaises(make_card.CardError) as caught:
                    make_card.write_device(image, "/dev/null", False, False,
                                           devices=[disk(path="/dev/null")])
            self.assertIn("not confirmed", str(caught.exception))
            opened.assert_not_called()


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

    def test_clock(self):
        args = self.args("--ntp", "on", "--ntp-server", "10.0.2.2:12345",
                         "--timezone", "UK")
        make_card.check_settings(args)
        lines = make_card.generate_config(args, {}).splitlines()
        self.assertEqual(lines[-3:], ["ntp = on",
                                      "ntp_server = 10.0.2.2:12345",
                                      "timezone = uk"])
        args = self.args("--timezone=-300")
        make_card.check_settings(args)
        self.assertIn("timezone = -300",
                      make_card.generate_config(args, {}).splitlines())
        self.assertNotIn("ntp", make_card.generate_config(self.args("--machine", "bplus"), {}))
        for bad in (["--timezone=841"], ["--timezone=-721"],
                    ["--timezone=1h"], ["--ntp-server=a..b"],
                    ["--ntp-server=x:70000"], ["--ntp-server=x:0"],
                    ["--ntp-server=-x.org"], ["--ntp-server=a b"]):
            with self.assertRaises(make_card.CardError, msg=bad):
                make_card.check_settings(self.args(*bad))

    def test_case(self):
        args = self.args("--case", "NESPi4")
        make_card.check_case(args)
        text = make_card.generate_config(args, {})
        self.assertIn("case = retroflag", text.splitlines())
        self.assertTrue(make_card.wants_config(self.args("--case", "gpi"), {}))
        text = make_card.generate_config(self.args("--case", "none"), {})
        self.assertNotIn("case", text)
        text = make_card.generate_config(
            self.args("--case", "fan", "--fan-pin", "14"), {})
        self.assertIn("case = fan", text.splitlines())
        for bad in (["--case", "custom"], ["--case", "toaster"],
                    ["--case", "fan"]):
            with self.assertRaises(make_card.CardError, msg=bad):
                make_card.check_settings(self.args(*bad))

    def test_case_names_match_firmware(self):
        src = (REPO_ROOT / "src/frontend/bbc_case.c").read_text()
        rows = re.findall(r'\[BBC_CASE_\w+\] = \{"([\w-]+)"', src)
        self.assertEqual(tuple(rows), case_presets.PRESETS)
        found = dict(re.findall(r'\{"([\w+-]+)", (BBC_CASE_\w+)\}', src))
        by_enum = dict(zip(re.findall(r'\[(BBC_CASE_\w+)\] = \{"', src), rows))
        self.assertEqual({a: by_enum[e] for a, e in found.items()},
                         case_presets.ALIASES)

    def test_fan(self):
        text = make_card.generate_config(self.args("--fan-pin", "14"), {})
        self.assertIn("fan_pin = 14", text.splitlines())
        text = make_card.generate_config(self.args("--fan-pin", "18"), {})
        self.assertIn("fan_pin = 18", text.splitlines())
        self.assertNotIn("fan_on", text)
        text = make_card.generate_config(
            self.args("--fan-pin", "4", "--fan-on", "65", "--fan-off", "55"), {})
        self.assertIn("fan_on = 65", text.splitlines())
        self.assertIn("fan_off = 55", text.splitlines())
        self.assertTrue(make_card.wants_config(self.args("--fan-pin", "4"), {}))
        self.assertNotIn("fan_", make_card.generate_config(self.args(), {}))
        for argv in (("--fan-pin", "2"), ("--fan-pin", "15"),
                     ("--fan-on", "60"), ("--fan-pin", "4", "--fan-off", "70"),
                     ("--fan-pin", "4", "--fan-on", "90")):
            with self.assertRaises(make_card.CardError):
                make_card.check_settings(self.args(*argv))

    def test_pi_clock_option(self):
        self.assertEqual(self.args().pi_clock, "standard")
        make_card.check_settings(self.args("--pi-clock", "mild"))
        with self.assertRaises(make_card.CardError):
            make_card.check_settings(self.args("--pi-clock", "ludicrous"))

    def test_pi_clock_refused_without_acknowledgement(self):
        for step in ("mild", "medium", "high"):
            with self.assertRaises(make_card.CardError):
                make_card.check_settings(
                    self.args("--pi-clock", step, "--no-prompt", "--yes"))
            make_card.check_settings(self.args(
                "--pi-clock", step, "--no-prompt",
                "--pi-clock-risk-accepted"))
        make_card.check_settings(self.args("--no-prompt"))

    def test_pi_clock_typed_word(self):
        args = self.args("--pi-clock", "mild")
        make_card.confirm_pi_clock(args, lambda _: "OVERCLOCK")
        self.assertTrue(args.pi_clock_risk_accepted)
        for answer in ("", "yes", "overclock"):
            args = self.args("--pi-clock", "mild", "--yes")
            with self.assertRaises(make_card.CardError):
                make_card.confirm_pi_clock(args, lambda _: answer)

    def test_pi_clock_prompt_shows_the_warning(self):
        args = self.args("--pi-clock", "high")
        err = io.StringIO()
        with contextlib.redirect_stderr(err):
            make_card.confirm_pi_clock(args, lambda _: "OVERCLOCK")
        self.assertIn("AT YOUR OWN RISK", err.getvalue())
        self.assertIn("accepts none", err.getvalue())

    def test_pi_clock_standard_asks_nothing(self):
        def fail(_):
            raise AssertionError("asked")
        make_card.confirm_pi_clock(self.args(), fail)

    def test_pi_clock_cooling_warning(self):
        warn = make_card.pi_clock_cooling_warning
        self.assertIsNone(warn(self.args()))
        self.assertIsNone(warn(self.args("--pi-clock", "mild")))
        self.assertIn("fan", warn(self.args("--pi-clock", "medium")))
        self.assertIn("high", warn(self.args("--pi-clock", "high")))
        self.assertIsNone(warn(self.args("--pi-clock", "high",
                                         "--fan-pin", "14")))

    def test_net_wait(self):
        text = make_card.generate_config(self.args("--net-wait"), {})
        self.assertIn("net_wait = on", text.splitlines())
        self.assertNotIn("net_wait_timeout", text)
        text = make_card.generate_config(self.args("--net-wait", "45"), {})
        self.assertIn("net_wait_timeout = 45", text.splitlines())
        self.assertTrue(make_card.wants_config(self.args("--net-wait"), {}))
        self.assertNotIn("net_wait", make_card.generate_config(self.args(), {}))

    def test_control_port(self):
        with tempfile.TemporaryDirectory() as tmp:
            secret = pathlib.Path(tmp) / "pw"
            secret.write_text("longenough\n", encoding="utf-8")
            args = self.args("--control-password-file", str(secret),
                             "--control-firmware")
            make_card.check_settings(args)
            lines = make_card.generate_config(args, {}).splitlines()
            self.assertIn("control = on", lines)
            self.assertIn("control_password = longenough", lines)
            self.assertIn("control_firmware = on", lines)
            self.assertTrue(make_card.wants_config(args, {}))
            secret.write_text("short\n", encoding="utf-8")
            with self.assertRaises(make_card.CardError):
                make_card.check_settings(
                    self.args("--control-password-file", str(secret)))
        with self.assertRaises(make_card.CardError):
            make_card.check_settings(self.args("--control-firmware"))
        self.assertNotIn(
            "control = on",
            make_card.generate_config(self.args(), {}).splitlines())

    def test_control_evict_seconds(self):
        with tempfile.TemporaryDirectory() as tmp:
            secret = pathlib.Path(tmp) / "pw"
            secret.write_text("longenough\n", encoding="utf-8")
            pw = ("--control-password-file", str(secret))

            def lines(*extra):
                args = self.args(*pw, *extra)
                make_card.check_settings(args)
                return make_card.generate_config(args, {}).splitlines()

            self.assertIn("control_evict_seconds = 90",
                          lines("--control-evict-seconds", "90"))
            self.assertIn("control_evict_seconds = 5",
                          lines("--control-evict-seconds", "5"))
            self.assertNotIn("control_evict_seconds = 30",
                             lines("--control-evict-seconds", "30"))
            self.assertFalse([x for x in lines()
                              if x.startswith("control_evict_seconds")])
            for bad in ("4", "3601", "0", "-1"):
                with self.assertRaises(make_card.CardError, msg=bad):
                    lines("--control-evict-seconds", bad)
        with self.assertRaises(make_card.CardError):
            make_card.check_settings(
                self.args("--control-evict-seconds", "90"))

    def test_net_wait_range(self):
        for bad in ("0", "121"):
            with self.assertRaises(make_card.CardError):
                make_card.check_settings(self.args("--net-wait", bad))

    def test_status_bar(self):
        for value in ("off", "on", "activity"):
            args = self.args("--status-bar", value)
            text = make_card.generate_config(args, {})
            self.assertIn(f"statusbar = {value}", text.splitlines())
            self.assertTrue(make_card.wants_config(args, {}))
        args = self.args()
        self.assertIsNone(args.status_bar)
        self.assertNotIn("statusbar", make_card.generate_config(args, {}))
        self.assertFalse(make_card.wants_config(args, {}))

    def test_status_bar_rejects_other_values(self):
        with contextlib.redirect_stderr(io.StringIO()):
            with self.assertRaises(SystemExit):
                self.args("--status-bar", "always")

    def test_make_sd_mmb_config(self):
        text = make_sd.mmb_config({"MMFS.ROM", "MAMMFS.ROM", "DFS223.ROM"})
        lines = text.splitlines()
        self.assertEqual(lines[:2], ["# Acorn machine configuration",
                                     "mmb = MMC/BEEB.MMB"])
        self.assertIn("slot8 = MAMMFS.ROM", lines)
        # DFS above MMFS, so the disc drives stay usable.
        self.assertIn("slot14 = DFS223.ROM", lines)
        self.assertIn("slot13 = MMFS.ROM", lines)
        self.assertNotIn("slot14 = DNFS.ROM", lines)
        self.assertEqual(make_sd.mmb_config(set()).count("["), 0)

    def test_make_sd_mmb_config_electron(self):
        lines = make_sd.mmb_config({"EMMFS.ROM", "ELECTRON.ROM"}).splitlines()
        self.assertIn("[electron]", lines)
        self.assertIn("slot4 = EMMFS.ROM", lines)
        self.assertIn("plus1 = on", lines)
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
                                  answers("", "", "", "", ""))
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
                    "bad name", "beeb", "no"))
        self.assertEqual((args.machine, args.remote, args.remote_password,
                          args.hostname),
                         ("master128", "on", "secret", "beeb"))
        text = make_card.generate_config(args, {})
        for line in ("machine = master128", "remote = on",
                     "remote_password = secret", "hostname = beeb"):
            self.assertIn(line, text)

    def test_wifi_questions(self):
        args = card_args()
        secret = answers("hunter2hunter2")
        make_card.prompt_settings(
            args, ["modelb"],
            answers("", "yes", "", "beeb", "yes", "Home Net", "gb"), secret)
        self.assertEqual((args.wifi_ssid, args.wifi_pass, args.wifi_country),
                         ("Home Net", "hunter2hunter2", "GB"))

    def test_wifi_answers_asked_again_when_bad(self):
        args = card_args()
        make_card.prompt_settings(
            args, [],
            answers("yes", "", "", "maybe", "y", "net", "GBR",
                    "net", "US"),
            answers("short", "password1"))
        self.assertEqual((args.wifi_ssid, args.wifi_pass, args.wifi_country),
                         ("net", "password1", "US"))

    def test_no_wifi_by_default(self):
        args = card_args()
        make_card.prompt_settings(args, [], answers("yes", "", "", ""))
        self.assertIsNone(args.wifi_ssid)

    def test_no_remote_skips_password_and_hostname(self):
        args = card_args()
        make_card.prompt_settings(args, ["modelb"], answers("", "no"))
        self.assertEqual((args.remote, args.remote_password, args.hostname),
                         ("off", None, None))

    def test_no_machine_question_without_roms(self):
        args = card_args()
        make_card.prompt_settings(args, [], answers("yes", "", "", ""))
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
                         ["--ntp", "off"], ["--timezone", "60"],
                         ["--ip", "10.0.0.2", "--netmask", "255.0.0.0"]):
                self.assertFalse(make_card.should_prompt(card_args(*argv)))
        finally:
            sys.stdin, sys.stdout = old
        self.assertFalse(make_card.should_prompt(card_args()))


def fake_wifi_cache(folder):
    names = (list(wifi_firmware.BLOBS) + list(wifi_firmware.LICENCES.values())
             + ["SOURCE"])
    folder.mkdir(parents=True, exist_ok=True)
    for name in names:
        (folder / name).write_bytes(name.encode())
    (folder / "REVISION").write_text(wifi_firmware.REVISION + "\n")


class KernelReuse(unittest.TestCase):
    """A kernel is rebuilt only when something it is built from is newer."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        root = pathlib.Path(self.tmp.name)
        self.source = root / "src"
        self.source.mkdir()
        (self.source / "a.c").write_text("int a;\n")
        self.kernel = root / "kernel8-rpi4.img"
        self.kernel.write_bytes(b"kernel")
        self.saved = (make_card.KERNEL_INPUTS, make_card.CIRCLE_INPUTS,
                      dict(make_card.KERNEL_BUILT))
        make_card.KERNEL_INPUTS = (str(self.source),)
        make_card.CIRCLE_INPUTS = ()
        for board in make_card.KERNELS:
            other = root / f"{board}.img"
            other.write_bytes(b"kernel")
            make_card.KERNEL_BUILT[board] = other
        make_card.KERNEL_BUILT["pi4"] = self.kernel

    def tearDown(self):
        (make_card.KERNEL_INPUTS, make_card.CIRCLE_INPUTS,
         built) = self.saved
        make_card.KERNEL_BUILT.clear()
        make_card.KERNEL_BUILT.update(built)
        self.tmp.cleanup()

    def age(self, path, seconds):
        when = path.stat().st_mtime - seconds
        os.utime(path, (when, when))

    def test_a_kernel_newer_than_its_sources_is_current(self):
        self.age(self.source / "a.c", 60)
        self.assertTrue(make_card.kernel_current("pi4"))

    def test_a_changed_source_makes_it_stale(self):
        self.age(self.kernel, 60)
        self.assertFalse(make_card.kernel_current("pi4"))

    def test_a_missing_kernel_is_stale(self):
        self.kernel.unlink()
        self.assertFalse(make_card.kernel_current("pi4"))

    def test_choose_kernels_builds_only_stale_boards(self):
        built = []
        with mock.patch.object(make_card, "kernel_current",
                               side_effect=lambda b: b != "pi3"), \
                mock.patch.object(make_card, "build_kernel",
                                  side_effect=lambda b: built.append(b)
                                  or self.kernel), \
                contextlib.redirect_stdout(io.StringIO()):
            make_card.choose_kernels(card_args())
        self.assertEqual(built, ["pi3"])

    def test_rebuild_builds_every_board(self):
        built = []
        with mock.patch.object(make_card, "kernel_current",
                               return_value=True), \
                mock.patch.object(make_card, "build_kernel",
                                  side_effect=lambda b: built.append(b)
                                  or self.kernel), \
                contextlib.redirect_stdout(io.StringIO()):
            make_card.choose_kernels(card_args("--rebuild"))
        self.assertEqual(sorted(built), ["pi3", "pi4", "pi5"])


class Confirm(unittest.TestCase):
    NODE = disk(path="/dev/sdx")

    def confirm(self, *answers):
        with mock.patch("builtins.input", side_effect=list(answers)) as asked, \
                contextlib.redirect_stdout(io.StringIO()):
            try:
                make_card.confirm_device(self.NODE)
                return True, asked.call_count
            except make_card.CardError:
                return False, asked.call_count

    def test_yes_goes_on(self):
        self.assertEqual(self.confirm("yes"), (True, 1))
        self.assertEqual(self.confirm("Y"), (True, 1))

    def test_the_device_path_goes_on(self):
        self.assertEqual(self.confirm("/dev/sdx"), (True, 1))

    def test_a_typo_asks_again(self):
        self.assertEqual(self.confirm("syes", "yes"), (True, 2))

    def test_no_or_enter_stops_at_once(self):
        self.assertEqual(self.confirm("no"), (False, 1))
        self.assertEqual(self.confirm(""), (False, 1))

    def test_three_wrong_answers_stop(self):
        self.assertEqual(self.confirm("a", "b", "c"), (False, 3))

    def test_the_card_is_agreed_before_the_build(self):
        args = card_args("--device", "/dev/sdx", "--no-prompt")
        with mock.patch.object(make_card, "firmware_files", return_value=[]), \
                mock.patch.object(make_card, "find_roms", return_value={}), \
                mock.patch.object(make_card, "find_device",
                                  return_value=("/dev/sdx", self.NODE)), \
                mock.patch("builtins.input", return_value="no"), \
                mock.patch.object(make_card, "choose_kernels") as kernels, \
                contextlib.redirect_stdout(io.StringIO()), \
                contextlib.redirect_stderr(io.StringIO()):
            with self.assertRaises(make_card.CardError):
                make_card.build_image(args)
        kernels.assert_not_called()


class WifiSettings(unittest.TestCase):
    def test_psk_matches_the_standard_vector(self):
        self.assertEqual(
            make_card.wifi_psk("password", "IEEE"),
            "f42c6fc52df0ebef9ebb4b90b38a5f902e83fe1b135a70e23aed762e9710a12e")

    def test_conf_has_the_hash_and_not_the_passphrase(self):
        text = make_card.wifi_conf("Home Net", "hunter2hunter2", "GB")
        self.assertTrue(text.startswith("country=GB\nnetwork={\n"))
        self.assertIn("ssid=" + "Home Net".encode().hex(), text)
        self.assertIn("psk=" + make_card.wifi_psk("hunter2hunter2",
                                                   "Home Net"), text)
        self.assertNotIn("hunter2", text)
        self.assertIn("key_mgmt=WPA-PSK", text)

    def check(self, *argv):
        make_card.check_settings(card_args(*argv))

    def test_good_options_pass_and_country_is_upper_cased(self):
        args = card_args("--wifi-ssid", "net", "--wifi-pass", "password1",
                         "--wifi-country", "gb")
        make_card.check_settings(args)
        self.assertEqual(args.wifi_country, "GB")

    def test_bad_options_refused(self):
        good = ["--wifi-ssid", "net", "--wifi-pass", "password1",
                "--wifi-country", "GB"]
        for change in (["--wifi-country", "GBR"], ["--wifi-pass", "short"],
                       ["--wifi-pass", "x" * 64], ["--wifi-ssid", ""],
                       ["--wifi-ssid", "n" * 33],
                       ["--wifi-pass", "caf\u00e9caf\u00e9"]):
            argv = good + change
            with self.subTest(change=change):
                with self.assertRaises(make_card.CardError):
                    self.check(*argv)

    def test_incomplete_options_refused(self):
        for argv in (["--wifi-ssid", "net"],
                     ["--wifi-ssid", "net", "--wifi-country", "GB"],
                     ["--wifi-pass", "password1"],
                     ["--wifi-country", "GB"]):
            with self.subTest(argv=argv):
                with self.assertRaises(make_card.CardError):
                    self.check(*argv)

    def test_passphrase_file(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = pathlib.Path(tmp) / "pw"
            path.write_text("password1\n")
            args = card_args("--wifi-ssid", "net", "--wifi-country", "GB",
                             "--wifi-pass-file", str(path))
            make_card.check_settings(args)
            self.assertEqual(args.wifi_pass, "password1")
            both = card_args("--wifi-ssid", "net", "--wifi-country", "GB",
                             "--wifi-pass-file", str(path),
                             "--wifi-pass", "password1")
            with self.assertRaises(make_card.CardError):
                make_card.check_settings(both)
            missing = card_args("--wifi-ssid", "net", "--wifi-country", "GB",
                                "--wifi-pass-file", str(path) + "x")
            with self.assertRaises(make_card.CardError):
                make_card.check_settings(missing)

    def test_remote_password_file(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = pathlib.Path(tmp) / "pw"
            path.write_text("secret\n")
            args = card_args("--remote", "on", "--remote-password-file",
                             str(path))
            make_card.check_settings(args)
            self.assertEqual(args.remote_password, "secret")
            path.write_text("too long a password")
            with self.assertRaises(make_card.CardError):
                make_card.check_settings(card_args(
                    "--remote-password-file", str(path)))
            with self.assertRaises(make_card.CardError):
                make_card.check_settings(card_args(
                    "--remote-password-file", str(path),
                    "--remote-password", "x"))
            with self.assertRaises(make_card.CardError):
                make_card.check_settings(card_args(
                    "--remote-password-file", str(path) + "x"))

    def test_link_is_written_only_when_given(self):
        self.assertNotIn("link", make_card.generate_config(
            card_args("--hostname", "beeb"), {}))
        self.assertIn("link = ethernet\n", make_card.generate_config(
            card_args("--link", "ethernet"), {}))
        self.assertTrue(make_card.wants_config(card_args("--link", "wifi"),
                                               {}))

    def test_options_settle_the_prompt(self):
        class Tty:
            def isatty(self):
                return True
        old = sys.stdin, sys.stdout
        sys.stdin = sys.stdout = Tty()
        try:
            for argv in (["--wifi-ssid", "n"], ["--wifi-pass", "p"],
                         ["--wifi-pass-file", "f"]):
                self.assertFalse(make_card.should_prompt(card_args(*argv)))
        finally:
            sys.stdin, sys.stdout = old


class Image(unittest.TestCase):
    def build(self, tmp, *extra, kernel_data=b"k"):
        fw = tmp / "fw"
        fw.mkdir()
        write_firmware(fw, lambda name: b"f")
        roms = tmp / "roms"
        roms.mkdir()
        kernel = tmp / "k.img"
        kernel.write_bytes(kernel_data)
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

    def test_status_bar_reaches_the_card(self):
        for value in ("on", "activity"):
            with tempfile.TemporaryDirectory() as tmp:
                ini = self.build(pathlib.Path(tmp), "--status-bar", value)
            self.assertIn(f"statusbar = {value}", ini.splitlines())
        with tempfile.TemporaryDirectory() as tmp:
            self.assertIsNone(self.build(pathlib.Path(tmp)))

    def wifi_card(self, *extra):
        with tempfile.TemporaryDirectory() as tmp:
            tmp = pathlib.Path(tmp)
            cache = tmp / "wifi"
            fake_wifi_cache(cache)
            self.build(tmp, "--wifi-firmware", str(cache), *extra)
            volume = fat_image.FatVolume(tmp / "card.img")
            try:
                def get(name):
                    found = volume.find(name)
                    return None if found is None else volume.read_file(name)
                return {n: get(n) for n in (
                    "config/wpa_supplicant.conf", "firmware/SOURCE",
                    "firmware/LICENCE.cypress",
                    "firmware/brcmfmac43455-sdio.bin",
                    "firmware/brcmfmac43455-sdio.raspberrypi,5-model-b.bin")}
            finally:
                volume.close()

    WIFI = ["--wifi-ssid", "net", "--wifi-pass", "password1",
            "--wifi-country", "GB"]

    def test_the_driver_licence_is_always_on_the_card(self):
        found = self.wifi_card()
        self.assertIsNone(found["config/wpa_supplicant.conf"])
        with tempfile.TemporaryDirectory() as tmp:
            self.build(pathlib.Path(tmp))
            volume = fat_image.FatVolume(pathlib.Path(tmp) / "card.img")
            try:
                text = volume.read_file("firmware/LICENCE.plan9")
            finally:
                volume.close()
        self.assertIn(b"Plan 9 Foundation", text)

    def test_wifi_files_reach_the_card(self):
        found = self.wifi_card(*self.WIFI)
        self.assertTrue(all(v is not None for v in found.values()), found)
        self.assertIn(b"country=GB", found["config/wpa_supplicant.conf"])
        self.assertNotIn(b"password1", found["config/wpa_supplicant.conf"])

    def test_no_wifi_files_without_a_network_or_with_remote_off(self):
        for extra in ([], ["--remote", "off", *self.WIFI]):
            found = self.wifi_card(*extra)
            self.assertTrue(all(v is None for v in found.values()), extra)

    def test_failed_firmware_fetch_keeps_the_network_settings(self):
        def refuse(cache):
            raise wifi_firmware.FirmwareError("no network")
        old = wifi_firmware.fetch
        wifi_firmware.fetch = refuse
        err = io.StringIO()
        try:
            with tempfile.TemporaryDirectory() as tmp, \
                    contextlib.redirect_stderr(err):
                self.build(pathlib.Path(tmp), *self.WIFI)
                volume = fat_image.FatVolume(pathlib.Path(tmp) / "card.img")
                try:
                    self.assertIsNone(volume.find("firmware/SOURCE"))
                    self.assertIsNotNone(
                        volume.find("config/wpa_supplicant.conf"))
                finally:
                    volume.close()
        finally:
            wifi_firmware.fetch = old
        self.assertIn("no Wi-Fi firmware on the card", err.getvalue())

    def built_with(self, kernel_data, *extra):
        """The card's file names and what the build printed."""
        out = io.StringIO()
        with tempfile.TemporaryDirectory() as tmp:
            tmp = pathlib.Path(tmp)
            fake_wifi_cache(tmp / "wifi")
            with contextlib.redirect_stdout(out):
                self.build(tmp, "--wifi-firmware", str(tmp / "wifi"), *extra,
                           kernel_data=kernel_data)
            volume = fat_image.FatVolume(tmp / "card.img")
            try:
                found = {n for n in ("config/wpa_supplicant.conf",
                                     "firmware/SOURCE")
                         if volume.find(n) is not None}
            finally:
                volume.close()
        return found, out.getvalue()

    def test_the_card_gets_wifi_files_and_no_licence_warning(self):
        found, text = self.built_with(b"kernel", *self.WIFI)
        self.assertEqual(len(found), 2)
        self.assertNotIn("GPL", text)

    def test_remote_off_written(self):
        with tempfile.TemporaryDirectory() as tmp:
            text = self.build(pathlib.Path(tmp), "--remote", "off")
        self.assertIn("remote = off", text)

    def test_prompt_answers_reach_the_card(self):
        old = make_card.should_prompt, make_card.prompt_settings
        orig = make_card.prompt_settings
        try:
            make_card.should_prompt = lambda a: True
            make_card.prompt_settings = lambda a, m, **kw: orig(
                a, m, answers("yes", "pw", "beeb", ""), **kw)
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

    def test_boot_disc(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp = pathlib.Path(tmp)
            fw = tmp / "fw"
            fw.mkdir()
            write_firmware(fw, lambda name: name.encode() * 10)
            kernel = tmp / "kernel8.img"
            kernel.write_bytes(b"KERNEL" * 1000)
            disc = tmp / "game.adf"
            disc.write_bytes(b"\x05" * 2560)
            base = ["--size-mb", "64", "--firmware", str(fw), "--kernel",
                    str(kernel), "--no-mmb", "--no-prompt"]

            def parse(*extra):
                return make_card.parse_args(
                    base + ["--image", str(tmp / "card.img"), *extra])

            make_card.build_image(parse("--boot-disc", str(disc)))
            volume = fat_image.FatVolume(tmp / "card.img")
            try:
                self.assertEqual(volume.read_file("software/discs/GAME.ADF"),
                                 b"\x05" * 2560)
                ini = volume.read_file("config/acorn.ini").decode()
                self.assertIn("drive0 = software/discs/GAME.ADF", ini)
                self.assertIn("autoboot = on", ini)
            finally:
                volume.close()
            for name in ("track.hfe", "track.fsd"):
                track = tmp / name
                track.write_bytes(b"\x07" * 3000)
                make_card.build_image(parse("--drive1", str(track)))
                volume = fat_image.FatVolume(tmp / "card.img")
                try:
                    ini = volume.read_file("config/acorn.ini").decode()
                    self.assertIn("drive1 = software/discs/" + name.upper(),
                                  ini)
                finally:
                    volume.close()
            bad = tmp / "game.uef"
            bad.write_bytes(b"x")
            for extra in (["--boot-disc", str(bad)],
                          ["--boot-disc", str(disc), "--drive0", str(bad)],
                          ["--boot-disc", str(disc), "--config", "x.ini"]):
                with self.assertRaises(make_card.CardError):
                    make_card.build_image(parse(*extra))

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
                self.assertEqual(volume.read_file("roms/OS12.ROM"), b"\x01" * 16384)
                self.assertEqual(volume.read_file("roms/BASIC2.ROM"),
                                 b"\x02" * 16384)
                self.assertEqual(volume.read_file("roms/EXTRA.ROM"), b"\x03" * 100)
                self.assertEqual(volume.read_file("software/discs/GAME.SSD"),
                                 b"\x04" * 2560)
                ini = volume.read_file("config/acorn.ini").decode()
                self.assertIn("drive0 = software/discs/GAME.SSD", ini)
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

    def test_rom_tree_keeps_carrier_images(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp = pathlib.Path(tmp)
            boot = tmp / "boot.rom"
            boot.write_bytes(b"\x01" * 16384)
            (tmp / "tree" / "BBC Shared").mkdir(parents=True)
            for name, size in (("Carrier32.rom", 0x8000),
                               ("Carrier64.rom", 0x10000),
                               ("Carrier128.rom", 0x20000),
                               ("Odd.rom", 0x18000)):
                (tmp / "tree" / "BBC Shared" / name).write_bytes(
                    bytes([size >> 12]) * size)
            found = make_card.tree_roms(tmp / "tree", {"OS12.ROM": boot})
            self.assertEqual(sorted(n for n, _ in found), [
                "roms/BBC Shared/Carrier128.rom",
                "roms/BBC Shared/Carrier32.rom",
                "roms/BBC Shared/Carrier64.rom"])

    def test_rom_tree_unpacks_tube_sets(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp = pathlib.Path(tmp)
            boot = tmp / "boot.rom"
            boot.write_bytes(b"\x01" * 16384)
            folder = tmp / "tree" / "ALL" / "MAME"
            folder.mkdir(parents=True)
            with zipfile.ZipFile(folder / "bbc_tube_z80.zip", "w") as zf:
                zf.writestr("z80_120.rom", b"\x09" * 4096)
                zf.writestr("notes.txt", b"x")
                zf.writestr("odd.rom", b"\x08" * 100)
            with zipfile.ZipFile(folder / "electron.zip", "w") as zf:
                zf.writestr("os.rom", b"\x07" * 16384)
            scratch = tmp / "scratch"
            found = make_card.tree_roms(tmp / "tree", {"OS12.ROM": boot},
                                        scratch)
            self.assertEqual([n for n, _ in found],
                             ["roms/ALL/MAME/bbc_tube_z80/z80_120.rom"])
            self.assertEqual(found[0][1].read_bytes(), b"\x09" * 4096)
            self.assertEqual(
                make_card.tree_roms(tmp / "tree", {"OS12.ROM": boot}), [])

    def test_repository_rom_tree_is_the_default(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp = pathlib.Path(tmp)
            (tmp / "tree" / "Electron").mkdir(parents=True)
            (tmp / "tree" / "Electron" / "Plus 1 v1.0.rom").write_bytes(
                b"\x05" * 16384)
            fw = tmp / "fw"
            write_firmware(fw, lambda name: name.encode())
            kernel = tmp / "kernel8.img"
            kernel.write_bytes(b"k")
            for extra, wanted in (([], True), (["--no-rom-tree"], False)):
                image = tmp / "card.img"
                argv = ["--image", str(image), "--size-mb", "64",
                        "--firmware", str(fw), "--roms", str(tmp),
                        "--kernel", str(kernel)] + extra
                with mock.patch.object(make_card, "ROM_TREE", tmp / "tree"), \
                        contextlib.redirect_stdout(io.StringIO()):
                    make_card.build_image(make_card.parse_args(argv))
                volume = fat_image.FatVolume(image)
                try:
                    found = volume.find("roms/Electron/Plus 1 v1.0.rom")
                    self.assertEqual(found is not None, wanted)
                finally:
                    volume.close()

    def test_card_holds_an_index_of_its_roms(self):
        def sideways(title: str, version: str) -> bytes:
            image = bytearray(16384)
            image[0] = image[3] = 0x4C
            image[6] = 0xC2
            image[8] = 3
            text = title.encode() + b"\0" + version.encode() + b"\0"
            image[9:9 + len(text)] = text
            end = 9 + len(text)
            image[7] = end - 1
            image[end:end + 8] = b"(C)Acorn"
            return bytes(image)

        with tempfile.TemporaryDirectory() as tmp:
            tmp = pathlib.Path(tmp)
            (tmp / "tree" / "Electron").mkdir(parents=True)
            (tmp / "tree" / "Electron" / "Tool.rom").write_bytes(
                sideways("Tool", "1.00"))
            (tmp / "tree" / "Electron" / "Junk.rom").write_bytes(
                b"\x05" * 16384)
            fw = tmp / "fw"
            write_firmware(fw, lambda name: name.encode())
            kernel = tmp / "kernel8.img"
            kernel.write_bytes(b"k")
            image = tmp / "card.img"
            argv = ["--image", str(image), "--size-mb", "64",
                    "--firmware", str(fw), "--roms", str(tmp),
                    "--kernel", str(kernel), "--no-mmb"]
            with mock.patch.object(make_card, "ROM_TREE", tmp / "tree"), \
                    contextlib.redirect_stdout(io.StringIO()):
                make_card.build_image(make_card.parse_args(argv))
            volume = fat_image.FatVolume(image)
            try:
                text = volume.read_file("roms/INDEX.TXT").decode()
            finally:
                volume.close()
            lines = text.splitlines()
            self.assertEqual(lines[0], "ACORN ROM INDEX 2")
            self.assertEqual(len(lines), 2)
            fields = lines[1].split("\t")
            self.assertEqual(fields[0], "roms/Electron/Tool.rom")
            self.assertEqual(fields[1:3], ["16384", "3"])
            self.assertEqual(fields[6:], ["Tool", "1.00"])

    def test_root_holds_only_boot_files(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp = pathlib.Path(tmp)
            roms = tmp / "roms"
            roms.mkdir()
            (roms / "OS12.ROM").write_bytes(b"\x01" * 16384)
            fw = tmp / "fw"
            write_firmware(fw, lambda name: name.encode())
            kernel = tmp / "kernel8.img"
            kernel.write_bytes(b"k")
            image = tmp / "card.img"
            argv = ["--image", str(image), "--size-mb", "64",
                    "--firmware", str(fw), "--roms", str(roms),
                    "--kernel", str(kernel), "--no-mmb"]
            with contextlib.redirect_stdout(io.StringIO()):
                make_card.build_image(make_card.parse_args(argv))
            volume = fat_image.FatVolume(image)
            try:
                self.assertIsNone(volume.find("OS12.ROM"))
                self.assertIsNotNone(volume.find("roms/OS12.ROM"))
                text = volume.read_file("README.txt").decode()
                for folder in ("roms/", "software/", "discs/", "tapes/"):
                    self.assertIn(folder, text)
                self.assertIsNotNone(volume.find("software/discs/README.TXT"))
                self.assertIsNotNone(volume.find("software/tapes/README.TXT"))
            finally:
                volume.close()

    def test_repository_mmb_is_the_default(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp = pathlib.Path(tmp)
            mmb = tmp / "BEEB.MMB"
            mmb.write_bytes(b"\0" * 4096)
            fw = tmp / "fw"
            write_firmware(fw, lambda name: name.encode())
            kernel = tmp / "kernel8.img"
            kernel.write_bytes(b"k")
            for extra, wanted in (([], True), (["--no-mmb"], False)):
                image = tmp / "card.img"
                argv = ["--image", str(image), "--size-mb", "64",
                        "--firmware", str(fw), "--roms", str(tmp),
                        "--kernel", str(kernel), "--no-prompt"] + extra
                with mock.patch.object(make_card, "MMB_DEFAULT", mmb), \
                        contextlib.redirect_stdout(io.StringIO()):
                    make_card.build_image(make_card.parse_args(argv))
                volume = fat_image.FatVolume(image)
                try:
                    found = volume.find("software/mmc/BEEB.MMB")
                    self.assertEqual(found is not None, wanted)
                finally:
                    volume.close()

    def test_pi_clock_reaches_the_card(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp = pathlib.Path(tmp)
            fw = tmp / "fw"
            write_firmware(fw, lambda name: name.encode())
            kernel = tmp / "k.img"
            kernel.write_bytes(b"k")
            image = tmp / "card.img"
            err = io.StringIO()
            with contextlib.redirect_stderr(err):
                make_card.build_image(make_card.parse_args([
                    "--image", str(image), "--size-mb", "64",
                    "--firmware", str(fw), "--roms", str(tmp),
                    "--kernel-pi4", str(kernel), "--pi-clock", "high",
                    "--pi-clock-risk-accepted", "--no-prompt"]))
            self.assertIn("needs a fan", err.getvalue())
            volume = fat_image.FatVolume(image)
            try:
                config = volume.read_file("config.txt").decode()
            finally:
                volume.close()
            self.assertEqual(
                config, make_card.config_txt(["pi4"], "high"))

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
                self.assertIn(b"socmaxtemp=78", volume.read_file("cmdline.txt"))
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

    def test_pi_clock_golden_files(self):
        golden = pathlib.Path(__file__).parent / "golden"
        for step in make_card.PI_CLOCK_STEPS:
            with self.subTest(step=step):
                want = (golden / f"config_{step}.txt").read_text()
                self.assertEqual(
                    make_card.config_txt(list(make_card.KERNELS), step), want)

    def test_pi_clock_standard_is_unchanged(self):
        self.assertNotIn("Pi clock", make_card.config_txt(
            list(make_card.KERNELS), "standard"))
        self.assertEqual(make_card.config_txt(["pi4"]),
                         make_card.config_txt(["pi4"], "standard"))

    def test_pi_clock_lines_per_board_and_step(self):
        for board, sections in make_card.PI_CLOCK_SECTIONS.items():
            for step in make_card.PI_CLOCK_STEPS[1:]:
                text = make_card.config_txt([board], step)
                for section in sections:
                    want = make_card.pi_clock_lines(section, step)
                    self.assertTrue(want, (section, step))
                    body = text.split(f"[{section}]\n")[1].split("\n\n")[0]
                    for line in want:
                        self.assertIn(line, body.splitlines())

    def test_pi_clock_clamps_to_highest_step(self):
        self.assertEqual(make_card.pi_clock_lines("pi3+", "high"),
                         make_card.pi_clock_lines("pi3+", "medium"))
        self.assertEqual(make_card.pi_clock_lines("pi5", "high"),
                         make_card.pi_clock_lines("pi5", "medium"))
        self.assertEqual(make_card.pi_clock_lines("pi4", "standard"), [])

    def test_pi_clock_never_forces_turbo_or_raises_the_limit(self):
        for sections in make_card.PI_CLOCK.values():
            for lines in sections.values():
                for line in lines:
                    self.assertNotIn("force_turbo", line)
                    self.assertNotIn("temp_limit", line)
                    if line.startswith("over_voltage="):
                        self.assertLessEqual(int(line.split("=")[1]), 6)

    def test_pi_clock_rejects_an_unknown_step(self):
        with self.assertRaises(ValueError):
            make_card.config_txt(["pi4"], "extreme")

    def test_pi400_section_follows_pi4(self):
        text = make_card.config_txt(["pi4"], "mild")
        self.assertLess(text.index("[pi4]"), text.index("[pi400]"))


    def test_case_holds_power_pin_from_boot(self):
        self.assertTrue(make_card.config_txt(["pi4"]).endswith("[all]\n"))
        self.assertTrue(make_card.config_txt(["pi4"], case="fan").endswith("[all]\n"))
        self.assertTrue(make_card.config_txt(["pi4"], case="retroflag")
                        .endswith("[all]\ngpio=4=op,dh\n"))
        self.assertTrue(make_card.config_txt(["pi4"], case="geekworm-xc1")
                        .endswith("[all]\ngpio=17=op,dh\n"))

    def test_boot_hold_matches_firmware(self):
        src = (REPO_ROOT / "src/frontend/bbc_case.c").read_text()
        rows = re.findall(r'\[BBC_CASE_\w+\] = \{"([\w-]+)", \{\w+, \d\}, '
                          r'\{\w+, \d\}, \{(\w+), \d\}', src)
        held = {n: int(p) for n, p in rows if p.isdigit()}
        self.assertEqual(held, case_presets.BOOT_HOLD)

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


class OptionalParts(unittest.TestCase):
    def rom(self):
        data = bytearray(16384)
        data[6], data[7] = 0x82, 0x0E
        data[0x0E:0x12] = b"\0(C)"
        return bytes(data)

    def test_list_parts_prints_and_stops(self):
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            self.assertEqual(make_card.main(["--list-parts"]), 0)
        self.assertIn("mastersd-rom", out.getvalue())
        self.assertIn("SHA-256", out.getvalue())

    def test_nothing_is_made_unless_asked(self):
        with tempfile.TemporaryDirectory() as tmp:
            self.assertEqual(
                make_card.optional_roms(card_args(), pathlib.Path(tmp)), [])

    def test_a_given_file_is_used(self):
        with tempfile.TemporaryDirectory() as tmp:
            source = pathlib.Path(tmp) / "msd.rom"
            source.write_bytes(self.rom())
            args = card_args("--with", "mastersd-rom", "--with-file",
                             f"mastersd-rom={source}")
            with mock.patch.object(make_card.parts, "fetch",
                                   side_effect=AssertionError("fetched")):
                found = make_card.optional_roms(args, pathlib.Path(tmp))
            self.assertEqual([n for n, _ in found],
                             [make_card.MASTERSD_CARD_PATH])
            self.assertEqual(found[0][1].read_bytes(), self.rom())

    def test_a_bad_file_skips_the_part_and_says_so(self):
        with tempfile.TemporaryDirectory() as tmp:
            source = pathlib.Path(tmp) / "msd.rom"
            source.write_bytes(b"short")
            args = card_args("--with", "mastersd-rom", "--with-file",
                             f"mastersd-rom={source}")
            err = io.StringIO()
            with contextlib.redirect_stderr(err):
                found = make_card.optional_roms(args, pathlib.Path(tmp))
            self.assertEqual(found, [])
            self.assertIn("no MasterSD ROM on the card", err.getvalue())

    def test_without_beebasm_it_says_what_to_do(self):
        with tempfile.TemporaryDirectory() as tmp:
            args = card_args("--with", "mastersd-rom")
            err = io.StringIO()
            with mock.patch.object(make_card.parts, "missing_tools",
                                   return_value=["beebasm"]), \
                    contextlib.redirect_stderr(err):
                found = make_card.optional_roms(args, pathlib.Path(tmp))
            self.assertEqual(found, [])
            self.assertIn("beebasm is not installed", err.getvalue())
            self.assertIn("--with-file", err.getvalue())

    def test_with_file_is_checked(self):
        for bad in ("mastersd-rom", "nope=/etc/hostname",
                    "mastersd-rom=/no/such/file"):
            with self.assertRaises(make_card.CardError):
                make_card.check_settings(card_args("--with-file", bad))

    def test_with_file_needs_its_part_and_a_known_part(self):
        for argv in (("--with-file", "mastersd-rom=/etc/hostname"),
                     ("--with-file", "wifi=/etc/hostname")):
            with self.assertRaises(make_card.CardError):
                make_card.check_settings(card_args(*argv))


if __name__ == "__main__":
    unittest.main()
