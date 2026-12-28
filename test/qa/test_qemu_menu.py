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


def timing(busy: float, late: float, resyncs: int, idle: int = 60) -> str:
    return ("live: 250 fields in 5000 ms, busiest %.2f ms, started up to "
            "%.2f ms late, %d resyncs, 0 audio underruns, Pi 3, "
            "ARM 700 MHz, 25 C, idle %d%%\n"
            % (busy, late, resyncs, idle))


class QuietLateTests(unittest.TestCase):
    def test_only_quiet_lines_count(self) -> None:
        log = (timing(0.03, 1.76, 0) + timing(118.25, 98.29, 0) +
               timing(5.0, 99.0, 3) + timing(6.0, 12.5, 0))
        self.assertEqual(qemu_menu.quiet_late(log), [1.76, 12.5])

    def test_saturated_core_is_skipped(self) -> None:
        log = timing(28.0, 85.0, 0, idle=0) + timing(3.0, 2.0, 0, idle=10)
        self.assertEqual(qemu_menu.quiet_late(log), [2.0])

    def test_saturated_core_counts_on_a_quiet_host(self) -> None:
        log = timing(28.0, 85.0, 0, idle=0) + timing(3.0, 2.0, 0, idle=10)
        self.assertEqual(qemu_menu.quiet_late(log, False), [85.0, 2.0])

    def test_no_lines(self) -> None:
        self.assertEqual(qemu_menu.quiet_late("nothing\n"), [])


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
