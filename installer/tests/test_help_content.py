import pathlib
import unittest

from acorn_installer.help_content import HELP_TOPICS

IMAGES = pathlib.Path(__file__).resolve().parent.parent / "acorn_installer" / "help_images"


class HelpContentTests(unittest.TestCase):
    def test_slugs_are_unique_and_have_content(self) -> None:
        self.assertEqual(len({t.slug for t in HELP_TOPICS}), len(HELP_TOPICS))
        for topic in HELP_TOPICS:
            self.assertTrue(topic.sections, topic.slug)

    def test_screenshots_exist(self) -> None:
        for topic in HELP_TOPICS:
            self.assertTrue((IMAGES / topic.screenshot).is_file(), topic.slug)

    def test_topics_follow_the_pages(self) -> None:
        text = " ".join(t.title for t in HELP_TOPICS)
        for word in ("Remote display", "ROMs and discs", "Writing the card"):
            self.assertIn(word, text)
