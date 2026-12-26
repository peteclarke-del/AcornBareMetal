"""The hardware performance table, against a stand-in for the board."""

from __future__ import annotations

import itertools
import pathlib
import sys
import unittest
from unittest import mock

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "tools"))
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))

import acorn_ctl  # noqa: E402
import pi_perf  # noqa: E402
from test_pi_cases import FakeBoard  # noqa: E402


class PerfBoard(FakeBoard):
    def __init__(self) -> None:
        super().__init__()
        self.health_values.update(busiest_ms="9.50", late_ms="0.10", temp_c="51")
        self.resets: list[str] = []

    def reset(self, kind: str = "break") -> None:
        self.resets.append(kind)


class PerfTests(unittest.TestCase):
    def test_the_scenarios_offered_need_only_a_machine_and_a_program(self) -> None:
        names = [s.name for s in pi_perf.scenarios()]
        self.assertIn("mode7-idle", names)
        self.assertIn("mode2-graphics", names)
        self.assertNotIn("control-client", names)

    def test_settings_are_read_from_ini_text(self) -> None:
        self.assertEqual(pi_perf.settings_of("host = pi4\npicture = stretch\n"),
                         [("host", "pi4"), ("picture", "stretch")])

    def test_a_table_of_the_five_second_figures(self) -> None:
        board = PerfBoard()
        ticks = itertools.chain([0.0, 0.0, 1.0], itertools.repeat(100.0))
        with mock.patch.object(acorn_ctl.time, "sleep"), \
                mock.patch.object(acorn_ctl.time, "monotonic", lambda: next(ticks)):
            text = pi_perf.run_perf(board, ["mode2-graphics"], "pi4")
        self.assertIn("| scenario |", text)
        self.assertIn("| mode2-graphics | 250 | 9.50 | 0.10 | 0 | 0 | 51 |", text)
        self.assertEqual(board.resets, ["shift"])
        self.assertTrue(all(p.startswith("pitest/") for p in board.puts))


if __name__ == "__main__":
    unittest.main()
