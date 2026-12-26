#!/usr/bin/env python3
"""Tests for the serial log checks in tools/qa/qemu_menu.py."""

from __future__ import annotations

import pathlib
import sys
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "tools" / "qa"))

import qemu_menu  # noqa: E402


def line(idle: tuple[int, int, int], wakes: tuple[int, int, int]) -> str:
    return ("live: 250 fields in 5000 ms, cores idle %d/%d/%d%%, "
            "wakes %d/%d/%d\n" % (idle + wakes))


class CoreIdleTests(unittest.TestCase):
    def test_sleeping_cores_pass(self) -> None:
        log = line((99, 99, 99), (0, 0, 0)) + line((98, 97, 99), (0, 1, 0))
        self.assertEqual(qemu_menu.check_core_idle(log), [])

    def test_capped_share_fails_even_without_wakes(self) -> None:
        problems = qemu_menu.check_core_idle(line((50, 99, 99), (0, 0, 0)))
        self.assertEqual(len(problems), 1)
        self.assertIn("core 1", problems[0])

    def test_wakes_in_every_window_fail(self) -> None:
        problems = qemu_menu.check_core_idle(line((99, 99, 99), (0, 0, 4)))
        self.assertEqual(len(problems), 1)
        self.assertIn("core 3", problems[0])

    def test_missing_line_fails(self) -> None:
        self.assertEqual(len(qemu_menu.check_core_idle("nothing\n")), 1)


if __name__ == "__main__":
    unittest.main()
