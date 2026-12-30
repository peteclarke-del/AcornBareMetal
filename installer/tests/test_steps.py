from __future__ import annotations

import pathlib
import unittest

from tests import gtk_support as gs  # isort: skip

from acorn_installer import parts, steps  # noqa: E402
from acorn_installer.devices import Disk  # noqa: E402
from acorn_installer.settings import Settings  # noqa: E402

CARD = Disk("/dev/sdb", 31_900_000_000, "SD Reader")
SYSTEM = Disk("/dev/sda", 500_000_000_000, "System",
              ("it is not removable, USB or an MMC card",))
MACHINES = ["modelb", "master128"]


class Base(unittest.TestCase):
    def setUp(self) -> None:
        gs.shared_application()
        self.settings = Settings(machine="modelb")
        self.changes = 0

    def changed(self) -> None:
        self.changes += 1


class MachineTests(Base):
    def test_lists_only_the_given_machines_and_selects_current(self) -> None:
        page = steps.MachinePage(self.settings, self.changed, MACHINES)
        self.assertEqual(list(page.radios), MACHINES)
        self.assertTrue(page.radios["modelb"].get_active())

    def test_choosing_changes_the_settings(self) -> None:
        page = steps.MachinePage(self.settings, self.changed, MACHINES)
        page.radios["master128"].set_active(True)
        self.assertEqual(self.settings.machine, "master128")
        self.assertGreater(self.changes, 0)

    def test_status_bar_row_follows_and_sets_the_choice(self) -> None:
        page = steps.MachinePage(self.settings, self.changed, MACHINES)
        self.assertEqual(page.status_row.get_selected(), 1)
        page.status_row.set_selected(2)
        self.assertEqual(self.settings.status_bar, "activity")
        self.settings.status_bar = "off"
        page.sync_from_settings()
        self.assertEqual(page.status_row.get_selected(), 0)
        self.assertEqual(self.settings.status_bar, "off")

    def test_no_machine_shows_why(self) -> None:
        page = steps.MachinePage(Settings(), self.changed, [])
        self.assertEqual(page.radios, {})
        texts = [w.get_subtitle() for w in gs.walk(page)
                 if hasattr(w, "get_subtitle") and w.get_subtitle()]
        self.assertIn(steps.NO_MACHINE, texts)


class RemoteTests(Base):
    def test_password_and_host_only_when_on(self) -> None:
        page = steps.RemotePage(self.settings, self.changed)
        self.assertTrue(page.password_row.get_visible())
        page.remote_row.set_active(False)
        self.assertFalse(self.settings.remote)
        self.assertFalse(page.password_row.get_visible())
        self.assertFalse(page.hostname_row.get_visible())

    def test_typing_updates_settings(self) -> None:
        page = steps.RemotePage(self.settings, self.changed)
        page.password_row.set_text("pw")
        page.hostname_row.set_text("beeb")
        self.assertEqual((self.settings.password, self.settings.hostname),
                         ("pw", "beeb"))


class PiClockTests(Base):
    def test_warning_and_box_show_only_for_a_raised_step(self) -> None:
        page = steps.PiClockPage(self.settings, self.changed)
        self.assertFalse(page.warning_group.get_visible())
        page.step_row.set_selected(2)
        self.assertEqual(self.settings.pi_clock, "medium")
        self.assertTrue(page.warning_group.get_visible())
        self.assertIn("own responsibility", page.warning_label.get_label())
        self.assertFalse(self.settings.pi_clock_risk)

    def test_ticking_the_box_accepts_the_risk(self) -> None:
        page = steps.PiClockPage(self.settings, self.changed)
        page.step_row.set_selected(1)
        page.risk_row.set_active(True)
        self.assertTrue(self.settings.pi_clock_risk)

    def test_changing_the_step_clears_the_acceptance(self) -> None:
        page = steps.PiClockPage(self.settings, self.changed)
        page.step_row.set_selected(1)
        page.risk_row.set_active(True)
        page.step_row.set_selected(3)
        self.assertEqual(self.settings.pi_clock, "high")
        self.assertFalse(self.settings.pi_clock_risk)
        self.assertFalse(page.risk_row.get_active())

    def test_standard_clears_the_acceptance(self) -> None:
        page = steps.PiClockPage(self.settings, self.changed)
        page.step_row.set_selected(3)
        page.risk_row.set_active(True)
        page.step_row.set_selected(0)
        self.assertEqual(self.settings.pi_clock, "standard")
        self.assertFalse(self.settings.pi_clock_risk)
        self.assertFalse(page.risk_row.get_active())


class ControlTests(Base):
    def test_rows_show_only_when_on(self) -> None:
        page = steps.ControlPage(self.settings, self.changed)
        for row in (page.password_row, page.firmware_row, page.evict_row):
            self.assertFalse(row.get_visible())
        page.control_row.set_active(True)
        self.assertTrue(self.settings.control)
        for row in (page.password_row, page.firmware_row, page.evict_row):
            self.assertTrue(row.get_visible())

    def test_widgets_write_the_settings(self) -> None:
        page = steps.ControlPage(self.settings, self.changed)
        page.control_row.set_active(True)
        page.password_row.set_text("longenough")
        page.firmware_row.set_active(True)
        page.evict_row.set_value(90)
        s = self.settings
        self.assertEqual((s.control_password, s.control_firmware, s.control_evict),
                         ("longenough", True, 90))

    def test_widgets_show_the_settings(self) -> None:
        self.settings.control_evict = 120
        page = steps.ControlPage(self.settings, self.changed)
        self.assertEqual(page.evict_row.get_value(), 120)
        self.assertEqual(page.evict_row.get_adjustment().get_lower(), 5)
        self.assertEqual(page.evict_row.get_adjustment().get_upper(), 3600)


class PartsTests(Base):
    ROWS = [
        parts.PartRow("mastersd-rom", "MasterSD ROM", "the SD card",
                      "no licence file", "fetched", ("beebasm",)),
    ]

    def page(self):
        return steps.PartsPage(self.settings, self.changed, self.ROWS)

    def test_nothing_is_on_until_asked_for(self) -> None:
        page = self.page()
        self.assertEqual({n: s.get_active() for n, s in page.switches.items()},
                         {"mastersd-rom": False})
        self.assertEqual(self.settings.parts, ())

    def test_switches_set_the_settings(self) -> None:
        page = self.page()
        page.switches["mastersd-rom"].set_active(True)
        self.assertEqual(self.settings.parts, ("mastersd-rom",))
        self.assertGreater(self.changes, 0)

    def test_licence_source_and_missing_tools_are_shown(self) -> None:
        texts = []
        for widget in gs.walk(self.page()):
            for getter in ("get_title", "get_subtitle", "get_description"):
                if hasattr(widget, getter) and getattr(widget, getter)():
                    texts.append(getattr(widget, getter)())
        joined = "\n".join(texts)
        for want in ("no licence file", "fetched",
                     "Needs beebasm"):
            self.assertIn(want, joined)

    def test_a_missing_tool_does_not_stop_next(self) -> None:
        from acorn_installer import flow
        f = flow.Flow(Settings(machine="modelb", password="secret",
                               device="/dev/sdb", parts=("mastersd-rom",)),
                      ["modelb"])
        self.assertEqual(f.problem("parts"), "")


class NetworkTests(Base):
    def test_wifi_fields_only_when_wifi_chosen(self) -> None:
        page = steps.NetworkPage(self.settings, self.changed)
        self.assertFalse(page.ssid_row.get_visible())
        page.connect_row.set_selected(1)
        self.assertTrue(self.settings.wifi)
        for row in (page.ssid_row, page.passphrase_row, page.country_row):
            self.assertTrue(row.get_visible())

    def test_clock_rows_write_settings(self) -> None:
        page = steps.NetworkPage(self.settings, self.changed)
        page.ntp_row.set_selected(2)
        page.server_row.set_text("10.0.2.2:12345")
        page.zone_row.set_text("uk")
        self.assertEqual((self.settings.ntp, self.settings.ntp_server,
                          self.settings.timezone), ("off", "10.0.2.2:12345", "uk"))

    def test_remote_off_explains_instead_of_offering_wifi(self) -> None:
        self.settings.remote = False
        page = steps.NetworkPage(self.settings, self.changed)
        self.assertFalse(page.connect_row.get_visible())
        self.assertTrue(page.remote_note.get_visible())


class ContentsTests(Base):
    def test_defaults_shown_and_changeable(self) -> None:
        picked = {}
        choosers = steps.Choosers(folder=lambda done: done(pathlib.Path("/r")),
                                  file=lambda done: done(pathlib.Path("/m.mmb")))
        page = steps.ContentsPage(self.settings, self.changed, choosers,
                                  pathlib.Path("/roms"), pathlib.Path("/mmc/B.MMB"))
        self.assertEqual(page.roms_row.get_subtitle(), "/roms")
        page._pick_roms()
        picked["roms"] = self.settings.rom_tree
        page._pick_mmb()
        self.assertEqual(picked["roms"], pathlib.Path("/r"))
        self.assertEqual(self.settings.mmb, pathlib.Path("/m.mmb"))
        page._reset_roms()
        self.assertIsNone(self.settings.rom_tree)
        self.assertEqual(page.roms_row.get_subtitle(), "/roms")

    def test_boot_disc_chosen_and_cleared(self) -> None:
        choosers = steps.Choosers(file=lambda done: done(pathlib.Path("/g.ssd")))
        page = steps.ContentsPage(self.settings, self.changed, choosers,
                                  pathlib.Path("/roms"), pathlib.Path("/m"))
        page._pick_boot()
        self.assertEqual(self.settings.boot_disc, pathlib.Path("/g.ssd"))
        self.assertEqual(page.boot_row.get_subtitle(), "/g.ssd")
        page._clear_boot()
        self.assertIsNone(self.settings.boot_disc)

    def test_mmb_off(self) -> None:
        page = steps.ContentsPage(self.settings, self.changed, steps.Choosers(),
                                  pathlib.Path("/roms"), pathlib.Path("/m"))
        page.mmb_switch.set_active(False)
        self.assertFalse(self.settings.use_mmb)


class CardTests(Base):
    def make(self, disks):
        self.shown = list(disks)
        return steps.CardPage(self.settings, self.changed, lambda: list(self.shown),
                              steps.Choosers(save=lambda d: d(pathlib.Path("/i.img"))))

    def test_only_offered_disks_selectable_refused_listed_with_reason(self) -> None:
        page = self.make([CARD, SYSTEM])
        model = page.target_row.get_model()
        self.assertEqual([model.get_string(i) for i in range(model.get_n_items())],
                         [CARD.label])
        self.assertEqual(self.settings.device, "/dev/sdb")
        self.assertEqual(len(page._refused_rows), 1)
        self.assertIn("not removable", page._refused_rows[0].get_subtitle())

    def test_no_card_leaves_device_empty(self) -> None:
        page = self.make([SYSTEM])
        self.assertEqual(self.settings.device, "")
        self.assertIsNone(page.selected_disk)

    def test_refresh_keeps_the_choice_and_drops_a_vanished_disk(self) -> None:
        other = Disk("/dev/sdd", 15_000_000_000, "Other")
        page = self.make([CARD, other])
        page.target_row.set_selected(1)
        self.assertEqual(self.settings.device, "/dev/sdd")
        page.refresh_disks()
        self.assertEqual(self.settings.device, "/dev/sdd")
        self.shown = [CARD]
        page.refresh_disks()
        self.assertEqual(self.settings.device, "/dev/sdb")

    def test_image_mode_swaps_the_rows(self) -> None:
        page = self.make([CARD])
        page.image_switch.set_active(True)
        self.assertTrue(self.settings.to_image)
        self.assertFalse(page.target_row.get_visible())
        self.assertTrue(page.image_row.get_visible())
        page._pick_image()
        self.assertEqual(self.settings.image, pathlib.Path("/i.img"))


if __name__ == "__main__":
    unittest.main()

