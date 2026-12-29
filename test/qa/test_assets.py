#!/usr/bin/env python3
"""Tests for the private asset-index helper."""

from __future__ import annotations

import hashlib
import json
import pathlib
import subprocess
import sys
import tempfile
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
ASSETS_SCRIPT = REPO_ROOT / "tools" / "qa" / "assets.py"


def run_assets(*args: str) -> subprocess.CompletedProcess[str]:
    return subprocess.run(
        [sys.executable, str(ASSETS_SCRIPT), *args],
        text=True,
        capture_output=True,
        check=False,
    )


class AssetIndexTest(unittest.TestCase):
    def setUp(self) -> None:
        self._temp = tempfile.TemporaryDirectory()
        self.addCleanup(self._temp.cleanup)
        self.source = pathlib.Path(self._temp.name)
        self.output = self.source / "index.json"

        self.mos_data = b"MOS private test bytes\x00\xff"
        self.mmfs_data = b"MMFS test ROM"
        self.mmfs_b_data = b"MMFS test ROM for the Model B"
        self.mmb_data = b"BEEB.MMB test card"
        self.ssd_data = b"floppy test image"

        files = {
            "roms/mos320.rom": self.mos_data,
            "roms/mmfs/MMFS/U/MAMMFS.rom": self.mmfs_data,
            "roms/mmfs/MMFS/U/MMFS.rom": self.mmfs_b_data,
            "roms/mmc/BEEB.MMB": self.mmb_data,
            "media/floppy/demo.ssd": self.ssd_data,
            "notes.txt": b"ignored text",
            ".hidden.rom": b"ignored hidden file",
        }
        for rel, data in files.items():
            path = self.source / rel
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)

    def read_index(self) -> dict[str, object]:
        return json.loads(self.output.read_text(encoding="utf-8"))

    def test_scan_aliases_hashes_and_success_exit(self) -> None:
        proc = run_assets(
            "--source", str(self.source),
            "--output", str(self.output),
            "--alias", "master128_system_rom=roms/mos320.rom",
            "--required", "master128_system_rom, mmfs_master_rom, mmfs_rom, "
                          "mmc_beeb_mmb,media_floppy_demo_ssd,"
                          "master128_system_rom",
        )

        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertIn("status: OK", proc.stdout)
        index = self.read_index()

        self.assertEqual(index["schema"], 1)
        expected_hashes = {
            "master128_system_rom": ("roms/mos320.rom", "rom", self.mos_data),
            "mmfs_master_rom": (
                "roms/mmfs/MMFS/U/MAMMFS.rom", "rom", self.mmfs_data
            ),
            "mmfs_rom": (
                "roms/mmfs/MMFS/U/MMFS.rom", "rom", self.mmfs_b_data
            ),
            "mmc_beeb_mmb": ("roms/mmc/BEEB.MMB", "mmc", self.mmb_data),
            "media_floppy_demo_ssd": (
                "media/floppy/demo.ssd", "disc", self.ssd_data
            ),
        }
        self.assertEqual(sorted(index["assets"]), sorted(expected_hashes))
        for name, (rel, kind, data) in expected_hashes.items():
            entry = index["assets"][name]
            self.assertEqual(entry["path"], rel)
            self.assertEqual(entry["kind"], kind)
            self.assertEqual(entry["size"], len(data))
            self.assertEqual(
                entry["sha256"], hashlib.sha256(data).hexdigest()
            )

        self.assertEqual(index["missing_required"], [])
        self.assertEqual(len(index["required"]), 5)
        self.assertNotIn("notes_txt", index["assets"])
        self.assertNotIn("hidden_rom", index["assets"])
        self.assertNotIn("roms_mos320_rom", index["assets"])

    def test_media_pack_names_and_master512_rom(self) -> None:
        files = {
            "media/discs/BBC B/View Printer Driver Generator (1984)(Acornsoft).ssd": b"v",
            "media/discs/BBC B/View Printer Driver Generator (1984)(Acornsoft)[a].ssd": b"w",
            "media/discs/BBC Master/DOS Plus v2.1 Disc 1 Boot (1986)(Acorn).adl": b"d",
            "media/harddiscs/BBC Master/BeebSCSI Quickstart ADFS scsi0.dat": b"s",
            "media/harddiscs/BBC Master/Domesday/BeebVFS1/scsi0.dat": b"y",
            "pitubedirect/Client86_v1_01.rom": b"c",
            "roms/BBC Master/m512_lo_ic31.rom": b"\x01\x02\x03",
            "roms/BBC Master/m512_hi_ic32.rom": b"\xa1\xa2\xa3",
        }
        for rel, data in files.items():
            path = self.source / rel
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
        proc = run_assets("--source", str(self.source),
                          "--output", str(self.output), "--no-required")
        self.assertEqual(proc.returncode, 0, proc.stderr)
        assets = self.read_index()["assets"]
        self.assertEqual(
            assets["view_disc"]["path"],
            "media/discs/BBC B/View Printer Driver Generator (1984)(Acornsoft).ssd")
        self.assertEqual(assets["dosplus_disc1"]["kind"], "disc")
        self.assertEqual(assets["pitubedirect_acorn_80186_1_01_rom"]["path"],
                         "pitubedirect/Client86_v1_01.rom")
        self.assertEqual(assets["beebscsi_boot"]["kind"], "hdd")
        self.assertEqual(
            assets["domesday_volume"]["path"],
            "media/harddiscs/BBC Master/Domesday/BeebVFS1/scsi0.dat")
        rom = self.source / assets["master512_rom"]["path"]
        self.assertEqual(rom.read_bytes(), b"\x01\xa1\x02\xa2\x03\xa3")
        again = run_assets("--source", str(self.source),
                           "--output", str(self.output), "--no-required")
        self.assertEqual(again.returncode, 0, again.stderr)
        self.assertEqual(self.read_index()["assets"]["master512_rom"]["path"],
                         assets["master512_rom"]["path"])

    def test_mismatched_master512_halves_do_not_stop_the_scan(self) -> None:
        rom = self.source / "roms" / "BBC Master"
        rom.mkdir(parents=True)
        (rom / "m512_lo_ic31.rom").write_bytes(b"\x01\x02")
        (rom / "m512_hi_ic32.rom").write_bytes(b"\xa1")
        proc = run_assets("--source", str(self.source),
                          "--output", str(self.output), "--no-required")
        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertNotIn("master512_rom", self.read_index()["assets"])

    def test_unknown_extension_alias_is_indexed(self) -> None:
        extra = self.source / "custom.xyz"
        extra.write_bytes(b"custom data")
        proc = run_assets(
            "--source", str(self.source),
            "--output", str(self.output),
            "--alias", "custom_asset=custom.xyz",
            "--required", "custom_asset",
        )
        self.assertEqual(proc.returncode, 0, proc.stderr)
        entry = self.read_index()["assets"]["custom_asset"]
        self.assertEqual(entry["path"], "custom.xyz")
        self.assertEqual(entry["kind"], "other")

    def test_missing_required_asset_exit_one(self) -> None:
        proc = run_assets(
            "--source", str(self.source),
            "--output", str(self.output),
            "--alias", "master128_system_rom=roms/mos320.rom",
            "--required", "master128_system_rom,missing_private_rom",
        )

        self.assertEqual(proc.returncode, 1, proc.stderr)
        self.assertIn("missing: missing_private_rom", proc.stdout)
        self.assertIn("status: INCOMPLETE", proc.stdout)
        index = self.read_index()
        self.assertEqual(index["missing_required"], ["missing_private_rom"])
        self.assertEqual(
            index["required"],
            ["master128_system_rom", "missing_private_rom"],
        )
        self.assertIn("master128_system_rom", index["assets"])

    def test_default_requirements_missing_report_exit_one(self) -> None:
        manifest = REPO_ROOT / "test" / "manifests" / "required-private-assets.txt"
        expected = []
        for line in manifest.read_text(encoding="utf-8").splitlines():
            line = line.split("#", 1)[0].strip()
            if line:
                expected.extend(line.replace(",", " ").split())

        proc = run_assets(
            "--source", str(self.source),
            "--output", str(self.output),
            "--alias", "master128_system_rom=roms/mos320.rom",
        )
        self.assertEqual(proc.returncode, 1, proc.stderr)
        index = self.read_index()
        self.assertEqual(index["required"], sorted(set(expected)))
        present = {
            "master128_system_rom", "mmfs_rom", "mmfs_master_rom",
            "mmc_beeb_mmb"
        }
        self.assertEqual(
            index["missing_required"],
            sorted(set(expected) - present),
        )
        self.assertIn("status: INCOMPLETE", proc.stdout)

    def test_every_required_asset_has_a_scenario(self) -> None:
        proc = run_assets("--report-unused")
        self.assertEqual(proc.returncode, 0, proc.stdout)
        self.assertIn("status: OK", proc.stdout)

    def test_report_unused_lists_a_name_no_scenario_uses(self) -> None:
        folder = self.source / "scenarios"
        folder.mkdir()
        (folder / "a.scn").write_text("requires: master128_system_rom, mmfs_rom\n")
        proc = run_assets("--report-unused", str(folder),
                          "--required", "mmfs_rom,lonely_rom")
        self.assertEqual(proc.returncode, 1)
        self.assertIn("unused: lonely_rom", proc.stdout)
        self.assertNotIn("unused: mmfs_rom", proc.stdout)

    def test_empty_source_has_no_assets(self) -> None:
        empty = self.source / "empty"
        empty.mkdir()
        output = empty / "index.json"
        proc = run_assets(
            "--source", str(empty),
            "--output", str(output),
            "--no-required",
        )
        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertIn("assets: 0\n", proc.stdout)
        self.assertEqual(json.loads(output.read_text())["assets"], {})

    def test_input_errors_exit_two(self) -> None:
        bad_source = run_assets(
            "--source", str(self.source / "does_not_exist"),
            "--output", str(self.output),
            "--no-required",
        )
        self.assertEqual(bad_source.returncode, 2)
        self.assertIn("error:", bad_source.stderr)

        bad_alias = run_assets(
            "--source", str(self.source),
            "--output", str(self.output),
            "--alias", "bad_name=roms/missing.rom",
            "--no-required",
        )
        self.assertEqual(bad_alias.returncode, 2)
        self.assertIn("alias target not found", bad_alias.stderr)

        bad_names = run_assets(
            "--source", str(self.source),
            "--output", str(self.output),
            "--alias", "NotValid=roms/mos320.rom",
            "--no-required",
        )
        self.assertEqual(bad_names.returncode, 2)
        self.assertIn("invalid logical name", bad_names.stderr)

        traversal = run_assets(
            "--source", str(self.source),
            "--output", str(self.output),
            "--alias", "bad_name=../outside.rom",
            "--no-required",
        )
        self.assertEqual(traversal.returncode, 2)
        self.assertIn("stay inside", traversal.stderr)

        duplicate_logical = run_assets(
            "--source", str(self.source),
            "--output", str(self.output),
            "--alias", "one=roms/mos320.rom",
            "--alias", "one=media/floppy/demo.ssd",
            "--no-required",
        )
        self.assertEqual(duplicate_logical.returncode, 2)
        self.assertIn("maps to two files", duplicate_logical.stderr)

        duplicate_file = run_assets(
            "--source", str(self.source),
            "--output", str(self.output),
            "--alias", "one=roms/mos320.rom",
            "--alias", "two=roms/mos320.rom",
            "--no-required",
        )
        self.assertEqual(duplicate_file.returncode, 2)
        self.assertIn("two logical names", duplicate_file.stderr)

        empty_required = run_assets(
            "--source", str(self.source),
            "--output", str(self.output),
            "--required", " , ",
        )
        self.assertEqual(empty_required.returncode, 2)
        self.assertIn("--required needs", empty_required.stderr)

        bad_output = self.source / "not_a_folder"
        bad_output.write_bytes(b"file")
        write_error = run_assets(
            "--source", str(self.source),
            "--output", str(bad_output / "index.json"),
            "--no-required",
        )
        self.assertEqual(write_error.returncode, 2)
        self.assertIn("error:", write_error.stderr)


if __name__ == "__main__":
    unittest.main()
