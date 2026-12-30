from __future__ import annotations

import os
import pathlib
import stat
import tempfile
import unittest
from unittest import mock

from acorn_installer.card import make_card
from acorn_installer.settings import (
    CASE_NAMES,
    Settings,
    control_password_file,
    passphrase_file,
    password_file,
    problems,
    to_argv,
)

MACHINES = ["modelb", "master128"]


def good(**over) -> Settings:
    s = Settings(machine="modelb", password="secret", hostname="acorn",
                 to_image=True)
    for key, value in over.items():
        setattr(s, key, value)
    return s


def flag(argv: list[str], name: str) -> str | None:
    return argv[argv.index(name) + 1] if name in argv else None


class Control(unittest.TestCase):
    PW = "controlpass1"

    def on(self, **over) -> Settings:
        over.setdefault("control_password", self.PW)
        return good(control=True, **over)

    def test_off_adds_nothing(self) -> None:
        argv = to_argv(good(control_password=self.PW), None, None,
                       pathlib.Path("c"))
        self.assertFalse([a for a in argv if a.startswith("--control")])

    def test_on_passes_the_file_and_not_the_default_time(self) -> None:
        argv = to_argv(self.on(), None, None, pathlib.Path("/run/c"))
        self.assertEqual(flag(argv, "--control-password-file"), "/run/c")
        self.assertNotIn("--control-firmware", argv)
        self.assertNotIn("--control-evict-seconds", argv)
        self.assertNotIn(self.PW, argv)

    def test_firmware_and_time_reach_make_card(self) -> None:
        with control_password_file(self.on(control_firmware=True,
                                           control_evict=60)) as path:
            argv = to_argv(self.on(control_firmware=True, control_evict=60),
                           None, None, path)
            args = make_card.parse_args(argv)
            make_card.check_settings(args)
            self.assertEqual(args.control_password, self.PW)
        self.assertTrue(args.control_firmware)
        self.assertEqual(args.control_evict_seconds, 60)

    def test_password_file_is_private_and_removed(self) -> None:
        with control_password_file(self.on()) as path:
            self.assertEqual(stat.S_IMODE(path.stat().st_mode), 0o600)
            self.assertEqual(path.read_text(), self.PW)
        self.assertFalse(path.exists())
        with self.assertRaises(RuntimeError):
            with control_password_file(self.on()) as path:
                raise RuntimeError
        self.assertFalse(path.exists())

    def test_no_file_when_off(self) -> None:
        with control_password_file(good(control_password=self.PW)) as path:
            self.assertIsNone(path)

    def test_validation_matches_make_card(self) -> None:
        for pw in ("short", "has space 123", "x" * 33, "controlpass1"):
            bad = "control_password" in problems(self.on(control_password=pw),
                                                 MACHINES)
            with control_password_file(self.on(control_password=pw)) as path:
                try:
                    make_card.check_settings(make_card.parse_args(
                        ["--control-password-file", str(path or "")]
                        if path else []))
                    refused = False
                except make_card.CardError:
                    refused = True
            self.assertEqual(bad, refused, pw)

    def test_time_range(self) -> None:
        for seconds, bad in ((4, True), (5, False), (3600, False),
                             (3601, True)):
            found = problems(self.on(control_evict=seconds), MACHINES)
            self.assertEqual("control_evict" in found, bad, seconds)

    def test_off_ignores_the_fields(self) -> None:
        found = problems(good(control_password="x", control_evict=1), MACHINES)
        self.assertFalse([k for k in found if k.startswith("control")])


class Argv(unittest.TestCase):
    def test_defaults_parse_with_make_card(self) -> None:
        argv = to_argv(good())
        args = make_card.parse_args(argv)
        self.assertTrue(args.no_prompt)
        self.assertEqual(args.machine, "modelb")
        self.assertEqual(args.remote, "on")
        self.assertNotIn("secret", argv)
        self.assertEqual(args.hostname, "acorn")
        self.assertFalse(args.no_build)

    def test_status_bar_is_left_out_when_on(self) -> None:
        argv = to_argv(good())
        self.assertNotIn("--status-bar", argv)
        self.assertIsNone(make_card.parse_args(argv).status_bar)

    def test_status_bar_choices_reach_make_card(self) -> None:
        for choice in ("off", "activity"):
            argv = to_argv(good(status_bar=choice))
            self.assertEqual(flag(argv, "--status-bar"), choice)
            self.assertEqual(make_card.parse_args(argv).status_bar, choice)

    def test_standard_pi_clock_adds_nothing(self) -> None:
        argv = to_argv(good())
        self.assertNotIn("--pi-clock", argv)
        self.assertNotIn("--pi-clock-risk-accepted", argv)
        self.assertNotIn("pi_clock", problems(good(), MACHINES))

    def test_each_step_reaches_make_card_with_the_acceptance(self) -> None:
        for step in ("mild", "medium", "high"):
            s = good(pi_clock=step, pi_clock_risk=True)
            self.assertNotIn("pi_clock", problems(s, MACHINES))
            args = make_card.parse_args(to_argv(s))
            self.assertEqual(args.pi_clock, step)
            self.assertTrue(args.pi_clock_risk_accepted)
            make_card.check_settings(args)

    def test_a_raised_step_needs_the_box_ticked(self) -> None:
        for step in ("mild", "medium", "high"):
            s = good(pi_clock=step)
            self.assertIn("pi_clock", problems(s, MACHINES))
            argv = to_argv(s)
            with self.assertRaises(make_card.CardError):
                make_card.check_settings(make_card.parse_args(argv))

    def test_an_unknown_step_is_a_problem(self) -> None:
        self.assertIn("pi_clock", problems(good(pi_clock="max"), MACHINES))

    def test_pi_clock_names_match_the_card_builder(self) -> None:
        from acorn_installer.settings import PI_CLOCK_NAMES
        self.assertEqual(tuple(PI_CLOCK_NAMES), make_card.PI_CLOCK_STEPS)


    def test_case_reaches_make_card(self) -> None:
        self.assertNotIn("--case", to_argv(good()))
        for name in CASE_NAMES:
            if name == "fan":
                continue
            argv = to_argv(good(case=name))
            self.assertEqual(make_card.parse_args(argv).case,
                             None if name == "none" else name)
            self.assertEqual(problems(good(case=name), MACHINES), {})
        self.assertIn("fan", problems(good(case="fan"), MACHINES))
        self.assertEqual(problems(good(case="fan", fan_pin="14"), MACHINES), {})

    def test_case_names_are_card_presets(self) -> None:
        import case_presets
        self.assertEqual(set(CASE_NAMES), set(case_presets.CARD_PRESETS))

    def test_fan_pin_reaches_make_card(self) -> None:
        self.assertNotIn("--fan-pin", to_argv(good()))
        argv = to_argv(good(fan_pin=" 14 "))
        self.assertEqual(make_card.parse_args(argv).fan_pin, 14)
        self.assertNotIn("fan", problems(good(fan_pin="14"), MACHINES))
        self.assertNotIn("fan", problems(good(fan_pin="18"), MACHINES))
        for bad in ("2", "x", "15"):
            self.assertIn("fan", problems(good(fan_pin=bad), MACHINES))

    def test_remote_password_goes_in_a_file_not_the_arguments(self) -> None:
        s = good()
        with password_file(s) as path:
            argv = to_argv(s, None, path)
            self.assertNotIn("secret", " ".join(argv))
            self.assertEqual(flag(argv, "--remote-password-file"), str(path))
            self.assertEqual(stat.S_IMODE(os.stat(path).st_mode), 0o600)
            args = make_card.parse_args(argv)
            make_card.check_settings(args)
            self.assertEqual(args.remote_password, "secret")
        self.assertFalse(path.exists())

    def test_wifi_passphrase_goes_in_a_file_not_the_arguments(self) -> None:
        s = good(wifi=True, ssid="Home", passphrase="hunter2hunter2",
                 country="gb")
        with passphrase_file(s) as path:
            argv = to_argv(s, path)
            self.assertNotIn("hunter2hunter2", " ".join(argv))
            self.assertEqual(flag(argv, "--wifi-pass-file"), str(path))
            self.assertEqual(stat.S_IMODE(os.stat(path).st_mode), 0o600)
            self.assertEqual(path.read_text(), "hunter2hunter2")
            args = make_card.parse_args(argv)
            make_card.check_settings(args)
            self.assertEqual(args.wifi_pass, "hunter2hunter2")
            self.assertEqual(args.wifi_country, "GB")
        self.assertFalse(path.exists())

    def test_wifi_is_left_out_when_remote_is_off(self) -> None:
        wifi = dict(wifi=True, ssid="Home", passphrase="hunter2hunter2",
                    country="GB")
        for over in ({"remote": False},):
            s = good(**wifi, **over)
            with passphrase_file(s) as path:
                self.assertIsNone(path)
                argv = to_argv(s, path)
            self.assertNotIn("--wifi-ssid", argv)
            self.assertNotIn("--wifi-pass-file", argv)
            make_card.check_settings(make_card.parse_args(argv))
        self.assertEqual(flag(to_argv(good(remote=False)), "--remote"), "off")

    def test_parts_are_asked_for_by_name(self) -> None:
        argv = to_argv(good(parts=("mastersd-rom",)))
        self.assertEqual([argv[i + 1] for i, a in enumerate(argv)
                          if a == "--with"], ["mastersd-rom"])
        make_card.check_settings(make_card.parse_args(argv))
        self.assertNotIn("--with", to_argv(good()))

    def test_remote_off_drops_password_and_hostname(self) -> None:
        argv = to_argv(good(remote=False))
        self.assertNotIn("--remote-password", argv)
        self.assertNotIn("--hostname", argv)

    def test_clock_options(self) -> None:
        self.assertNotIn("--ntp", to_argv(good()))
        argv = to_argv(good(ntp="on", ntp_server=" time.example.org ",
                            timezone="-300"))
        self.assertEqual(flag(argv, "--ntp"), "on")
        self.assertIn("--ntp-server=time.example.org", argv)
        self.assertIn("--timezone=-300", argv)
        make_card.check_settings(make_card.parse_args(argv))
        found = problems(good(ntp_server="a..b", timezone="1h"), MACHINES)
        self.assertIn("time server", found["ntp_server"])
        self.assertIn("time zone", found["timezone"])
        self.assertFalse(problems(good(timezone="uk"), MACHINES))

    def test_contents(self) -> None:
        argv = to_argv(good(rom_tree=pathlib.Path("/r"),
                            mmb=pathlib.Path("/m.MMB"), use_built=True))
        self.assertEqual(flag(argv, "--rom-tree"), "/r")
        self.assertEqual(flag(argv, "--mmb"), "/m.MMB")
        self.assertIn("--no-build", argv)
        self.assertIn("--no-mmb", to_argv(good(use_mmb=False)))
        self.assertNotIn("--mmb", to_argv(good(use_mmb=False)))

    def test_boot_disc(self) -> None:
        self.assertNotIn("--boot-disc", to_argv(good()))
        argv = to_argv(good(boot_disc=pathlib.Path("/g.ssd")))
        self.assertEqual(flag(argv, "--boot-disc"), "/g.ssd")


class Problems(unittest.TestCase):
    def test_good_settings_have_none(self) -> None:
        self.assertEqual(problems(good(), MACHINES), {})

    def test_boot_disc_must_be_an_image(self) -> None:
        import tempfile
        with tempfile.TemporaryDirectory() as tmp:
            disc = pathlib.Path(tmp) / "g.ssd"
            disc.write_bytes(b"x")
            self.assertNotIn("boot_disc",
                             problems(good(boot_disc=disc), MACHINES))
            other = pathlib.Path(tmp) / "g.uef"
            other.write_bytes(b"x")
            self.assertIn("boot_disc",
                          problems(good(boot_disc=other), MACHINES))
        self.assertIn("no such file", problems(
            good(boot_disc=pathlib.Path("/nonexistent/g.ssd")),
            MACHINES)["boot_disc"])

    def test_no_machine(self) -> None:
        self.assertIn("machine", problems(good(machine=None), MACHINES))
        self.assertIn("machine", problems(good(), []))

    def test_messages_are_make_cards(self) -> None:
        found = problems(good(password="way too long", hostname="-x"),
                         MACHINES)
        self.assertIn("1 to 8", found["password"])
        self.assertIn("at most 31", found["hostname"])
        for text in found.values():
            self.assertNotIn("--", text)
        found = problems(good(wifi=True, ssid="Home", passphrase="short",
                              country="GB"), MACHINES)
        self.assertIn("8 to 63", found["wifi"])
        found = problems(good(wifi=True, ssid="Home",
                              passphrase="longenough1", country="G"),
                         MACHINES)
        self.assertIn("two letters", found["wifi"])
        self.assertNotIn("--", found["wifi"])

    def test_built_kernels_must_exist(self) -> None:
        missing = pathlib.Path("/nonexistent/kernel8.img")
        with mock.patch.dict(make_card.KERNEL_BUILT,
                             {b: missing for b in make_card.KERNEL_BUILT}):
            self.assertIn("built", problems(good(use_built=True), MACHINES))
            self.assertNotIn("built", problems(good(), MACHINES))

    def test_wifi_and_password_ignored_when_not_used(self) -> None:
        s = good(remote=False, password="far too long for it", wifi=True)
        self.assertEqual(problems(s, MACHINES), {})

    def test_target_needed(self) -> None:
        self.assertIn("target", problems(good(to_image=False), MACHINES))
        self.assertEqual(
            problems(good(to_image=False, device="/dev/sdb"), MACHINES), {})
        with tempfile.TemporaryDirectory() as tmp:
            found = problems(good(image=pathlib.Path(tmp)), MACHINES)
            self.assertIn("target", found)

    def test_missing_paths(self) -> None:
        found = problems(good(rom_tree=pathlib.Path("/nonexistent/r"),
                              mmb=pathlib.Path("/nonexistent/m.MMB")),
                         MACHINES)
        self.assertIn("rom_tree", found)
        self.assertIn("mmb", found)
        self.assertNotIn("mmb", problems(good(use_mmb=False,
                         mmb=pathlib.Path("/nonexistent/m")), MACHINES))


if __name__ == "__main__":
    unittest.main()
