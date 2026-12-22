#!/usr/bin/env python3
"""Tests for the C17 scenario parser and runner."""

from __future__ import annotations

import json
import pathlib
import subprocess
import sys
import tempfile
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
BINARY = REPO_ROOT / "build" / "bbc-harness"
SCENARIO_ROOT = REPO_ROOT / "test" / "scenarios"


def ensure_binary() -> None:
    if not BINARY.is_file():
        subprocess.run(
            ["make", "-s", "host"],
            cwd=REPO_ROOT,
            check=True,
        )


def run_scenarios(paths: list[pathlib.Path]) -> tuple[
    subprocess.CompletedProcess[str], list[dict[str, object]]
]:
    ensure_binary()
    with tempfile.TemporaryDirectory() as temp:
        jsonl = pathlib.Path(temp) / "results.jsonl"
        command = [
            str(BINARY), "--suite", "scenarios", "--report", str(jsonl)
        ]
        for path in paths:
            command += ["--scenario", str(path)]
        proc = subprocess.run(
            command,
            text=True,
            capture_output=True,
            check=False,
        )
        results = []
        if jsonl.is_file():
            for line in jsonl.read_text(encoding="utf-8").splitlines():
                line = line.strip()
                if line:
                    results.append(json.loads(line))
        return proc, results


def scenario_header(path: pathlib.Path) -> dict[str, str]:
    header: dict[str, str] = {}
    for line in path.read_text(encoding="utf-8").splitlines():
        stripped = line.strip()
        if not stripped or stripped.startswith("#"):
            continue
        if stripped == "steps:":
            break
        if ":" in stripped:
            key, value = stripped.split(":", 1)
            header[key.strip()] = value.strip()
    return header


def write_scenario(directory: pathlib.Path, name: str, steps: str) -> pathlib.Path:
    path = directory / name
    path.write_text(
        "id: synthetic.test_case\n"
        "tags: synthetic, unit\n"
        "model: master128\n"
        "requires: missing_test_asset\n"
        "timeout_fields: 400\n"
        "run_in: both\n"
        "\n"
        "steps:\n"
        f"{steps}",
        encoding="utf-8",
    )
    return path


class ScenarioRunnerTest(unittest.TestCase):
    def test_all_scenario_files_parse_and_missing_assets_not_run(self) -> None:
        files = sorted(SCENARIO_ROOT.rglob("*.scn"))
        self.assertGreaterEqual(
            len(files), 24,
            "expected at least the documented scenario files",
        )

        proc, results = run_scenarios(files)
        self.assertEqual(proc.returncode, 0, proc.stdout + proc.stderr)
        self.assertEqual(len(results), len(files))

        for path, result in zip(files, results):
            header = scenario_header(path)
            self.assertEqual(result["suite"], "scenarios")
            self.assertEqual(result["target"], "host")
            self.assertEqual(result["id"], header["id"])
            self.assertEqual(
                result["status"], "NOT RUN",
                f"{path}: {result.get('detail')}",
            )
            required = [
                item.strip()
                for item in header.get("requires", "").split(",")
                if item.strip()
            ]
            if required:
                self.assertIn("required asset missing", result["detail"])
                for name in required:
                    self.assertIn(name, result["detail"])

    def test_documented_step_vocabulary_parses(self) -> None:
        steps = """\
  reset cold
  reset warm
  reset break
  run_fields 12
  run_until_text "Ready \\"now\\"\\n"
  press RETURN
  release SPACE
  type "PRINT \\"HI\\"\\r"
  mouse_move -12,7
  mouse_button L down
  mouse_button M up
  mouse_button R down
  insert floppy 0 floppy_disc
  replace floppy 1 floppy_disc
  insert hdd 0 hdd_image
  replace hdd 1 hdd_image
  insert tape tape_capture
  eject tape
  capture_tape saved
  replay_tape saved
  serial_rx "ABC\\r\\n"
  serial_line rts asserted
  serial_line cts clear
  serial_line dcd asserted
  serial_line break clear
  printer_ack off
  printer_ack on
  via_pin user cb1 high
  via_pin user cb2 low
  via_pin user ca1 high
  via_pin user ca2 low
  insert cartridge 0 cart_rom
  eject cartridge 1
  cartridge_mode 2 ram
  insert mmc mmc_image
  replace mmc mmc_image
  eject mmc
  expect_text "READY"
  expect_frame region=0,0,640,480 hash=abc123
  expect_mem addr=0x2100 bytes=0x41,0x42
  expect_mem addr=0x2000 ascii="HELLO"
  expect_serial_tx "TX"
  expect_cassette_motor on
  expect_printer "AB"
  expect_printer_strobes 2
  expect_audio hash=deadbeef
  expect_audio rms=0..100 min=-500..0 max=0..500 freq=0..24000
  expect_metric misses=0 underruns=0
  capture frame
  capture audio
  capture trace
  capture state
  asset_hash missing_test_asset
"""
        with tempfile.TemporaryDirectory() as temp:
            path = write_scenario(pathlib.Path(temp), "vocab.scn", steps)
            proc, results = run_scenarios([path])

        self.assertEqual(proc.returncode, 0, proc.stdout + proc.stderr)
        self.assertEqual(len(results), 1)
        self.assertEqual(results[0]["status"], "NOT RUN")
        self.assertIn("required asset missing: missing_test_asset",
                      results[0]["detail"])

    def test_invalid_step_vocabulary_is_an_error(self) -> None:
        bad_steps = [
            "  explode now\n",
            "  reset sideways\n",
            "  run_fields -1\n",
            "  type unquoted\n",
            "  expect_mem addr=0x1000\n",
            "  insert floppy 4 floppy_disc\n",
            "  mouse_move 1;2\n",
            "  via_pin system cb1 high\n",
            "  serial_line cts sideways\n",
        ]
        with tempfile.TemporaryDirectory() as temp:
            directory = pathlib.Path(temp)
            for index, step in enumerate(bad_steps):
                path = write_scenario(directory, f"bad{index}.scn", step)
                proc, results = run_scenarios([path])
                self.assertEqual(proc.returncode, 1, step)
                self.assertEqual(len(results), 1)
                self.assertEqual(results[0]["status"], "ERROR", step)
                self.assertIn("scenario load error", results[0]["detail"])


if __name__ == "__main__":
    sys.exit(unittest.main())
