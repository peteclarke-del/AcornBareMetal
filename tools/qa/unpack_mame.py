#!/usr/bin/env python3
"""Unpack MAME ROM sets so the asset index can see their members.

    unpack_mame.py SET_FOLDER [--dest FOLDER] SET [SET...]

Each SET.zip in SET_FOLDER is extracted to DEST/SET/ (default: SET_FOLDER),
the layout assets.py expects, for example roms/Electron/MAME/electron_plus3/
adfs.rom. Members are written flat; unsafe names are skipped.
"""

from __future__ import annotations

import argparse
import pathlib
import sys
import zipfile


def unpack(source: pathlib.Path, dest: pathlib.Path, name: str) -> int:
    archive = source / f"{name}.zip"
    if not archive.is_file():
        print(f"unpack_mame: {archive} not found", file=sys.stderr)
        return 1
    target = dest / name
    target.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(archive) as zf:
        for info in zf.infolist():
            leaf = pathlib.PurePosixPath(info.filename).name
            if info.is_dir() or not leaf or leaf.startswith("."):
                continue
            (target / leaf).write_bytes(zf.read(info))
    return 0


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=pathlib.Path)
    parser.add_argument("sets", nargs="+")
    parser.add_argument("--dest", type=pathlib.Path, default=None)
    args = parser.parse_args(argv)
    dest = args.dest or args.source
    return max(unpack(args.source, dest, name) for name in args.sets)


if __name__ == "__main__":
    sys.exit(main())
