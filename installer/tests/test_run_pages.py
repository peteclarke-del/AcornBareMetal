import pathlib
import unittest

from tests import gtk_support as gs  # isort: skip

from acorn_installer import run_pages  # noqa: E402
from acorn_installer.devices import Disk  # noqa: E402
from acorn_installer.run import Outcome  # noqa: E402
from acorn_installer.settings import Settings  # noqa: E402

CARD = Disk("/dev/sdb", 31_900_000_000, "SD Reader")


class NextStepsTests(unittest.TestCase):
    def test_card_with_remote_names_hdmi0_and_the_address(self) -> None:
        text = run_pages.next_steps(Settings(hostname="beeb"),
                                    Outcome(True, "done"))
        for word in ("Eject", "HDMI0", "beeb.local:5900"):
            self.assertIn(word, text)

    def test_card_without_remote_has_no_address(self) -> None:
        text = run_pages.next_steps(Settings(remote=False), Outcome(True, "d"))
        self.assertNotIn("VNC", text)

    def test_image(self) -> None:
        text = run_pages.next_steps(
            Settings(to_image=True),
            Outcome(True, "Image saved", image=pathlib.Path("/x/c.img")))
        self.assertIn("/x/c.img", text)

    def test_failure_gives_the_detail(self) -> None:
        self.assertEqual(
            run_pages.next_steps(Settings(), Outcome(False, "no", "why")), "why")


class PageTests(unittest.TestCase):
    def setUp(self) -> None:
        gs.shared_application()

    def test_summary_names_the_disk_and_hides_the_password(self) -> None:
        page = run_pages.SummaryPage()
        page.show(Settings(machine="modelb", password="topsecret"), CARD)
        texts = " ".join(w.get_subtitle() for w in gs.walk(page)
                         if hasattr(w, "get_subtitle") and w.get_subtitle())
        self.assertIn("/dev/sdb, 31.9 GB, SD Reader", texts)
        self.assertNotIn("topsecret", texts)
        self.assertIn("/dev/sdb will be erased", page.warning_label.get_label())

    def test_working_page_shows_steps_fraction_and_log(self) -> None:
        cancelled = []
        page = run_pages.WorkingPage(lambda: cancelled.append(1))
        page.start()
        page.set_step("kernel pi4")
        self.assertEqual(page.status.get_title(), "Building the Pi 4 kernel")
        page.set_fraction(0.5)
        self.assertEqual(page.progress.get_text(), "50%")
        page.add_log("one")
        page.add_log("two")
        self.assertEqual(page.log_text(), "one\ntwo\n")
        page.cancel_button.emit("clicked")
        self.assertEqual(cancelled, [1])
        page.set_step("write")
        self.assertFalse(page.cancel_button.get_sensitive())
        page.stop()

    def test_done_page_success_and_failure(self) -> None:
        page = run_pages.DonePage()
        page.show(Settings(), Outcome(True, "Card written and verified"), "log")
        self.assertEqual(page.status.get_title(), "Card written and verified")
        self.assertFalse(page.expander.get_expanded())
        page.show(Settings(), Outcome(False, "The card was not written", "bad"), "log")
        self.assertEqual(page.status.get_description(), "bad")
        self.assertTrue(page.expander.get_expanded())


if __name__ == "__main__":
    unittest.main()
