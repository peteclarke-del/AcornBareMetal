#!/usr/bin/env python3
"""Private asset-index helper for the test harness.

Scan a folder of ROM and media images, assign stable logical names, record each
file's size and SHA-256 hash, write an index, and report missing required
logical assets.
"""

from __future__ import annotations

import argparse
import datetime as _dt
import hashlib
import json
import os
import pathlib
import re
import sys

SCHEMA = 1
CHUNK_BYTES = 1024 * 1024
REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
DEFAULT_REQUIREMENTS = (
    REPO_ROOT / "test" / "manifests" / "required-private-assets.txt"
)
LOGICAL_NAME_RE = re.compile(r"^[a-z][a-z0-9_]*$")
SKIP_DIRS = {"__pycache__"}

DIR_KIND = {
    "roms": "rom",
    "rom": "rom",
    "floppy": "disc",
    "floppies": "disc",
    "disc": "disc",
    "discs": "disc",
    "disk": "disc",
    "disks": "disc",
    "tape": "tape",
    "tapes": "tape",
    "cassette": "tape",
    "cassettes": "tape",
    "harddisc": "hdd",
    "harddiscs": "hdd",
    "hdd": "hdd",
    "scsi": "hdd",
    "dosplus": "dosplus",
    "dos_plus": "dosplus",
    "mmc": "mmc",
    "mmb": "mmc",
    "golden": "golden",
    "goldens": "golden",
    "reference": "golden",
}

EXT_KIND = {
    ".rom": "rom",
    ".bin": "rom",
    ".ssd": "disc",
    ".dsd": "disc",
    ".adf": "disc",
    ".adl": "disc",
    ".adm": "disc",
    ".img": "disc",
    ".imd": "disc",
    ".hfe": "disc",
    ".fdi": "disc",
    ".msa": "disc",
    ".dsk": "disc",
    ".sdk": "disc",
    ".uef": "tape",
    ".csw": "tape",
    ".wav": "tape",
    ".tap": "tape",
    ".cas": "tape",
    ".dat": "hdd",
    ".dsc": "hdd",
    ".vfs": "hdd",
    ".vol": "hdd",
    ".mmb": "mmc",
    ".mmc": "mmc",
    ".wav": "golden",
}


class AssetError(Exception):
    """Input, path or asset-index error."""


def classify(rel: pathlib.PurePosixPath) -> str | None:
    """Return the asset kind for a relative path, or None if ignored."""
    suffix_kind = EXT_KIND.get(rel.suffix.lower())
    if suffix_kind is not None and suffix_kind != "golden":
        return suffix_kind
    for part in reversed(rel.parts[:-1]):
        kind = DIR_KIND.get(part.lower())
        if kind is not None:
            return kind
    return suffix_kind


def scan_candidates(source: pathlib.Path,
                    output_path: pathlib.Path) -> list[pathlib.PurePosixPath]:
    """List recognised files below source, sorted by relative path."""
    output_resolved = output_path.resolve()
    found: list[pathlib.PurePosixPath] = []

    def walk_error(exc: OSError) -> None:
        raise AssetError(f"cannot scan source folder {source}: {exc}")

    for root, dirs, files in os.walk(
            source, followlinks=True, onerror=walk_error):
        root_path = pathlib.Path(root)
        kept_dirs = []
        for name in sorted(dirs):
            path = root_path / name
            # Links are not followed, except the source's own folders, so a
            # worktree that links roms/ and media/ to a shared checkout scans.
            if (name.startswith(".") or name in SKIP_DIRS
                    or (path.is_symlink() and root_path != source)):
                continue
            kept_dirs.append(name)
        dirs[:] = kept_dirs

        for name in sorted(files):
            if name.startswith("."):
                continue
            path = root_path / name
            if path.is_symlink() or not path.is_file():
                continue
            rel = pathlib.PurePosixPath(
                path.relative_to(source).as_posix()
            )
            if (rel.suffix.lower() not in EXT_KIND
                    and builtin_alias(rel) is None):
                continue
            if path.resolve() == output_resolved:
                continue
            found.append(rel)

    found.sort(key=lambda item: (item.as_posix().lower(), item.as_posix()))
    return found


def slug_for(rel: pathlib.PurePosixPath, kind: str) -> str:
    """Build a stable lowercase logical name from a relative path."""
    text = re.sub(r"[^a-z0-9]+", "_", rel.as_posix().lower()).strip("_")
    if not text:
        text = "asset"
    if not text[0].isalpha():
        text = f"{kind}_{text}"
    return text


# Standard ROM images, by the last parts of their path (MAME set layout).
BUILTIN_ROMS = {
    ("bbcm", "mos320.ic24"): "master128_system_rom",
    ("bbcb", "os12.rom"): "modelb_mos_rom",
    ("bbcbp", "bpos2.ic71"): "bplus_system_rom",
    ("bbcbp", "ddfs223.rom"): "bplus_dfs_rom",
    ("bbcb", "basic2.rom"): "basic2_rom",
    ("electron", "os_basic.ic2"): "electron_os_basic_rom",
    ("electron_plus3", "adfs.rom"): "electron_adfs_rom",
    ("electron_plus1", "plus1.rom"): "electron_plus1_rom",
    ("bbcb", "dnfs120-201666.rom"): "dnfs120_rom",
    ("saa5050", "saa5050"): "saa5050_font",
}


# Standard images by file name, wherever they sit in the folder.
BUILTIN_BY_NAME = {
    "amx mouse support v3.31 (1985)(elliot).rom": "amx_mouse_rom",
    "view (1982)(acornsoft).rom": "view_rom",
    "amx pagemaker v1.0 (1985)(tecnation).rom": "amx_pagemaker_rom",
    "amx pagemaker support rom v1.2 (1985)(tecnation).rom":
        "amx_pagemaker_support_rom",
    "amx stop press v1.9 (1987)(tecnation).rom": "amx_stop_press_rom",
    "amx stop press support v1.9 (1987)(tecnation).rom":
        "amx_stop_press_support_rom",
    "amx design v1.00 (1987)(stylus).rom": "amx_design_half_rom",
    "amxdesign-1.00.rom": "amx_design_carrier_rom",
    "interword-1.02.rom": "inter_word_carrier_rom",
    "questpaint-1.10.rom": "quest_paint_carrier_rom",
    "wappingeditor-1.30.rom": "wapping_editor_carrier_rom",
    "ted-1.11.rom": "ted_carrier_rom",
    "advancedbasiceditorplus-1.00.rom": "abe_plus_carrier_rom",
    "advancedbasiceditor-1.00.rom": "abe_carrier_rom",
    "spellmaster-1.69.rom": "spellmaster_carrier_rom",
    "instantminioffice2-128k.rom": "mini_office2_carrier_rom",
    "interbase-2.0a.rom": "inter_base_carrier_rom",
    "wordwiseplus-2.04.rom": "wordwise_plus2_carrier_rom",
    "client86_v1_01.rom": "pitubedirect_acorn_80186_1_01_rom",
    "adfs v1.00 (1983)(acorn).rom": "electron_adfs_rom",
    "dfs v2.20 (1986)(acp).rom": "electron_dfs_rom",
}


# Assets that sit under one file name wherever the pack keeps them.
BUILTIN_NAMES = {
    "view printer driver generator (1984)(acornsoft).ssd": "view_disc",
    "dos plus v2.1 disc 1 boot (1986)(acorn).adl": "dosplus_disc1",
    "beebscsi quickstart adfs scsi0.dat": "beebscsi_boot",
}

# The Master 512 client ROM is two 8 KB EPROM images; the Tube loader takes one
# 16 KB image, so the halves are interleaved (low half on even bytes) into
# DERIVED_DIR/master512.rom, which carries the logical name.
M512_LOW = "m512_lo_ic31.rom"
M512_HIGH = "m512_hi_ic32.rom"
DERIVED_DIR = ("build", "derived")
M512_NAME = "master512_rom"


def builtin_alias(rel: pathlib.PurePosixPath) -> str | None:
    """Return the known logical name for a standard asset path, if any."""
    lower = [part.lower() for part in rel.parts]
    if lower and lower[-1] in BUILTIN_NAMES:
        return BUILTIN_NAMES[lower[-1]]
    if tuple(lower[-3:]) == ("domesday", "beebvfs1", "scsi0.dat"):
        return "domesday_volume"
    if tuple(lower[-3:]) == (*DERIVED_DIR, "master512.rom"):
        return M512_NAME
    if len(lower) >= 2 and tuple(lower[-2:]) in BUILTIN_ROMS:
        return BUILTIN_ROMS[tuple(lower[-2:])]
    if lower and lower[-1] in BUILTIN_BY_NAME:
        return BUILTIN_BY_NAME[lower[-1]]
    if lower and lower[-1] == "mastersd.rom":
        return "mastersd_mmfs_rom"
    if lower and lower[-1] == "beeb.mmb":
        return "mmc_beeb_mmb"
    if len(lower) >= 3 and lower[-3:-1] == ["mmfs", "u"]:
        if lower[-1] == "mmfs.rom":
            return "mmfs_rom"
        if lower[-1] == "mammfs.rom":
            return "mmfs_master_rom"
        if lower[-1] == "emmfs.rom":
            return "emmfs_rom"
    return None


def register_alias(logical: str, rel: str,
                   logical_to_path: dict[str, str],
                   path_to_logical: dict[str, str]) -> None:
    if not LOGICAL_NAME_RE.match(logical):
        raise AssetError(
            f"invalid logical name {logical!r}: use lowercase letters, digits "
            "and underscores, starting with a letter"
        )
    old_path = logical_to_path.get(logical)
    if old_path is not None and old_path != rel:
        raise AssetError(
            f"logical name {logical!r} maps to two files: "
            f"{old_path!r} and {rel!r}"
        )
    old_logical = path_to_logical.get(rel)
    if old_logical is not None and old_logical != logical:
        raise AssetError(
            f"file {rel!r} has two logical names: "
            f"{old_logical!r} and {logical!r}"
        )
    logical_to_path[logical] = rel
    path_to_logical[rel] = logical


def add_explicit_alias(value: str, source: pathlib.Path,
                       logical_to_path: dict[str, str],
                       path_to_logical: dict[str, str],
                       explicit_names: set[str]) -> None:
    if "=" not in value:
        raise AssetError(
            f"bad --alias {value!r}: expected NAME=RELATIVE_PATH"
        )
    logical, raw_path = value.split("=", 1)
    logical = logical.strip()
    raw_path = raw_path.strip().replace("\\", "/")
    if not logical or not raw_path:
        raise AssetError(
            f"bad --alias {value!r}: expected NAME=RELATIVE_PATH"
        )
    candidate = pathlib.Path(raw_path)
    if candidate.is_absolute() or ".." in candidate.parts:
        raise AssetError(
            f"bad --alias {value!r}: path must stay inside the source folder"
        )
    full = (source / candidate).resolve()
    if not full.is_file():
        raise AssetError(f"alias target not found: {raw_path}")
    try:
        rel = full.relative_to(source).as_posix()
    except ValueError as exc:
        raise AssetError(
            f"alias target escapes source folder: {raw_path}"
        ) from exc
    register_alias(logical, rel, logical_to_path, path_to_logical)
    explicit_names.add(logical)


def interleave_halves(low: bytes, high: bytes) -> bytes:
    """Merge two ROM halves into one image, low half on the even bytes."""
    if len(low) != len(high):
        raise AssetError("the two ROM halves differ in size")
    out = bytearray(len(low) * 2)
    out[0::2] = low
    out[1::2] = high
    return bytes(out)


def derive_master512(source: pathlib.Path,
                     candidates: list[pathlib.PurePosixPath]) -> str | None:
    """Write the interleaved Master 512 ROM when both halves are present.

    Returns the path relative to source, or None when a half is missing or the
    halves differ in size.
    """
    found = {}
    for rel in candidates:
        name = rel.name.lower()
        if name in (M512_LOW, M512_HIGH):
            found.setdefault(name, source / rel.as_posix())
    if len(found) != 2:
        return None
    try:
        low = found[M512_LOW].read_bytes()
        high = found[M512_HIGH].read_bytes()
        if len(low) != len(high):
            return None  # not a pair: the Master 512 scenario stays unrun
        image = interleave_halves(low, high)
        target = source.joinpath(*DERIVED_DIR, "master512.rom")
        target.parent.mkdir(parents=True, exist_ok=True)
        if not target.exists() or target.read_bytes() != image:
            target.write_bytes(image)
    except OSError as exc:
        raise AssetError(f"cannot write the Master 512 ROM: {exc}") from exc
    return target.relative_to(source).as_posix()


def split_names(text: str) -> list[str]:
    return [name for name in re.split(r"[\s,]+", text.strip()) if name]


def load_requirements(path: pathlib.Path) -> list[str]:
    try:
        text = path.read_text(encoding="utf-8")
    except (OSError, UnicodeError) as exc:
        raise AssetError(f"cannot read requirements file {path}: {exc}") from exc

    if path.suffix.lower() == ".json":
        try:
            data = json.loads(text)
        except json.JSONDecodeError as exc:
            raise AssetError(
                f"bad JSON in requirements file {path}: {exc}"
            ) from exc
        if isinstance(data, dict):
            if "required" not in data:
                raise AssetError(
                    f"requirements JSON {path} must be a list or an object "
                    "with a 'required' list"
                )
            data = data["required"]
        if not isinstance(data, list) or not all(
                isinstance(item, str) for item in data):
            raise AssetError(
                f"requirements JSON {path} must contain a list of names"
            )
        return [item.strip() for item in data if item.strip()]

    names: list[str] = []
    for line in text.splitlines():
        line = line.split("#", 1)[0].strip()
        if line:
            names.extend(split_names(line))
    return names


def hash_file(path: pathlib.Path) -> tuple[int, str]:
    digest = hashlib.sha256()
    size = 0
    try:
        with path.open("rb") as stream:
            while True:
                chunk = stream.read(CHUNK_BYTES)
                if not chunk:
                    break
                digest.update(chunk)
                size += len(chunk)
    except OSError as exc:
        raise AssetError(f"cannot read asset {path}: {exc}") from exc
    return size, digest.hexdigest()


def collect_required(args: argparse.Namespace) -> list[str]:
    if args.no_required:
        if args.required or args.requirements:
            raise AssetError(
                "--no-required cannot be combined with --required or "
                "--requirements"
            )
        return []

    names: list[str] = []
    if args.required or args.requirements:
        for value in args.required or []:
            parsed = split_names(value)
            if not parsed:
                raise AssetError("--required needs at least one logical name")
            names.extend(parsed)
        for value in args.requirements or []:
            names.extend(load_requirements(pathlib.Path(value)))
    else:
        names.extend(load_requirements(DEFAULT_REQUIREMENTS))

    for name in names:
        if not LOGICAL_NAME_RE.match(name):
            raise AssetError(f"invalid required logical name {name!r}")
    return sorted(set(names))


def scenario_requirements(folder: pathlib.Path) -> set[str]:
    """Logical names listed in the requires: lines of every scenario."""
    names: set[str] = set()
    for path in folder.rglob("*.scn"):
        for line in path.read_text(encoding="utf-8").splitlines():
            if line.startswith("requires:"):
                names.update(split_names(line.split(":", 1)[1]))
    return names


def report_unused(args: argparse.Namespace) -> int:
    folder = pathlib.Path(args.report_unused).expanduser()
    if not folder.is_dir():
        raise AssetError(f"scenario folder not found: {folder}")
    unused = sorted(set(collect_required(args)) - scenario_requirements(folder))
    for name in unused:
        print(f"unused: {name}")
    print(f"status: {'UNUSED' if unused else 'OK'}")
    return 1 if unused else 0


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description=__doc__,
        formatter_class=argparse.RawDescriptionHelpFormatter,
    )
    parser.add_argument(
        "--source",
        default=os.environ.get("BBC_TEST_ASSETS", "."),
        help="private asset folder (default: BBC_TEST_ASSETS or current folder)",
    )
    parser.add_argument(
        "--output",
        default=None,
        help="index path (default: <source>/index.json)",
    )
    parser.add_argument(
        "--alias",
        action="append",
        default=[],
        metavar="NAME=REL_PATH",
        help="assign a logical name to a file relative to the source folder; "
             "repeatable",
    )
    parser.add_argument(
        "--required",
        action="append",
        default=[],
        metavar="NAME[,NAME...]",
        help="required logical assets; overrides the default requirements "
             "file; repeatable",
    )
    parser.add_argument(
        "--requirements",
        action="append",
        default=[],
        metavar="FILE",
        help="text (one name per line) or JSON requirements file; overrides "
             "the default requirements file; repeatable",
    )
    parser.add_argument(
        "--report-unused",
        nargs="?",
        const=str(REPO_ROOT / "test" / "scenarios"),
        default=None,
        metavar="SCENARIO_DIR",
        help="list required logical assets that no scenario names in "
             "requires: and exit 1 if there are any; no scan is made",
    )
    parser.add_argument(
        "--no-required",
        action="store_true",
        help="write the index without checking required assets",
    )
    return parser.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    args = parse_args(argv)
    try:
        if args.report_unused is not None:
            return report_unused(args)
        source = pathlib.Path(args.source).expanduser().resolve()
        if not source.is_dir():
            raise AssetError(f"source folder not found: {args.source}")
        output = (
            pathlib.Path(args.output).expanduser().resolve()
            if args.output else source / "index.json"
        )
        if output.exists() and output.is_dir():
            raise AssetError(f"output path is a directory: {output}")

        logical_to_path: dict[str, str] = {}
        path_to_logical: dict[str, str] = {}
        explicit_names: set[str] = set()
        for value in args.alias:
            add_explicit_alias(
                value, source, logical_to_path, path_to_logical,
                explicit_names,
            )

        candidate_paths = {
            item.as_posix() for item in scan_candidates(source, output)
        }
        candidate_paths.update(path_to_logical)
        derived = derive_master512(
            source,
            [pathlib.PurePosixPath(item) for item in sorted(candidate_paths)],
        )
        if derived is not None:
            candidate_paths.add(derived)
        candidates = [
            pathlib.PurePosixPath(item)
            for item in sorted(candidate_paths,
                               key=lambda text: (text.lower(), text))
        ]

        for rel in candidates:
            if rel.as_posix() in path_to_logical:
                continue
            alias = builtin_alias(rel)
            if (alias is not None and alias not in explicit_names
                    and alias not in logical_to_path):
                register_alias(
                    alias, rel.as_posix(), logical_to_path, path_to_logical
                )

        used_names = set(logical_to_path)
        for rel in candidates:
            rel_text = rel.as_posix()
            if rel_text in path_to_logical:
                continue
            kind = classify(rel) or "other"
            base = slug_for(rel, kind)
            name = base
            suffix = 2
            while name in used_names:
                name = f"{base}_{suffix}"
                suffix += 1
            path_to_logical[rel_text] = name
            logical_to_path[name] = rel_text
            used_names.add(name)

        assets: dict[str, dict[str, object]] = {}
        for rel in candidates:
            rel_text = rel.as_posix()
            logical = path_to_logical[rel_text]
            size, digest = hash_file(source / rel_text)
            assets[logical] = {
                "path": rel_text,
                "kind": classify(rel) or "other",
                "size": size,
                "sha256": digest,
            }

        required = collect_required(args)
        missing = [name for name in required if name not in assets]

        payload = {
            "schema": SCHEMA,
            "generated_utc": _dt.datetime.now(_dt.timezone.utc).isoformat(),
            "assets": {
                name: assets[name] for name in sorted(assets)
            },
            "required": required,
            "missing_required": missing,
        }
        temp_output = output.with_name(output.name + ".tmp")
        try:
            output.parent.mkdir(parents=True, exist_ok=True)
            temp_output.write_text(
                json.dumps(payload, indent=2) + "\n", encoding="utf-8"
            )
            temp_output.replace(output)
        except OSError as exc:
            try:
                temp_output.unlink(missing_ok=True)
            except OSError:
                pass
            raise AssetError(f"cannot write index {output}: {exc}") from exc
    except (AssetError, OSError) as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 2

    counts: dict[str, int] = {}
    for entry in assets.values():
        kind = str(entry["kind"])
        counts[kind] = counts.get(kind, 0) + 1
    kind_summary = " ".join(
        f"{kind}={counts[kind]}" for kind in sorted(counts)
    )

    print(f"source: {source}")
    print(f"index:  {output}")
    if kind_summary:
        print(f"assets: {len(assets)} ({kind_summary})")
    else:
        print(f"assets: {len(assets)}")
    print(f"required: {len(required)}; missing: {len(missing)}")
    for name in missing:
        print(f"missing: {name}")
    if missing:
        print("status: INCOMPLETE (missing required assets)")
        return 1
    print("status: OK")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
