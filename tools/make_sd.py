#!/usr/bin/env python3
"""Build an SD card image that boots the Pi image into the emulated machine.

The ROMs come from the asset index (see tools/qa/assets.py) and go in the
root of the card under the names the kernel loads. The image holds no
RUNNER.TXT, so the kernel starts the machine instead of a test suite. A disc
image given with --drive0 or --drive1 goes on the card as DRIVEn.SSD or
DRIVEn.DSD, by its extension. --file puts any other file on the card, in
folders if its path has them.

Usage: tools/make_sd.py [--output build/live-sd.img] [--drive0 disc.ssd]
                        [--file disc.ssd=DISCS/GAME.SSD]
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
]


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--output", default="build/live-sd.img",
                        help="SD card image to write")
    parser.add_argument("--asset-index",
                        help="asset index (default: build/asset-index.json)")
    parser.add_argument("--asset-root",
                        help="root for relative asset paths (default: .)")
    parser.add_argument("--size-mb", type=int, default=64)
    for drive in (0, 1):
        parser.add_argument(f"--drive{drive}", type=pathlib.Path,
                            help=f"disc image for drive {drive} (.ssd, .dsd)")
    parser.add_argument("--file", action="append", default=[],
                        metavar="SOURCE=CARD/PATH",
                        help="another file for the card, at an 8.3 path")
    args = parser.parse_args(argv)

    assets = run.resolve_assets(args)
    files = []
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

    for spec in args.file:
        source, sep, card_path = spec.partition("=")
        if not sep or not card_path:
            print(f"error: --file {spec}: expected SOURCE=CARD/PATH",
                  file=sys.stderr)
            return 2
        files.append((card_path, pathlib.Path(source)))

    output = pathlib.Path(args.output)
    output.parent.mkdir(parents=True, exist_ok=True)
    fat_image.create_image(output, args.size_mb)
    volume = fat_image.FatVolume(output)
    try:
        for card_name, path in files:
            volume.add_file(card_name, path.read_bytes())
    finally:
        volume.close()
    print(f"SD card image: {output}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
