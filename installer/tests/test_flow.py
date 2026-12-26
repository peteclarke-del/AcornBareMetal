import pathlib
import unittest

from acorn_installer import flow
from acorn_installer.devices import Disk
from acorn_installer.settings import Settings

MACHINES = ("modelb", "master128")
CARD = Disk("/dev/sdb", 31_900_000_000, "SD Reader")


def make(**kw) -> flow.Flow:
    base = dict(machine="modelb", password="secret", device="/dev/sdb",
                wifi_driver=True)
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

    def test_machine_must_have_its_roms(self) -> None:
        f = make(machine="electron")
        self.assertNotEqual(f.problem("machine"), "")
        self.assertEqual(f.first_invalid(), "machine")

    def test_wifi_needs_its_three_fields_only_when_wanted(self) -> None:
        self.assertNotEqual(make(wifi=True).problem("network"), "")
        self.assertEqual(make(wifi=True, remote=False).problem("network"), "")
        self.assertEqual(make(wifi=True, wifi_driver=False).problem("network"), "")
        good = make(wifi=True, ssid="Home", passphrase="longenough", country="GB")
        self.assertEqual(good.problem("network"), "")

    def test_remote_off_ignores_its_fields(self) -> None:
        self.assertEqual(make(remote=False, password="").problem("remote"), "")

    def test_card_needs_a_device_or_an_image(self) -> None:
        self.assertNotEqual(make(device="").problem("card"), "")
        self.assertEqual(make(device="", to_image=True).problem("card"), "")

    def test_positions(self) -> None:
        self.assertEqual(flow.Flow.position("machine"), "Step 1 of 7")
        self.assertEqual(flow.Flow.position(flow.SUMMARY), "Step 7 of 7")
        self.assertEqual(flow.Flow.position(flow.WORKING), "")

    def test_summary_hides_secrets_and_names_the_disk(self) -> None:
        f = make(wifi=True, ssid="Home", passphrase="hunter22hunter", country="GB")
        text = " ".join(f"{a} {b}" for a, b in flow.summary(f.settings, CARD))
        self.assertIn("/dev/sdb, 31.9 GB, SD Reader", text)
        self.assertIn("Wi-Fi Home, country GB", text)
        self.assertNotIn("secret", text)
        self.assertNotIn("hunter22", text)

    def test_summary_names_the_status_bar(self) -> None:
        s = Settings(machine="modelb", to_image=True)
        self.assertEqual(dict(flow.summary(s, None))["Status bar"], "Off")
        s.status_bar = "activity"
        self.assertEqual(dict(flow.summary(s, None))["Status bar"],
                         "Only on activity")

    def test_summary_lists_the_optional_parts(self) -> None:
        s = Settings(machine="modelb", to_image=True, wifi_driver=True,
                     parts=("mastersd-rom",))
        rows = dict(flow.summary(s, None))
        self.assertEqual(rows["Optional parts"], "Wi-Fi kernel, MasterSD ROM")
        s = Settings(machine="modelb", to_image=True)
        self.assertEqual(dict(flow.summary(s, None))["Optional parts"], "none")

    def test_summary_for_an_image(self) -> None:
        s = Settings(machine="modelb", to_image=True, wifi_driver=False,
                     image=pathlib.Path("/x/card.img"))
        rows = dict(flow.summary(s, None))
        self.assertEqual(rows["Save as"], "/x/card.img")
        self.assertIn("without the Wi-Fi driver", rows["Network"])
        self.assertNotIn("Write to", rows)


if __name__ == "__main__":
    unittest.main()
