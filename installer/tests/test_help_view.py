import unittest

from tests import gtk_support as gs  # isort: skip

from acorn_installer.help_content import HELP_TOPICS  # noqa: E402
from acorn_installer.help_view import HelpWindow  # noqa: E402


class HelpViewTests(unittest.TestCase):
    def test_every_topic_renders_with_its_text(self) -> None:
        gs.shared_application()
        window = HelpWindow()
        self.addCleanup(window.destroy)
        for topic in HELP_TOPICS:
            window.show_topic(topic)
            labels = [w.get_label() for w in gs.walk(window._article)
                      if hasattr(w, "get_label") and w.get_label()]
            self.assertIn(topic.title, labels, topic.slug)
            self.assertIn(topic.sections[0].paragraphs[0], labels, topic.slug)


if __name__ == "__main__":
    unittest.main()
