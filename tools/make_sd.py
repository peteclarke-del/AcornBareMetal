#!/usr/bin/env python3
"""Build an SD card image that boots the Pi image into the emulated machine.

The ROMs come from the asset index (see tools/qa/assets.py) and go in the
root of the card under the names the kernel loads. The image holds no
RUNNER.TXT, so the kernel starts the machine instead of a test suite.

Usage: tools/make_sd.py [--output build/live-sd.img]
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
