from __future__ import annotations

import pathlib
import tempfile
import unittest

from tests import gtk_support as gs  # isort: skip

from acorn_installer import flow  # noqa: E402
from acorn_installer.devices import Disk  # noqa: E402
from acorn_installer.run import Outcome  # noqa: E402
from acorn_installer.window import MainWindow  # noqa: E402

CARD = Disk("/dev/sdb", 31_900_000_000, "SD Reader")
SYSTEM = Disk("/dev/sda", 500_000_000_000, "System",
              ("it is not removable, USB or an MMC card",))
MACHINES = ["modelb", "master128"]


class FakeRun:
    def __init__(self, settings, disk):
        self.settings, self.disk = settings, disk
        self.writing = False
        self.cancelled = False
        FakeRun.last = self

    def execute(self, on_event):
        from acorn_installer import job
        on_event(job.Event("step", "image"))
        on_event(job.Event("fraction", 0.5))
        on_event(job.Event("log", "hello"))
        return Outcome(True, "Card written and verified", self.disk.path
                       if self.disk else "")

    def cancel(self):
        self.cancelled = True
        return True

    def discard(self):
        self.discarded = True


class WindowTests(unittest.TestCase):
    def setUp(self) -> None:
        self.windows = []
        self.disks = [CARD, SYSTEM]
        self.recheck_ok = True
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.saved = pathlib.Path(folder.name) / "settings.json"

    def tearDown(self) -> None:
        for win in self.windows:
            win.destroy()

    def make(self, machines=MACHINES):
        win = MainWindow(application=gs.shared_application(), machines=machines,
                         scan=lambda: list(self.disks),
                         recheck=lambda p: CARD if self.recheck_ok else None,
                         make_run=FakeRun, settings_path=self.saved)
        self.windows.append(win)
        return win

    def go_to_summary(self, win):
        for _ in flow.SETUP:
            win.next()
        self.assertEqual(win.step, flow.SUMMARY)

    def test_starts_on_the_machine_page_with_back_off(self) -> None:
        win = self.make()
        self.assertEqual(win.step, "machine")
        self.assertFalse(win.back_button.get_sensitive())
        self.assertTrue(win.next_button.get_sensitive())
        self.assertEqual(win.nav.get_visible_page_tag(), "machine")
        self.assertIn("Step 1 of 7", win.title.get_subtitle())

    def test_one_topic_per_page(self) -> None:
        win = self.make()
        seen = []
        for _ in flow.SETUP:
            seen.append(win.nav.get_visible_page_tag())
            win.next()
        self.assertEqual(seen, list(flow.SETUP))
        self.assertEqual(win.nav.get_visible_page_tag(), flow.SUMMARY)

    def test_back_returns_and_keeps_answers(self) -> None:
        win = self.make()
        win.next()
        win.pages["remote"].password_row.set_text("abc")
        win.next()
        win.back()
        self.assertEqual(win.step, "remote")
        self.assertEqual(win.pages["remote"].password_row.get_text(), "abc")

    def test_next_is_off_with_the_reason_shown(self) -> None:
        win = self.make()
        win.next()
        page = win.pages["remote"]
        page.password_row.set_text("far too long a password")
        self.assertFalse(win.next_button.get_sensitive())
        self.assertTrue(page.problem_label.get_visible())
        win.next()
        self.assertEqual(win.step, "remote")
        page.password_row.set_text("ok")
        self.assertTrue(win.next_button.get_sensitive())
        self.assertFalse(page.problem_label.get_visible())

    def test_no_machine_blocks_the_first_page(self) -> None:
        win = self.make(machines=[])
        self.assertFalse(win.next_button.get_sensitive())

    def test_card_page_needs_a_card_unless_saving_an_image(self) -> None:
        self.disks = [SYSTEM]
        win = self.make()
        for _ in range(5):
            win.next()
        self.assertEqual(win.step, "card")
        self.assertFalse(win.next_button.get_sensitive())
        win.pages["card"].image_switch.set_active(True)
        self.assertTrue(win.next_button.get_sensitive())

    def test_summary_asks_confirmation_naming_the_disk(self) -> None:
        win = self.make()
        self.go_to_summary(win)
        self.assertEqual(win.next_button.get_label(), "Write card")
        win.next()
        dialog = win.confirm
        self.assertIsNotNone(dialog)
        self.assertEqual(dialog.get_heading(), "Erase /dev/sdb?")
        self.assertIn("31.9 GB", dialog.get_body())
        self.assertIn("SD Reader", dialog.get_body())
        dialog.response("cancel")
        gs.pump()
        self.assertEqual(win.step, flow.SUMMARY)
        self.assertIsNone(win.confirm)

    def test_confirming_runs_and_reaches_done(self) -> None:
        win = self.make()
        self.go_to_summary(win)
        win.next()
        win.confirm.response("write")
        gs.wait_until(lambda: win.step == flow.DONE, "done page")
        self.assertEqual(FakeRun.last.disk.path, "/dev/sdb")
        done = win.pages[flow.DONE]
        self.assertEqual(done.status.get_title(), "Card written and verified")
        self.assertIn("hello", win.pages[flow.WORKING].log_text())
        self.assertEqual(win.next_button.get_label(), "Close")
        win.back()
        self.assertEqual(win.step, "machine")

    def test_disk_gone_before_confirmation_stops_with_a_toast(self) -> None:
        win = self.make()
        self.go_to_summary(win)
        self.recheck_ok = False
        win.next()
        self.assertIsNone(win.confirm)
        self.assertEqual(win.step, "card")

    def test_image_mode_has_no_erase_confirmation(self) -> None:
        win = self.make()
        for _ in range(5):
            win.next()
        win.pages["card"].image_switch.set_active(True)
        win.next()
        self.assertEqual(win.next_button.get_label(), "Save image")
        win.next()
        self.assertIsNone(win.confirm)
        gs.wait_until(lambda: win.step == flow.DONE, "done page")
        self.assertIsNone(FakeRun.last.disk)

    def test_wifi_kernel_is_chosen_on_the_parts_page(self) -> None:
        win = self.make()
        win.next()
        win.next()
        self.assertEqual(win.step, "parts")
        parts = win.pages["parts"]
        network = win.pages["network"]
        self.assertFalse(win.settings.wifi_driver)
        self.assertFalse(network.connect_row.get_visible())
        self.assertTrue(network.driver_note.get_visible())
        parts.switches["wifi"].set_active(True)
        self.assertTrue(win.settings.wifi_driver)
        self.assertTrue(network.connect_row.get_visible())
        self.assertFalse(network.driver_note.get_visible())

    def test_answers_are_remembered_for_the_next_run(self) -> None:
        win = self.make()
        win.next()
        win.pages["remote"].hostname_row.set_text("beeb")
        win.pages["remote"].password_row.set_text("pw")
        self.go_to_summary_from(win)
        win.next()
        win.confirm.response("write")
        gs.wait_until(lambda: win.step == flow.DONE, "done page")
        again = self.make()
        self.assertEqual(again.settings.hostname, "beeb")
        self.assertEqual(again.settings.password, "")
        self.assertEqual(again.pages["remote"].hostname_row.get_text(), "beeb")

    def go_to_summary_from(self, win):
        while win.step != flow.SUMMARY:
            win.next()

    def test_enter_is_next_and_escape_is_back(self) -> None:
        from gi.repository import Gdk
        win = self.make()
        self.assertTrue(win._key(None, Gdk.KEY_Return, 0, 0))
        self.assertEqual(win.step, "remote")
        self.assertTrue(win._key(None, Gdk.KEY_Escape, 0, 0))
        self.assertEqual(win.step, "machine")
        self.assertFalse(win._key(None, Gdk.KEY_Escape, 0, 0))
        win.pages["machine"].radios["master128"].set_active(False)
        win.settings.machine = None
        win._update()
        self.assertFalse(win._key(None, Gdk.KEY_Return, 0, 0))

    def test_escape_in_an_open_drop_down_does_not_go_back(self) -> None:
        from unittest import mock
        from gi.repository import Gdk, Gtk
        win = self.make()
        win.next()
        popover = Gtk.Popover(child=Gtk.Label(label="choice"))
        with mock.patch.object(win, "get_focus",
                               return_value=popover.get_child()):
            self.assertFalse(win._key(None, Gdk.KEY_Escape, 0, 0))
        self.assertEqual(win.step, "remote")

    def test_licence_comes_with_each_part(self) -> None:
        win = self.make()
        texts = [w.get_description() for w in gs.walk(win.pages["parts"])
                 if hasattr(w, "get_description") and w.get_description()]
        self.assertTrue(any("GPLv2" in t for t in texts), texts)
        self.assertTrue(any("licence file" in t for t in texts), texts)

    def test_close_while_building_cancels_and_while_writing_refuses(self) -> None:
        win = self.make()
        win._run = FakeRun(win.settings, CARD)
        self.assertFalse(win._close_requested(win))
        self.assertTrue(win._run.cancelled)
        self.assertTrue(win._run.discarded)
        win._run.writing = True
        self.assertTrue(win._close_requested(win))
        win._run = None


if __name__ == "__main__":
    unittest.main()
