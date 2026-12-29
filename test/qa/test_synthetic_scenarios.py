import json
import pathlib
import subprocess
import sys
import tempfile
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
BUILDER = REPO_ROOT / "tools" / "build_synthetic_fixtures.py"
BINARY = REPO_ROOT / "build" / "bbc-harness"
SCENARIO_ROOT = REPO_ROOT / "test" / "scenarios"

EXPECTED_IDS = {
    "synthetic.memory_paging",
    "cartridge.ram.read_write",
    "serial.rs423.acia_registers",
    "serial.rs423.baud_format",
    "serial.rs423.flow_control",
    "serial.rs423.overrun_irq",
    "storage.cassette.tone_timing",
    "storage.cassette.baud_rates",
    "storage.cassette.uef_tone_timing",
    "storage.cassette.uef_gz_tone_timing",
    "storage.cassette.csw_tone_timing",
    "user_via.registers_timers",
    "user_via.user_port_irq",
    "mouse.amx_synthetic",
    "printer.via.ack_busy",
}


class SyntheticScenariosTest(unittest.TestCase):
    def run_known_gap_variants(self, tempdir, base):
        """Run the paging scenario with a known_gap header, passing and failing."""
        source = (SCENARIO_ROOT / "synthetic" / "memory_paging.scn").read_text(
            encoding="utf-8"
        )
        out = {}
        for name, steps in (
            ("closed", source),
            ("open", source.replace("MEMORY PAGING PASS", "NO SUCH TEXT")),
        ):
            text = source if name == "closed" else steps
            text = text.replace(
                "id: synthetic.memory_paging",
                f"id: synthetic.gap_{name}\nknown_gap: why",
            )
            path = tempdir / f"gap_{name}.scn"
            path.write_text(text, encoding="utf-8")
            report = tempdir / f"gap_{name}.jsonl"
            command = list(base)
            command[command.index("--report") + 1] = str(report)
            command += ["--scenario", str(path)]
            subprocess.run(command, cwd=REPO_ROOT, capture_output=True, check=False)
            out[name] = json.loads(report.read_text(encoding="utf-8").splitlines()[0])
        return out

    def test_synthetic_profile_scenarios_pass(self):
        subprocess.run(["make", "-s", "host"], cwd=REPO_ROOT, check=True)
        with tempfile.TemporaryDirectory() as temp:
            tempdir = pathlib.Path(temp)
            fixtures = tempdir / "fixtures"
            index_path = fixtures / "index.json"
            subprocess.run(
                [
                    sys.executable,
                    str(BUILDER),
                    "--output",
                    str(fixtures),
                    "--index",
                    str(index_path),
                ],
                cwd=REPO_ROOT,
                check=True,
                stdout=subprocess.DEVNULL,
            )
            index = json.loads(index_path.read_text(encoding="utf-8"))
            asset_lines = []
            for name, entry in sorted(index["assets"].items()):
                path = (fixtures / entry["path"]).resolve()
                fields = [str(path)]
                if "size" in entry:
                    fields.append(f"size={entry['size']}")
                if "sha256" in entry:
                    fields.append(f"sha256={entry['sha256']}")
                asset_lines.append(f"{name}=" + "\t".join(fields) + "\n")
            assets_file = tempdir / "assets.txt"
            assets_file.write_text("".join(asset_lines), encoding="utf-8")

            scenarios = []
            for path in sorted(SCENARIO_ROOT.rglob("*.scn")):
                text = path.read_text(encoding="utf-8")
                profile = next(
                    (line.split(":", 1)[1].strip()
                     for line in text.splitlines()
                     if line.strip().startswith("profile:")),
                    "",
                )
                if "language=" in profile:
                    scenarios.append(path)
            self.assertGreaterEqual(len(scenarios), len(EXPECTED_IDS))

            results_path = tempdir / "results.jsonl"
            command = [
                str(BINARY),
                "--suite",
                "scenarios",
                "--report",
                str(results_path),
                "--assets",
                str(assets_file),
            ]
            for path in scenarios:
                command += ["--scenario", str(path)]
            proc = subprocess.run(
                command,
                cwd=REPO_ROOT,
                capture_output=True,
                text=True,
                check=False,
            )
            self.assertEqual(
                proc.returncode,
                0,
                proc.stdout + proc.stderr,
            )
            results = [
                json.loads(line)
                for line in results_path.read_text(encoding="utf-8").splitlines()
                if line.strip()
            ]
            gap = self.run_known_gap_variants(tempdir, command[:7])
        self.assertEqual(gap["closed"]["status"], "FAIL")
        self.assertIn("known gap closed", gap["closed"]["detail"])
        self.assertEqual(gap["open"]["status"], "NOT RUN")
        self.assertIn("known gap: why", gap["open"]["detail"])
        # Scenarios on a private system ROM are not run without it.
        by_id = {
            result["id"]: result
            for result in results
            if result["status"] != "NOT RUN"
        }
        self.assertEqual(set(by_id), EXPECTED_IDS)
        for scenario_id in sorted(EXPECTED_IDS):
            self.assertEqual(
                by_id[scenario_id]["status"],
                "PASS",
                f"{scenario_id}: {by_id[scenario_id].get('detail')}",
            )


if __name__ == "__main__":
    unittest.main()
