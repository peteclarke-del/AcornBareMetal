"""The hardware checks, run against a stand-in for the board."""

from __future__ import annotations

import itertools
import pathlib
import sys
import unittest
from unittest import mock

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "tools"))

import acorn_ctl  # noqa: E402
import make_mmb  # noqa: E402
import pi_cases  # noqa: E402
import pi_suite  # noqa: E402


class FakeBoard:
    """Just enough of the client for the cases."""

    def __init__(self, roms: tuple[str, ...] = ("modelb",)) -> None:
        self.config = {"machine": "modelb", "rom_folder": "roms"}
        for m in pi_cases.MACHINES:
            self.config[f"{m}.system_rom"] = f"{m.upper()}.ROM"
        self.files = {f"roms/{m.upper()}.ROM" for m in roms}
        self.screen = "BBC Computer\n\nBASIC\n\n>"
        self.health_values = {"fields": "250", "resyncs": "0", "underruns": "0"}
        self.applied = 0
        self.puts: list[str] = []
        self.menu_open_state = False

    def config_get(self, key: str) -> str:
        return self.config.get(key, "")

    def config_set(self, key: str, value: str) -> None:
        self.config[key] = value

    def config_apply(self) -> None:
        self.applied += 1

    def ls(self, path: str):
        if path != "roms":
            raise acorn_ctl.CtlError(7, "not found")
        return [(f.split("/")[1], 1, False) for f in self.files]

    def command(self, *words: str) -> str:
        return "ok"

    def put(self, path: str, data: bytes) -> int:
        self.puts.append(path)
        return 0

    def wait_text(self, text: str, timeout_ms: int = 0) -> None:
        if text not in self.screen:
            raise acorn_ctl.CtlError(14, "timeout")

    def wait_idle(self, timeout_ms: int = 0) -> None:
        pass

    def screen_text(self) -> str:
        return self.screen

    def type_text(self, text: str) -> None:
        if text == "PRINT 6*7+100":
            self.screen += "\n142"

    def health(self) -> dict[str, str]:
        return self.health_values

    def menu_open(self) -> None:
        self.menu_open_state = True

    def menu_close(self) -> None:
        self.menu_open_state = False

    def menu_state(self) -> dict[str, object]:
        return {"open": self.menu_open_state,
                "rows": [(0, "m", "Machine", "")] if self.menu_open_state else []}

    def disc_insert(self, drive: int, path: str, read_only: bool = False) -> None:
        self.screen += "\nPITEST (00)\n    HELLO"

    def disc_eject(self, drive: int) -> None:
        pass

    def tape_insert(self, path: str) -> None:
        self.screen += "\nPITEST TAPE"

    def tape_eject(self) -> None:
        pass


def run_of(board: FakeBoard) -> pi_suite.Run:
    return pi_suite.Run(board, [], False)  # type: ignore[arg-type]


class CaseTests(unittest.TestCase):
    def outcome(self, case, board: FakeBoard) -> str:
        return pi_suite.run_cases(run_of(board), [("c", case)])[0].status

    def test_boot_skips_without_a_rom_and_passes_with_one(self) -> None:
        board = FakeBoard(roms=("modelb",))
        self.assertEqual(self.outcome(pi_cases.boot_case("electron"), board), "SKIP")
        self.assertEqual(self.outcome(pi_cases.boot_case("modelb"), board), "PASS")

    def test_boot_fails_without_a_prompt(self) -> None:
        board = FakeBoard()
        board.screen = "BASIC"
        self.assertEqual(self.outcome(pi_cases.boot_case("modelb"), board), "FAIL")

    def test_basic_line(self) -> None:
        self.assertEqual(self.outcome(pi_cases.basic_line, FakeBoard()), "PASS")

    def test_disc_and_tape_use_the_test_folder(self) -> None:
        board = FakeBoard()
        run = run_of(board)
        results = pi_suite.run_cases(run, [("d", pi_cases.disc_cat),
                                           ("t", pi_cases.tape_load)])
        self.assertEqual([r.status for r in results], ["PASS", "PASS"])
        self.assertTrue(all(p.startswith("pitest/") for p in board.puts))
        self.assertEqual(run.clean(), [])

    def test_disc_skips_without_a_bbc(self) -> None:
        board = FakeBoard(roms=("electron",))
        self.assertEqual(self.outcome(pi_cases.disc_cat, board), "SKIP")

    def steady_outcome(self, board: FakeBoard) -> str:
        ticks = itertools.chain([0.0, 0.0, 1.0], itertools.repeat(100.0))
        with mock.patch.object(pi_cases.time, "sleep"), \
                mock.patch.object(pi_cases.time, "monotonic",
                                  lambda: next(ticks)):
            return self.outcome(pi_cases.steady, board)

    def test_steady_flags_a_resync_and_an_underrun(self) -> None:
        board = FakeBoard()
        self.assertEqual(self.steady_outcome(board), "PASS")
        board.health_values["resyncs"] = "1"
        self.assertEqual(self.steady_outcome(board), "FAIL")
        board.health_values.update(resyncs="0", underruns="3")
        self.assertEqual(self.steady_outcome(board), "FAIL")
        board.health_values.update(underruns="0", fields="200")
        self.assertEqual(self.steady_outcome(board), "FAIL")

    def test_menu_case(self) -> None:
        self.assertEqual(self.outcome(pi_cases.menu_open_close, FakeBoard()), "PASS")

    def test_settings_are_put_back(self) -> None:
        board = FakeBoard(roms=("modelb", "electron"))
        run = run_of(board)
        pi_suite.run_cases(run, [("e", pi_cases.boot_case("electron"))])
        self.assertEqual(board.config["machine"], "electron")
        self.assertEqual(run.clean(), [])
        self.assertEqual(board.config["machine"], "modelb")

    def test_synthetic_disc_has_its_title(self) -> None:
        image = make_mmb.dfs_disc("PITEST", [("$.HELLO", 0x1900, 0x1900, b"x")])
        self.assertEqual(make_mmb.dfs_title(image), "PITEST")


if __name__ == "__main__":
    unittest.main()
