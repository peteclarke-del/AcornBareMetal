#!/usr/bin/env python3
"""Build a single-sided DFS disc image (.ssd) from a folder.

Each file in the folder is stored as $.NAME (names cut to 7 characters). A
sidecar NAME.inf, as BeebAsm and most tools write it, gives the directory,
load and execute addresses (a length and a lock flag are ignored):

    $.HELLO  FF1900  FF1900  000100

Without one a file loads and runs at &1900. A file called !BOOT is the boot
file. At most 31 files fit. The image is 80 tracks, 200 KB.
"""

from __future__ import annotations

import argparse
import pathlib
import re
import sys

import make_mmb

LOAD_DEFAULT = 0x1900
BOOT_OPTIONS = {"none": 0, "load": 1, "run": 2, "exec": 3}


def read_inf(path: pathlib.Path) -> tuple[str, int, int] | None:
    """(name, load, execute) from an .inf file, or None."""
    if not path.exists():
        return None
    words = path.read_text("latin-1").split()
    if len(words) < 3:
        raise ValueError(f"{path.name}: expected NAME LOAD EXEC")
    name = words[0]
    if not re.fullmatch(r"(?:[!-~]\.)?[!-~]{1,7}", name):
        raise ValueError(f"{path.name}: bad file name {name!r}")
    return name, int(words[1], 16), int(words[2], 16)


def collect(folder: pathlib.Path) -> list[tuple[str, int, int, bytes]]:
    files = []
    for path in sorted(folder.iterdir()):
        if not path.is_file() or path.suffix.lower() == ".inf":
            continue
        inf = read_inf(path.with_name(path.name + ".inf"))
        if inf:
            name, load, execute = inf
        else:
            # A dot would read as the directory separator.
            name, load, execute = re.sub(r"[^!-~]|\.", "_", path.name)[:7], LOAD_DEFAULT, LOAD_DEFAULT
        if len(name) < 2 or name[1] != ".":
            name = "$." + name
        files.append((name, load, execute, path.read_bytes()))
    return files


def build(folder: pathlib.Path, title: str, boot: str) -> bytes:
    image = bytearray(make_mmb.dfs_disc(title[:12], collect(folder)))
    image[256 + 6] |= BOOT_OPTIONS[boot] << 4
    return bytes(image)


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("folder", type=pathlib.Path)
    parser.add_argument("output", type=pathlib.Path)
    parser.add_argument("--title", default="")
    parser.add_argument("--boot", choices=sorted(BOOT_OPTIONS), default="none",
                        help="boot option stored in the catalogue")
    args = parser.parse_args(argv)
    try:
        image = build(args.folder, args.title or args.folder.resolve().name, args.boot)
    except (OSError, ValueError) as error:
        print(f"make_ssd: {error}", file=sys.stderr)
        return 1
    args.output.write_bytes(image)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
