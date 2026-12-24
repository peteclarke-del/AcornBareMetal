"""The package clears toolkit paths that point into a Snap."""

from __future__ import annotations

import unittest

from acorn_installer.gtk_environment import scrub_snap_environment


class ScrubTests(unittest.TestCase):
    def test_snap_paths_are_removed_and_others_kept(self) -> None:
        env = {
            "GTK_PATH": "/snap/code/1/usr/lib/gtk",
            "LOCPATH": "/usr/lib/locale",
            "LD_LIBRARY_PATH": "/snap/code/1/lib:/opt/lib",
        }
        scrub_snap_environment(env)
        self.assertNotIn("GTK_PATH", env)
        self.assertEqual(env["LOCPATH"], "/usr/lib/locale")
        self.assertEqual(env["LD_LIBRARY_PATH"], "/opt/lib")


if __name__ == "__main__":
    unittest.main()
