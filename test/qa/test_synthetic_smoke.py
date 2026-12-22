import pathlib
import subprocess
import tempfile
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
BUILDER = REPO_ROOT / "tools" / "build_synthetic_fixtures.py"
SMOKE_SOURCE = REPO_ROOT / "test" / "smoke" / "synthetic_rom_smoke.c"
QE6502_SOURCE = REPO_ROOT / "src" / "cpu" / "qe6502" / "src" / "qe6502.c"


class SyntheticSmokeTest(unittest.TestCase):
    def test_synthetic_roms_run_on_qe6502(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmpdir = pathlib.Path(tmp)
            fixture_dir = tmpdir / "fixtures"
            binary = tmpdir / "synthetic-smoke"

            subprocess.run(
                [
                    "python3",
                    str(BUILDER),
                    "--output",
                    str(fixture_dir),
                    "--index",
                    str(fixture_dir / "index.json"),
                ],
                cwd=REPO_ROOT,
                check=True,
                stdout=subprocess.DEVNULL,
            )

            subprocess.run(
                [
                    "cc",
                    "-std=c17",
                    "-O2",
                    "-Wall",
                    "-Wextra",
                    "-Wpedantic",
                    "-D_POSIX_C_SOURCE=200809L",
                    "-DQE6502_NO_ABI=1",
                    f"-I{REPO_ROOT / 'src' / 'cpu' / 'qe6502' / 'include'}",
                    str(SMOKE_SOURCE),
                    str(QE6502_SOURCE),
                    "-o",
                    str(binary),
                ],
                cwd=REPO_ROOT,
                check=True,
            )

            result = subprocess.run(
                [str(binary), str(fixture_dir)],
                cwd=REPO_ROOT,
                capture_output=True,
                text=True,
                check=False,
            )
            self.assertEqual(
                result.returncode,
                0,
                msg=f"smoke test failed:\nstdout:\n{result.stdout}\nstderr:\n{result.stderr}",
            )
            self.assertIn("all synthetic smoke checks passed", result.stdout)


if __name__ == "__main__":
    unittest.main()
