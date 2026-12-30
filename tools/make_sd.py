#!/usr/bin/env python3
"""Build an SD card image that boots the Pi image into the emulated machine.

The ROMs come from the asset index (see tools/qa/assets.py) and go in the
root of the card under the names the kernel loads. The image holds no
RUNNER.TXT, so the kernel starts the machine instead of a test suite. A disc
image given with --drive0 or --drive1 goes on the card as DRIVEn.SSD or
DRIVEn.DSD, by its extension. --mmb puts an MMB container on the card as
MMC/BEEB.MMB with the MMFS ROMs and a configuration that uses them. --file
puts any other file on the card, in folders if its path has them.

Usage: tools/make_sd.py [--output build/live-sd.img] [--drive0 disc.ssd]
                        [--mmb BEEB.MMB] [--file disc.ssd=DISCS/GAME.SSD]
"""

from __future__ import annotations

import argparse
import pathlib
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent / "qa"))

import fat_image  # noqa: E402
import run  # noqa: E402

# Logical asset name, card file name, needed to boot.
CARD_ROMS = [
    ("modelb_mos_rom", "OS12.ROM", True),
    ("basic2_rom", "BASIC2.ROM", False),
    ("dnfs120_rom", "DNFS.ROM", False),
    ("saa5050_font", "SAA5050.ROM", False),
    ("master128_system_rom", "MOS320.ROM", False),
    ("bplus_system_rom", "BPOS2.ROM", False),
    ("bplus_dfs_rom", "DFS223.ROM", False),
    ("electron_os_basic_rom", "ELECTRON.ROM", False),
    ("electron_plus1_rom", "PLUS1.ROM", False),
    ("electron_adfs_rom", "ELKADFS.ROM", False),
    ("electron_dfs_rom", "ELKDFS.ROM", False),
    ("mmfs_rom", "MMFS.ROM", False),
    ("mmfs_master_rom", "MAMMFS.ROM", False),
    ("emmfs_rom", "EMMFS.ROM", False),
]

MMB_CARD_PATH = "MMC/BEEB.MMB"
# One MMB at most this big fits the emulated card (see mmc_volume.h).
MMB_MAX_BYTES = 0x7FFFFFFF


def mmb_sections(present: set[str]) -> list[str]:
    """Config lines that put MMFS in each machine's sideways slots. DFS
    stays above MMFS, so the machine boots to DFS with the disc drives
    usable and *MMFS selects the card; MMFS above DFS would take *DISC as
    well and leave the drives unreachable. The Master's DFS is in the system
    ROM, above slot 8. The Electron gets the AP5 that its user port card
    needs. Machines whose MMFS ROM is not on the card keep the default ROM
    set."""
    def slots(entries: list[tuple[int, str]]) -> list[str]:
        return [f"slot{n} = {name}" for n, name in entries
                if name == "ram" or name in present]

    lines: list[str] = []
    sections = [
        ("modelb", "OS12.ROM", [(15, "BASIC2.ROM"), (14, "DNFS.ROM"),
                                (13, "MMFS.ROM")], "MMFS.ROM"),
        ("bplus", "BPOS2.ROM", [(14, "DFS223.ROM"), (13, "MMFS.ROM")],
         "MMFS.ROM"),
        ("master128", "MOS320.ROM", [(7, "ram"), (6, "ram"), (5, "ram"),
                                     (4, "ram"), (8, "MAMMFS.ROM")],
         "MAMMFS.ROM"),
    ]
    for model, system, entries, mmfs in sections:
        if mmfs not in present:
            continue
        lines += ["", f"[{model}]", f"system_rom = {system}",
                  "font_rom = SAA5050.ROM"]
        lines += slots(entries)
    if "EMMFS.ROM" in present and "ELECTRON.ROM" in present:
        lines += ["", "[electron]", "system_rom = ELECTRON.ROM",
                  "slot4 = EMMFS.ROM", "plus1 = on", "ap5 = on"]
    return lines


def mmb_config(present: set[str]) -> str:
    """A whole configuration that mounts the MMB."""
    lines = ["# Acorn machine configuration", f"mmb = {MMB_CARD_PATH}"]
    return "\n".join(lines + mmb_sections(present)) + "\n"


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--output", default="build/live-sd.img",
                        help="SD card image to write")
    parser.add_argument("--asset-index",
                        help="asset index (default: build/asset-index.json)")
    parser.add_argument("--asset-root",
                        help="root for relative asset paths (default: .)")
    parser.add_argument("--size-mb", type=int,
                        help="card size (default: 64, or what the MMB needs)")
    parser.add_argument("--mmb", type=pathlib.Path,
                        help="MMB container for the MMC card (MMFS)")
    for drive in (0, 1):
        parser.add_argument(f"--drive{drive}", type=pathlib.Path,
                            help=f"disc image for drive {drive} (.ssd, .dsd)")
    parser.add_argument("--file", action="append", default=[],
                        metavar="SOURCE=CARD/PATH",
                        help="another file for the card, at an 8.3 path")
    args = parser.parse_args(argv)

    assets = run.resolve_assets(args)
    files: list[tuple[str, pathlib.Path | bytes]] = []
    for name, card_name, needed in CARD_ROMS:
        if name in assets:
            files.append((card_name, pathlib.Path(assets[name][0])))
        elif needed:
            print(f"error: no {name} in the asset index; index the ROMs "
                  "with tools/qa/assets.py", file=sys.stderr)
            return 2
        else:
            print(f"note: no {name}; {card_name} left off the card")

    for drive, disc in ((0, args.drive0), (1, args.drive1)):
        if disc is None:
            continue
        ext = disc.suffix.upper()
        if ext not in (".SSD", ".DSD"):
            print(f"error: {disc}: not an .ssd or .dsd image", file=sys.stderr)
            return 2
        files.append((f"DRIVE{drive}{ext}", disc))

    if args.mmb is not None:
        try:
            size = args.mmb.stat().st_size
        except OSError as exc:
            print(f"error: {args.mmb}: {exc.strerror}", file=sys.stderr)
            return 2
        if size < 512 or size > MMB_MAX_BYTES:
            print(f"error: {args.mmb}: not a usable MMB size", file=sys.stderr)
            return 2
        present = {name for name, _ in files}
        if "MMFS.ROM" not in present and "MAMMFS.ROM" not in present:
            print("note: no MMFS ROM in the asset index; the card has the "
                  "MMB but no ROM to read it")
        files.append((MMB_CARD_PATH, args.mmb))
        files.append(("config/acorn.ini", mmb_config(present).encode()))

    for spec in args.file:
        source, sep, card_path = spec.partition("=")
        if not sep or not card_path:
            print(f"error: --file {spec}: expected SOURCE=CARD/PATH",
                  file=sys.stderr)
            return 2
        files.append((card_path, pathlib.Path(source)))

    output = pathlib.Path(args.output)
    output.parent.mkdir(parents=True, exist_ok=True)
    size_mb = args.size_mb or 64
    if args.mmb is not None and args.size_mb is None:
        size_mb += args.mmb.stat().st_size // (1 << 20) + 1
    fat_image.create_image(output, size_mb)
    volume = fat_image.FatVolume(output)
    try:
        for card_name, source in files:
            volume.add_file(card_name, source if isinstance(source, bytes)
                            else source.read_bytes())
    finally:
        volume.close()
    print(f"SD card image: {output}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
