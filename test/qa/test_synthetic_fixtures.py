#!/usr/bin/env python3
"""Tests for the synthetic fixture builder and generated assets."""

from __future__ import annotations

import hashlib
import json
import pathlib
import subprocess
import sys
import tempfile
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
BUILDER = REPO_ROOT / "tools" / "build_synthetic_fixtures.py"
SCENARIO_ROOT = REPO_ROOT / "test" / "scenarios"
MANIFEST = REPO_ROOT / "test" / "manifests" / "synthetic-assets.txt"

EXPECTED_SIZES = {
    "synthetic_memory_paging_rom": (16384, "rom"),
    "synthetic_rs423_rom": (16384, "rom"),
    "synthetic_tape_rom": (16384, "rom"),
    "synthetic_printer_rom": (16384, "rom"),
    "synthetic_elk_contention_os_rom": (16384, "rom"),
    "synthetic_bbc_palette_video_os_rom": (16384, "rom"),
    "synthetic_bbc_mode_video_os_rom": (16384, "rom"),
    "synthetic_bbc_rupture_video_os_rom": (16384, "rom"),
    "synthetic_bbc_start_video_os_rom": (16384, "rom"),
    "synthetic_elk_palette_video_os_rom": (16384, "rom"),
    "synthetic_elk_mode_video_os_rom": (16384, "rom"),
    "synthetic_user_via_rom": (16384, "rom"),
    "synthetic_amx_rom": (16384, "rom"),
    "synthetic_cart_ram_rom": (16384, "rom"),
    "synthetic_cart_ifj_rom": (16384, "rom"),
    "synthetic_elk_ram_rom": (16384, "rom"),
    "synthetic_bank_probe_rom": (16384, "rom"),
    "synthetic_elk_bank_probe_rom": (16384, "rom"),
    "synthetic_aqr_rom": (16384, "rom"),
    "synthetic_overclock_rom": (16384, "rom"),
    "synthetic_elk_overclock_os_rom": (16384, "rom"),
    "synthetic_mastersd_rom": (16384, "rom"),
    "synthetic_elk_aqr_rom": (16384, "rom"),
    "cartridge_help_rom_a": (16384, "rom"),
    "cartridge_help_rom_b": (16384, "rom"),
    "cartridge_help_rom_c": (16384, "rom"),
    "cartridge_help_rom_d": (16384, "rom"),
    "cartridge_pair_32k_rom": (32768, "rom"),
    "cartridge_romfs_rom": (16384, "rom"),
    "cassette_1200hz_capture": (None, "tape"),
    "cassette_bad_crc_capture": (None, "tape"),
    "tape_tone_byte_uef": (None, "tape"),
    "tape_tone_byte_gz_uef": (None, "tape"),
    "tape_tone_byte_csw": (None, "tape"),
    "tape_hello_uef": (None, "tape"),
    "tape_hello_gz_uef": (None, "tape"),
    "tape_hello_300_uef": (None, "tape"),
    "tape_hello_v1_csw": (None, "tape"),
    "tape_hello_v2z_csw": (None, "tape"),
    "tape_hello_300_csw": (None, "tape"),
    "tape_hello_22k_wav": (None, "tape"),
    "tape_hello_44k_wav": (None, "tape"),
    "tape_hello_8bit_wav": (None, "tape"),
    "tape_hello_inverted_wav": (None, "tape"),
    "tape_hello_quiet_wav": (None, "tape"),
    "tape_hello_dc_wav": (None, "tape"),
    "tape_hello_stereo_wav": (None, "tape"),
    "tape_hello_300_wav": (None, "tape"),
    "dfs_blank_80t_disc": (204800, "floppy"),
    "adfs_blank_l_disc": (655360, "floppy"),
    "dfs_blank_80t_hfe": (1025024, "floppy"),
    "protected_style_hfe": (1025024, "floppy"),
    "protected_style_fsd": (209067, "floppy"),
    "scsi_pattern_hdd": (4096, "hdd"),
    "dfs_view_doc_disc": (204800, "floppy"),
    "synthetic_mmb": (8192 + 4 * 204800, "mmc"),
    "synthetic_boot_mmb": (8192 + 4 * 204800, "mmc"),
    "dfs_boot_opt0_80t_disc": (204800, "floppy"),
    "dfs_boot_opt2_80t_disc": (204800, "floppy"),
    "dfs_boot_opt3_80t_disc": (204800, "floppy"),
    "adfs_boot_opt0_l_disc": (655360, "floppy"),
    "adfs_boot_opt3_l_disc": (655360, "floppy"),
}

EXPECTED_TITLES = {
    "synthetic_memory_paging_rom": [("SYNTH PAGING", 0xC2, True)],
    "synthetic_rs423_rom": [("SYNTH RS423", 0xC2, True)],
    "synthetic_tape_rom": [("SYNTH TAPE", 0xC2, True)],
    "synthetic_printer_rom": [("SYNTH PRINT", 0xC2, True)],
    "synthetic_user_via_rom": [("SYNTH UVER", 0xC2, True)],
    "synthetic_amx_rom": [("SYNTH AMX", 0xC2, True)],
    "synthetic_cart_ram_rom": [("SYNTH CRAM", 0xC2, True)],
    "synthetic_cart_ifj_rom": [("SYNTH IFJ", 0x82, False)],
    "synthetic_elk_ram_rom": [("ELK RAM CHECK", 0x82, False)],
    "synthetic_bank_probe_rom": [("BANK PROBE", 0x82, False)],
    "synthetic_elk_bank_probe_rom": [("BANK PROBE", 0x82, False)],
    "synthetic_aqr_rom": [("AQR PROBE", 0x82, False)],
    "synthetic_mastersd_rom": [("MASTERSD", 0x82, False)],
    "synthetic_elk_aqr_rom": [("AQR PROBE", 0x82, False)],
    "cartridge_help_rom_a": [("CART-S0-OK", 0x82, False)],
    "cartridge_help_rom_b": [("CART-S1-OK", 0x82, False)],
    "cartridge_help_rom_c": [("CART-S2-OK", 0x82, False)],
    "cartridge_help_rom_d": [("CART-S3-OK", 0x82, False)],
    "cartridge_pair_32k_rom": [
        ("PAIR LOWER", 0x82, False),
        ("PAIR UPPER", 0x82, False),
    ],
    "cartridge_romfs_rom": [("CART ROMFS", 0x82, False)],
}


def crc_xmodem(data: bytes) -> int:
    """Independent XMODEM CRC-16 for checking the ROMFS blocks."""
    crc = 0
    for value in data:
        crc ^= value << 8
        for _ in range(8):
            if crc & 0x8000:
                crc = ((crc << 1) ^ 0x1021) & 0xFFFF
            else:
                crc = (crc << 1) & 0xFFFF
    return crc


def scenario_requires() -> dict[str, set[str]]:
    requirements: dict[str, set[str]] = {}
    for path in sorted(SCENARIO_ROOT.rglob("*.scn")):
        names: set[str] = set()
        for line in path.read_text(encoding="utf-8").splitlines():
            stripped = line.strip()
            if not stripped or stripped.startswith("#"):
                continue
            if stripped == "steps:":
                break
            if ":" not in stripped:
                continue
            key, value = stripped.split(":", 1)
            if key.strip() == "requires":
                names.update(item.strip() for item in value.split(",")
                             if item.strip())
        requirements[str(path.relative_to(SCENARIO_ROOT))] = names
    return requirements


class SyntheticFixturesTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls._temp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(cls._temp.cleanup)
        cls.output = pathlib.Path(cls._temp.name) / "fixtures"
        cls.index_path = cls.output / "index.json"

        requirements = scenario_requires()
        manifest_names = {
            line.split("#", 1)[0].strip()
            for line in MANIFEST.read_text(encoding="utf-8").splitlines()
            if line.split("#", 1)[0].strip()
        }
        private_names = sorted(
            {
                name
                for names in requirements.values()
                for name in names
                if name not in manifest_names
            }
        )
        cls.private_index = pathlib.Path(cls._temp.name) / "private-index.json"
        cls.private_index.write_text(
            json.dumps({
                "schema": 1,
                "assets": {
                    name: {"path": f"placeholder/{name}", "kind": "rom",
                           "size": 0, "sha256": "0" * 64}
                    for name in private_names
                },
            }),
            encoding="utf-8",
        )
        cls.proc = subprocess.run(
            [
                sys.executable, str(BUILDER),
                "--output", str(cls.output),
                "--index", str(cls.index_path),
                "--validate-scenarios",
                "--scenarios", str(SCENARIO_ROOT),
                "--private-index", str(cls.private_index),
            ],
            text=True,
            capture_output=True,
            check=False,
        )
        cls.index = (
            json.loads(cls.index_path.read_text(encoding="utf-8"))
            if cls.index_path.is_file() else {}
        )

    def test_builder_rebuilds_expected_assets_and_sizes(self) -> None:
        self.assertEqual(self.proc.returncode, 0,
                         self.proc.stdout + self.proc.stderr)
        self.assertEqual(self.index.get("schema"), 1)
        expected_names = set(EXPECTED_SIZES)
        self.assertEqual(set(self.index.get("assets", {})), expected_names)
        self.assertEqual(self.index.get("required"),
                         sorted(expected_names))
        self.assertEqual(self.index.get("missing_required"), [])

        for name, (expected_size, expected_kind) in EXPECTED_SIZES.items():
            entry = self.index["assets"][name]
            path = self.output / entry["path"]
            self.assertTrue(path.is_file(), name)
            data = path.read_bytes()
            self.assertEqual(entry["kind"], expected_kind, name)
            if expected_size is not None:
                self.assertEqual(len(data), expected_size, name)
            self.assertEqual(entry["size"], len(data), name)
            self.assertEqual(entry["sha256"],
                             hashlib.sha256(data).hexdigest(), name)
            if expected_kind == "tape":
                self.assertTrue(path.suffix in (".cass", ".uef", ".csw", ".wav"), name)

    def test_rom_headers_and_mode_blocks(self) -> None:
        for name, expected_halves in EXPECTED_TITLES.items():
            entry = self.index["assets"][name]
            data = (self.output / entry["path"]).read_bytes()
            halves = ([data[:16384], data[16384:]]
                      if name == "cartridge_pair_32k_rom" else [data])
            self.assertEqual(len(halves), len(expected_halves), name)
            for half, (title, rom_type, has_language) in zip(
                    halves, expected_halves):
                label = f"{name}:{title}"
                self.assertEqual(half[:3],
                                 bytes([0x4C, 0x00, 0x81])
                                 if has_language else bytes(3),
                                 label)
                self.assertEqual(half[3:6], bytes([0x4C, 0x00, 0x81]),
                                 label)
                self.assertEqual(half[6], rom_type, label)
                self.assertEqual(half[8], 0x01, label)
                version_end = half[7]
                self.assertEqual(half[version_end], 0, label)
                self.assertEqual(
                    half[version_end - 4:version_end], b"1.00", label)
                self.assertEqual(
                    half[version_end + 1:version_end + 18],
                    b"(C)2026 Synthetic", label)
                title_end = half.index(0, 9)
                self.assertEqual(half[9:title_end].decode("ascii"),
                                 title, label)
                self.assertEqual(half[0x3F00:0x3F20], b"\x00" * 32,
                                 label)

        pair = (self.output / self.index["assets"][
            "cartridge_pair_32k_rom"]["path"]).read_bytes()
        self.assertEqual(pair[16384 + 0x0100], 0x60)  # upper handler RTS

    def test_romfs_blocks_and_crcs(self) -> None:
        self.assertEqual(crc_xmodem(b"123456789"), 0x31C3)
        entry = self.index["assets"]["cartridge_romfs_rom"]
        data = (self.output / entry["path"]).read_bytes()
        self.assertEqual(data[0x8500 - 0x8000], 0x2B)

        expected = [
            (0x8200, b"README", 0x2100, 0x2100,
             b"ROMFS-README-OK", 0x8300),
            (0x8300, b"HELLO", 0x2000, 0x2000,
             b"ROMFS-HELLO-OK", 0x8400),
            (0x8400, b"RUNME", 0x2000, 0x2000,
             bytes.fromhex(
                 "A200BD1020F00620EEFFE8D0F54C0D20")
             + b"ROMFS-RUN-OK\r\x00", 0x8500),
        ]
        for address, name, load, execute, expected_data, next_addr in expected:
            offset = address - 0x8000
            block = data[offset:]
            self.assertEqual(block[0], 0x2A, name)
            cursor = 1
            name_end = block.index(0, cursor)
            self.assertEqual(block[cursor:name_end], name, name)
            cursor = name_end + 1
            self.assertEqual(
                int.from_bytes(block[cursor:cursor + 4], "little"),
                load, name)
            cursor += 4
            self.assertEqual(
                int.from_bytes(block[cursor:cursor + 4], "little"),
                execute, name)
            cursor += 4
            self.assertEqual(
                int.from_bytes(block[cursor:cursor + 2], "little"),
                0, name)
            cursor += 2
            length = int.from_bytes(block[cursor:cursor + 2], "little")
            cursor += 2
            self.assertEqual(block[cursor], 0x80, name)
            cursor += 1
            self.assertEqual(
                int.from_bytes(block[cursor:cursor + 4], "little"),
                next_addr, name)
            cursor += 4
            header_crc = int.from_bytes(block[cursor:cursor + 2], "big")
            cursor += 2
            self.assertEqual(
                header_crc,
                crc_xmodem(data[offset + 1:offset + cursor - 2]), name)
            payload = block[cursor:cursor + length]
            cursor += length
            data_crc = int.from_bytes(block[cursor:cursor + 2], "big")
            self.assertEqual(payload, expected_data, name)
            self.assertEqual(data_crc, crc_xmodem(payload), name)

    def test_cassette_transitions(self) -> None:
        def load_capture(name: str) -> tuple[dict[str, int],
                                            list[tuple[int, int]]]:
            path = self.output / self.index["assets"][name]["path"]
            lines = path.read_text(encoding="ascii").splitlines()
            self.assertEqual(lines[0], "BBC-CASSETTE-CAPTURE 1", name)
            self.assertEqual(lines[1], "clock_hz 16000000", name)
            header = {
                "initial_level": int(lines[2].split()[1]),
                "duration_ticks": int(lines[3].split()[1]),
                "transitions": int(lines[4].split()[1]),
            }
            events = [tuple(map(int, line.split()))
                      for line in lines[5:] if line.strip()]
            self.assertEqual(len(events), header["transitions"], name)
            self.assertTrue(all(events[index][0] < events[index + 1][0]
                                for index in range(len(events) - 1)), name)
            self.assertEqual(events[0][1],
                             header["initial_level"] ^ 1, name)
            self.assertTrue(all(events[index][1] != events[index + 1][1]
                                for index in range(len(events) - 1)), name)
            self.assertLessEqual(events[-1][0],
                                 header["duration_ticks"], name)
            return header, events

        header, events = load_capture("cassette_1200hz_capture")
        self.assertEqual(header["initial_level"], 0)
        self.assertEqual(header["duration_ticks"], 460000)
        self.assertEqual(header["transitions"], 126)
        self.assertEqual(len(events), 126)
        self.assertEqual(events[:2], [(3333, 1), (6667, 0)])
        self.assertEqual(events[-1], (453333, 0))

        header, events = load_capture("cassette_bad_crc_capture")
        self.assertEqual(header["initial_level"], 0)
        self.assertEqual(header["transitions"], 6528)
        self.assertEqual(len(events), 6528)
        self.assertEqual(events[0], (3333, 1))
        self.assertEqual(events[-1], (23200000, 0))
        self.assertEqual(header["duration_ticks"], 23200000 + 10000)

    def test_every_scenario_asset_name_resolves(self) -> None:
        self.assertEqual(self.proc.returncode, 0,
                         self.proc.stdout + self.proc.stderr)
        self.assertIn("scenario validation: OK", self.proc.stdout)
        fixture_names = set(self.index["assets"])
        private_names = set(
            json.loads(self.private_index.read_text(encoding="utf-8"))
            ["assets"]
        )
        for scenario, names in scenario_requires().items():
            for name in names:
                self.assertIn(name, fixture_names | private_names,
                              f"{scenario}: {name}")
        manifest_names = {
            line.split("#", 1)[0].strip()
            for line in MANIFEST.read_text(encoding="utf-8").splitlines()
            if line.split("#", 1)[0].strip()
        }
        self.assertEqual(manifest_names, fixture_names)


if __name__ == "__main__":
    sys.exit(unittest.main())
