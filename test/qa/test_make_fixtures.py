#!/usr/bin/env python3
"""Tests for the top-level make fixtures target."""

from __future__ import annotations

import json
import pathlib
import shutil
import subprocess
import sys
import tempfile
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
MANIFEST = REPO_ROOT / "test" / "manifests" / "synthetic-assets.txt"


def fixture_names() -> set[str]:
    return {
        line.split("#", 1)[0].strip()
        for line in MANIFEST.read_text(encoding="utf-8").splitlines()
        if line.split("#", 1)[0].strip()
    }


class MakeFixturesTargetTest(unittest.TestCase):
    def test_make_fixtures_rebuilds_and_preserves_existing_index(self) -> None:
        fixture_names_expected = fixture_names()
        with tempfile.TemporaryDirectory() as temp_text:
            root = pathlib.Path(temp_text)
            (root / "tools").mkdir()
            (root / "test" / "manifests").mkdir(parents=True)
            shutil.copy2(REPO_ROOT / "Makefile", root / "Makefile")
            shutil.copy2(REPO_ROOT / "tools" / "build_synthetic_fixtures.py",
                         root / "tools" / "build_synthetic_fixtures.py")
            shutil.copy2(REPO_ROOT / "tools" / "make_mmb.py",
                         root / "tools" / "make_mmb.py")
            shutil.copy2(REPO_ROOT / "tools" / "make_tapes.py",
                         root / "tools" / "make_tapes.py")
            shutil.copy2(
                MANIFEST,
                root / "test" / "manifests" / "synthetic-assets.txt",
            )

            build_dir = root / "build"
            fixture_dir = build_dir / "fixtures"
            stale_fixture = (
                fixture_dir / "roms" / "synthetic_memory_paging_rom.rom"
            )
            stale_fixture.parent.mkdir(parents=True)
            stale_fixture.write_bytes(b"old fixture bytes")

            existing_entry = {
                "path": "roms/existing_private.rom",
                "kind": "rom",
                "size": 1234,
                "sha256": "a" * 64,
            }
            asset_index = build_dir / "asset-index.json"
            asset_index.write_text(
                json.dumps({
                    "schema": 1,
                    "generated_utc": "2026-01-01T00:00:00+00:00",
                    "assets": {
                        "existing_private_rom": existing_entry,
                        "synthetic_rs423_rom": {
                            "path": "old/stale_rs423.rom",
                            "kind": "rom",
                            "size": 1,
                            "sha256": "0" * 64,
                        },
                    },
                    "required": ["existing_private_rom"],
                    "missing_required": [],
                }),
                encoding="utf-8",
            )

            proc = subprocess.run(
                ["make", "-C", str(root), "fixtures"],
                text=True,
                capture_output=True,
                check=False,
            )
            self.assertEqual(proc.returncode, 0, proc.stdout + proc.stderr)
            self.assertIn("asset index:", proc.stdout)

            fixture_index = json.loads(
                (fixture_dir / "index.json").read_text(encoding="utf-8")
            )
            self.assertEqual(set(fixture_index["assets"]),
                             fixture_names_expected)
            self.assertEqual(fixture_index["missing_required"], [])
            for name, entry in fixture_index["assets"].items():
                path = fixture_dir / entry["path"]
                self.assertTrue(path.is_file(), name)
                self.assertEqual(path.stat().st_size, entry["size"], name)
            self.assertNotEqual(stale_fixture.read_bytes(),
                                b"old fixture bytes")

            merged = json.loads(asset_index.read_text(encoding="utf-8"))
            assets = merged["assets"]
            self.assertIn("existing_private_rom", assets)
            self.assertEqual(assets["existing_private_rom"], existing_entry)
            self.assertTrue(fixture_names_expected.issubset(assets))
            for name in fixture_names_expected:
                fixture_entry = fixture_index["assets"][name]
                self.assertEqual(
                    assets[name],
                    {
                        "path": f"build/fixtures/{fixture_entry['path']}",
                        "kind": fixture_entry["kind"],
                        "size": fixture_entry["size"],
                        "sha256": fixture_entry["sha256"],
                    },
                    name,
                )
            self.assertNotEqual(
                assets["synthetic_rs423_rom"]["path"],
                "old/stale_rs423.rom",
            )
            self.assertIn("existing_private_rom", merged["required"])
            self.assertTrue(fixture_names_expected.issubset(
                set(merged["required"])))
            self.assertEqual(merged["missing_required"], [])


if __name__ == "__main__":
    sys.exit(unittest.main())
