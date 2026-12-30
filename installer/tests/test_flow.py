import pathlib
import unittest

from acorn_installer import flow
from acorn_installer.devices import Disk
from acorn_installer.settings import Settings

MACHINES = ("modelb", "master128")
CARD = Disk("/dev/sdb", 31_900_000_000, "SD Reader")


def make(**kw) -> flow.Flow:
    base = dict(machine="modelb", password="secret", device="/dev/sdb")
    base.update(kw)
    return flow.Flow(Settings(**base), MACHINES)


class FlowTests(unittest.TestCase):
    def test_valid_settings_allow_every_page(self) -> None:
        f = make()
        for step in (*flow.SETUP, flow.SUMMARY):
            self.assertEqual(f.problem(step), "", step)
        self.assertIsNone(f.first_invalid())

    def test_each_problem_stops_only_its_page(self) -> None:
        f = make(password="far too long a password")
        self.assertIn("password", f.problem("remote").lower())
        for step in ("machine", "network", "contents", "card"):
            self.assertEqual(f.problem(step), "", step)
        self.assertNotEqual(f.problem(flow.SUMMARY), "")
        self.assertEqual(f.first_invalid(), "remote")

    def test_raised_pi_clock_stops_only_its_page_until_ticked(self) -> None:
        f = make(pi_clock="high")
        self.assertNotEqual(f.problem("pi_clock"), "")
        self.assertEqual(f.problem("machine"), "")
        self.assertEqual(f.first_invalid(), "pi_clock")
        self.assertEqual(make(pi_clock="high",
                              pi_clock_risk=True).problem("pi_clock"), "")

    def test_summary_names_a_raised_pi_clock(self) -> None:
        rows = dict(flow.summary(Settings(pi_clock="mild",
                                          pi_clock_risk=True), None))
        self.assertIn("Mild", rows["Pi clock"])
        self.assertNotIn("Pi clock", dict(flow.summary(Settings(), None)))

    def test_machine_must_have_its_roms(self) -> None:
        f = make(machine="electron")
        self.assertNotEqual(f.problem("machine"), "")
        self.assertEqual(f.first_invalid(), "machine")

    def test_wifi_needs_its_three_fields_only_when_wanted(self) -> None:
        self.assertNotEqual(make(wifi=True).problem("network"), "")
        self.assertEqual(make(wifi=True, remote=False).problem("network"), "")
        good = make(wifi=True, ssid="Home", passphrase="longenough", country="GB")
        self.assertEqual(good.problem("network"), "")

    def test_remote_off_ignores_its_fields(self) -> None:
        self.assertEqual(make(remote=False, password="").problem("remote"), "")

    def test_card_needs_a_device_or_an_image(self) -> None:
        self.assertNotEqual(make(device="").problem("card"), "")
        self.assertEqual(make(device="", to_image=True).problem("card"), "")

    def test_positions(self) -> None:
        self.assertEqual(flow.Flow.position("machine"), "Step 1 of 9")
        self.assertEqual(flow.Flow.position(flow.SUMMARY), "Step 9 of 9")
        self.assertEqual(flow.Flow.position(flow.WORKING), "")

    def test_summary_hides_secrets_and_names_the_disk(self) -> None:
        f = make(wifi=True, ssid="Home", passphrase="hunter22hunter", country="GB")
        text = " ".join(f"{a} {b}" for a, b in flow.summary(f.settings, CARD))
        self.assertIn("/dev/sdb, 31.9 GB, SD Reader", text)
        self.assertIn("Wi-Fi Home, country GB", text)
        self.assertNotIn("secret", text)
        self.assertNotIn("hunter22", text)

    def test_summary_describes_the_control_port_without_its_password(self) -> None:
        s = Settings(machine="modelb", to_image=True)
        self.assertEqual(dict(flow.summary(s, None))["Control port"], "off")
        s.control, s.control_password = True, "hunter2hunter2"
        s.control_firmware, s.control_evict = True, 60
        rows = flow.summary(s, None)
        self.assertEqual(
            dict(rows)["Control port"],
            "on, password set, firmware commands allowed, "
            "quiet connections dropped after 60 s")
        self.assertNotIn("hunter2", " ".join(f"{a} {b}" for a, b in rows))

    def test_control_problems_stop_only_the_control_page(self) -> None:
        f = make(control=True, control_password="short")
        self.assertNotEqual(f.problem("control"), "")
        self.assertEqual(f.problem("remote"), "")
        self.assertEqual(f.first_invalid(), "control")
        self.assertEqual(make(control=True, control_password="longenough",
                              control_evict=4).first_invalid(), "control")

    def test_summary_names_the_status_bar(self) -> None:
        s = Settings(machine="modelb", to_image=True)
        self.assertEqual(dict(flow.summary(s, None))["Status bar"], "On")
        s.status_bar = "activity"
        self.assertEqual(dict(flow.summary(s, None))["Status bar"],
                         "Only on activity")

    def test_summary_lists_the_optional_parts(self) -> None:
        s = Settings(machine="modelb", to_image=True,
                     parts=("mastersd-rom",))
        rows = dict(flow.summary(s, None))
        self.assertEqual(rows["Optional parts"], "MasterSD ROM")
        s = Settings(machine="modelb", to_image=True)
        self.assertEqual(dict(flow.summary(s, None))["Optional parts"], "none")

    def test_summary_for_an_image(self) -> None:
        s = Settings(machine="modelb", to_image=True,
                     image=pathlib.Path("/x/card.img"))
        rows = dict(flow.summary(s, None))
        self.assertEqual(rows["Save as"], "/x/card.img")
        self.assertNotIn("Write to", rows)


if __name__ == "__main__":
    unittest.main()
