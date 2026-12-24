import os
import unittest
from unittest import mock

from tests import gtk_support as gs  # isort: skip

from acorn_installer import __main__ as entry  # noqa: E402
from acorn_installer.card import make_card  # noqa: E402


class MainTests(unittest.TestCase):
    def test_starts_in_the_repository_folder(self) -> None:
        here = os.getcwd()
        self.addCleanup(os.chdir, here)
        os.chdir("/")
        with mock.patch.object(gs.InstallerApplication, "run", return_value=0):
            self.assertEqual(entry.main(), 0)
        self.assertEqual(os.getcwd(), str(make_card.ROOT))


if __name__ == "__main__":
    unittest.main()
