"""Settings over the control port, against the host test server."""

from __future__ import annotations

import unittest

from hostserver import HostServerCase

import acorn_ctl  # noqa: E402


class ConfigTests(HostServerCase):
    def test_get_set_round_trip(self) -> None:
        c = self.start()
        self.assertEqual(c.config_get("picture"), "4:3")
        c.config_set("picture", "whole")
        self.assertEqual(c.config_get("picture"), "whole")
        c.config_set("fps", "on")
        self.assertEqual(c.config_get("fps"), "on")
        c.config_set("modelb.tube", "65c02")
        self.assertEqual(c.config_get("modelb.tube"), "65c02")
        c.config_set("tape", "tapes/a b.uef")
        self.assertEqual(c.config_get("tape"), "tapes/a b.uef")
        c.config_apply()

    def test_machine_key_keeps_the_rom_slots(self) -> None:
        c = self.start()
        before = {k: v for k, v in c.config_list("modelb.").items()
                  if k.startswith("modelb.slot") and v}
        self.assertTrue(before)
        c.config_set("modelb.tube", "65c02")
        after = {k: v for k, v in c.config_list("modelb.").items()
                 if k.startswith("modelb.slot") and v}
        self.assertEqual(after, before)

    def test_autoboot_for_every_machine_and_for_one(self) -> None:
        c = self.start()
        c.config_set("autoboot", "on")
        self.assertEqual(c.config_get("autoboot"), "on")
        c.config_set("modelb.autoboot", "off")
        self.assertEqual(c.config_get("modelb.autoboot"), "off")
        self.assertEqual(c.config_get("autoboot"), "on")

    def test_key_ghosting_is_off_until_set(self) -> None:
        c = self.start()
        self.assertEqual(c.config_get("key_ghosting"), "off")
        c.config_set("key_ghosting", "on")
        self.assertEqual(c.config_get("key_ghosting"), "on")
        with self.assertRaises(acorn_ctl.CtlError):
            c.config_set("key_ghosting", "maybe")
        self.assertEqual(c.config_get("key_ghosting"), "on")

    def test_absent_key_reads_empty(self) -> None:
        c = self.start()
        self.assertEqual(c.config_get("drive1"), "")

    def test_list(self) -> None:
        c = self.start()
        c.config_set("picture", "stretch")
        listed = c.config_list()
        self.assertEqual(listed["picture"], "stretch")
        self.assertIn("modelb.system_rom", listed)
        self.assertTrue(all("password" not in k for k in listed))
        only = c.config_list("modelb.")
        self.assertTrue(only and all(k.startswith("modelb.") for k in only))

    def test_refused_keys_and_values(self) -> None:
        c = self.start()
        for key in ("control_password", "remote_password", "control",
                    "control_firmware", "control_evict_seconds", "link", "ip",
                    "hostname", "nonsense", "modelb.", ".tube", "nomodel.tube",
                    "../x"):
            with self.assertRaises(acorn_ctl.CtlError, msg=key) as e:
                c.config_set(key, "x")
            self.assertEqual(e.exception.code, 2, key)
            with self.assertRaises(acorn_ctl.CtlError, msg=key):
                c.config_get(key)
        with self.assertRaises(acorn_ctl.CtlError) as e:
            c.config_set("picture", "sideways")
        self.assertEqual(e.exception.code, 2)
        self.assertEqual(c.config_get("picture"), "4:3")
        with self.assertRaises(acorn_ctl.CtlError):
            c.config_set("machine", "zx81")
        self.assertEqual(c.config_get("machine"), "modelb")
        self.assertEqual(c.command("ping"), "ok")

    def test_incompatible_expansions_are_refused_with_the_reason(self) -> None:
        c = self.start()
        c.config_set("electron.plus1", "on")
        c.config_set("electron.cart1", "abr")
        with self.assertRaises(acorn_ctl.CtlError) as e:
            c.config_set("electron.board1", "elksd64")
        self.assertEqual(e.exception.code, 2)
        self.assertIn("uses the expansion edge: remove the Plus 1", str(e.exception))
        self.assertEqual(c.config_get("electron.board1"), "")
        with self.assertRaises(acorn_ctl.CtlError) as e:
            c.config_set("electron.plus1", "off")
        self.assertIn("remove the Retro Hardware ABR first", str(e.exception))
        self.assertEqual(c.config_get("electron.plus1"), "on")

    def test_addons_need_the_ap5(self) -> None:
        c = self.start()
        for key, value in (("bus_jim_ram_mb", "1"), ("bus_music5000", "on"),
                           ("bus_beebsid", "on"), ("tube", "65c02")):
            with self.assertRaises(acorn_ctl.CtlError, msg=key) as e:
                c.config_set("electron." + key, value)
            self.assertEqual(e.exception.code, 2, key)
            self.assertIn("needs the AP5", str(e.exception), key)
        self.assertEqual(c.config_get("electron.bus_jim_ram_mb"), "")
        with self.assertRaises(acorn_ctl.CtlError) as e:
            c.config_set("electron.ap5", "on")
        self.assertIn("needs a cartridge slot", str(e.exception))
        c.config_set("electron.plus1", "on")
        c.config_set("electron.ap5", "on")
        c.config_set("electron.bus_jim_ram_mb", "1")
        with self.assertRaises(acorn_ctl.CtlError) as e:
            c.config_set("electron.ap5", "off")
        self.assertIn("remove the JIM RAM first", str(e.exception))

    def test_needs_login(self) -> None:
        c = self.start("--password", "swordfish1")
        for words in (("config", "get", "picture"),
                      ("config", "set", "picture", "whole"),
                      ("config", "list"), ("config", "apply")):
            with self.assertRaises(acorn_ctl.CtlError) as e:
                c.command(*words)
            self.assertEqual(e.exception.code, 11)


if __name__ == "__main__":
    unittest.main()
