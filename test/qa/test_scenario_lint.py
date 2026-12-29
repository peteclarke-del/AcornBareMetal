#!/usr/bin/env python3
"""Tests for the scenario wait lint."""

from __future__ import annotations

import pathlib
import sys
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "tools" / "qa"))

import scenario_lint  # noqa: E402


def steps(body: str) -> str:
    return "id: x\nsteps:\n" + body


class ScenarioLintTest(unittest.TestCase):
    def test_wait_on_typed_text_is_flagged(self) -> None:
        text = steps(
            '  type "PRINT \\"OK\\""\n'
            "  press RETURN\n"
            '  run_until_text "OK"\n'
        )
        self.assertEqual(
            [(5, "OK", 'PRINT "OK"')], scenario_lint.lint_text(text)
        )

    def test_expect_text_is_flagged_too(self) -> None:
        text = steps('  type "A1"\n  expect_text "A1"\n')
        self.assertEqual(1, len(scenario_lint.lint_text(text)))

    def test_text_only_the_machine_prints_passes(self) -> None:
        text = steps(
            '  type "PRINT \\"A\\";\\"B\\""\n'
            '  run_until_text "AB"\n'
            '  type "PRINT 6*7"\n'
            '  run_until_text "42"\n'
        )
        self.assertEqual([], scenario_lint.lint_text(text))

    def test_cold_reset_clears_the_typed_lines(self) -> None:
        text = steps(
            '  type "10 PRINT \\"HI\\""\n'
            "  reset cold\n"
            '  run_until_text "HI"\n'
        )
        self.assertEqual([], scenario_lint.lint_text(text))

    def test_break_keeps_the_typed_lines(self) -> None:
        text = steps(
            '  type "HI"\n  reset break\n  run_until_text "HI"\n'
        )
        self.assertEqual(1, len(scenario_lint.lint_text(text)))

    def test_clear_screen_drops_earlier_lines(self) -> None:
        text = steps(
            '  type "PRINT \\"HI\\""\n'
            '  type "MODE 7\\r"\n'
            '  run_until_text "HI"\n'
        )
        self.assertEqual([], scenario_lint.lint_text(text))

    def test_clear_waits_for_the_return_that_runs_it(self) -> None:
        text = steps(
            '  type "PRINT \\"HI\\""\n'
            '  type "MODE 7"\n'
            '  run_until_text "HI"\n'
        )
        self.assertEqual(1, len(scenario_lint.lint_text(text)))

    def test_clear_runs_at_return(self) -> None:
        text = steps(
            '  type "PRINT \\"HI\\""\n'
            '  type "MODE 7"\n'
            "  press RETURN\n"
            '  run_until_text "HI"\n'
        )
        self.assertEqual([], scenario_lint.lint_text(text))

    def test_allow_comment_covers_the_next_step_only(self) -> None:
        text = steps(
            '  type "HI"\n'
            "  # lint: allow echo\n"
            '  run_until_text "HI"\n'
            '  run_until_text "HI"\n'
        )
        self.assertEqual([6], [p[0] for p in scenario_lint.lint_text(text)])

    def test_header_lines_are_not_steps(self) -> None:
        text = 'type: "A"\nsteps:\n  run_until_text "A"\n'
        self.assertEqual([], scenario_lint.lint_text(text))

    def test_scenario_tree_has_no_void_waits(self) -> None:
        paths = sorted(scenario_lint.SCENARIO_ROOT.rglob("*.scn"))
        self.assertGreater(len(paths), 100)
        self.assertEqual([], scenario_lint.lint_files(paths))


if __name__ == "__main__":
    sys.exit(unittest.main())
