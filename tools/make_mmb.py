#!/usr/bin/env python3
"""Build an MMB container for MMFS from single-sided DFS disc images.

An MMB starts with 512 catalogue entries of 16 bytes, followed by the discs,
200 KB each. Entry 0 holds the disc numbers mounted in drives 0 to 3 at boot,
low bytes at offsets 0 to 3 and high bytes at 4 to 7. Entry k describes disc
k - 1: a 12-byte title and, in byte 15, the status (0x0F unlocked, 0x00
locked, 0xF0 unformatted).
"""

from __future__ import annotations

import argparse
import os
import pathlib
import sys
import tempfile

ENTRIES = 512
ENTRY_SIZE = 16
HEADER_SIZE = ENTRIES * ENTRY_SIZE
DISC_SIZE = 80 * 10 * 256
MAX_DISCS = ENTRIES - 1

UNLOCKED = 0x0F
UNFORMATTED = 0xF0


def dfs_title(image: bytes) -> str:
    """The title held in the catalogue of a DFS image."""
    raw = image[0:8] + image[256:260]
    return raw.split(b"\0")[0].decode("ascii", "replace").rstrip()


def dfs_disc(title: str,
             files: list[tuple[str, int, int, bytes]] | None = None,
             boot: int = 0, cycle: int = 0) -> bytes:
    """A DFS disc of 80 tracks holding the given files, each (name, load,
    execute, data) with a name like "$.HELLO", and boot option boot (0 to 3).
    Files are saved in the order given from sector 2 up. The catalogue lists
    them as Acorn DFS does, the highest start sector first, so the last file
    saved is entry 1. cycle is the catalogue cycle number (0 to 99, held as
    BCD). A name longer than 7 characters, a title longer than 12 or a
    duplicate name (compared without case, as DFS does) raises ValueError."""
    sectors = 80 * 10
    image = bytearray(DISC_SIZE)
    if len(title) > 12:
        raise ValueError(f"title {title!r} is longer than 12 characters")
    if not title.isascii():
        raise ValueError(f"title {title!r} is not ASCII")
    name = title.encode("ascii").ljust(12, b"\0")
    image[0:8] = name[:8]
    image[256:260] = name[8:12]
    files = files or []
    if len(files) > 31:
        raise ValueError("a DFS catalogue holds 31 files")
    if not 0 <= cycle <= 99:
        raise ValueError("the cycle number is 0 to 99")
    seen: dict[str, str] = {}
    entries = []
    next_sector = 2
    for path, load, execute, data in files:
        directory, _, leaf = path.rpartition(".")
        if len(directory) > 1 or not (directory + leaf).isascii():
            raise ValueError(f"{path}: a DFS name is a one-character directory, a dot and 1 to 7 ASCII characters")
        if not 1 <= len(leaf) <= 7:
            raise ValueError(f"{path}: a DFS name is 1 to 7 characters")
        key = ((directory or "$") + "." + leaf).upper()
        if key in seen:
            raise ValueError(f"duplicate file name {path} (also {seen[key]})")
        seen[key] = path
        size = len(data)
        count = (size + 255) // 256
        if next_sector + count > sectors:
            raise ValueError("disc full")
        entries.append((directory or "$", leaf, load, execute, size,
                        next_sector))
        image[next_sector * 256:next_sector * 256 + size] = data
        next_sector += count
    image[256 + 4] = ((cycle // 10) << 4) | (cycle % 10)
    image[256 + 5] = len(entries) * 8
    for index, (directory, leaf, load, execute, size, start) in enumerate(
            reversed(entries)):
        slot = 8 + index * 8
        image[slot:slot + 7] = leaf.encode("ascii").ljust(7, b" ")
        image[slot + 7] = ord(directory)
        image[256 + slot:256 + slot + 2] = (load & 0xFFFF).to_bytes(2, "little")
        image[256 + slot + 2:256 + slot + 4] = (
            (execute & 0xFFFF).to_bytes(2, "little"))
        image[256 + slot + 4:256 + slot + 6] = size.to_bytes(3, "little")[:2]
        image[256 + slot + 6] = (
            (((execute >> 16) & 3) << 6) | ((size >> 16) & 3) << 4
            | (((load >> 16) & 3) << 2) | ((start >> 8) & 3))
        image[256 + slot + 7] = start & 0xFF
    image[256 + 6] = ((sectors >> 8) & 3) | ((boot & 3) << 4)
    image[256 + 7] = sectors & 0xFF
    return bytes(image)


def build_mmb(discs: list[tuple[str, bytes]], total: int | None = None,
              boot: tuple[int, int, int, int] = (0, 1, 2, 3)) -> bytes:
    """Pack (title, image) pairs into an MMB. total is the number of disc
    slots (default: as many as given); unused slots are unformatted."""
    count = len(discs) if total is None else total
    if not 1 <= count <= MAX_DISCS or len(discs) > count:
        raise ValueError(f"an MMB holds 1 to {MAX_DISCS} discs")
    out = bytearray(HEADER_SIZE + count * DISC_SIZE)
    for drive, number in enumerate(boot):
        number = number if number < count else 0
        out[drive] = number & 0xFF
        out[4 + drive] = number >> 8
    for slot in range(count):
        entry = ENTRY_SIZE * (slot + 1)
        if slot < len(discs):
            title, image = discs[slot]
            if len(image) > DISC_SIZE:
                raise ValueError(f"disc {slot} is larger than 200 KB")
            out[entry:entry + 12] = (
                title.encode("ascii")[:12].ljust(12, b"\0"))
            out[entry + 15] = UNLOCKED
            start = HEADER_SIZE + slot * DISC_SIZE
            out[start:start + len(image)] = image
        else:
            out[entry + 15] = UNFORMATTED
    return bytes(out)


def write_replacing(path: pathlib.Path, data: bytes) -> None:
    """Write through a temporary file in the same folder, then rename it over
    path, so a failed run leaves no partial file."""
    handle, name = tempfile.mkstemp(dir=path.parent, prefix=path.name + ".")
    try:
        with os.fdopen(handle, "wb") as out:
            out.write(data)
        os.replace(name, path)
    except BaseException:
        pathlib.Path(name).unlink(missing_ok=True)
        raise


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("images", nargs="+", type=pathlib.Path,
                        help="single-sided .ssd images, disc 0 first")
    parser.add_argument("-o", "--output", required=True, type=pathlib.Path)
    parser.add_argument("--discs", type=int, default=None,
                        help="disc slots in the file (default: one per image)")
    parser.add_argument("--force", action="store_true",
                        help="replace the output if it exists")
    args = parser.parse_args(argv)
    for path in args.images:
        if path.exists() and args.output.exists() \
                and path.samefile(args.output):
            print(f"make_mmb: {args.output} is also an input", file=sys.stderr)
            return 1
    if args.output.exists() and not args.force:
        print(f"make_mmb: {args.output} exists; use --force to replace it",
              file=sys.stderr)
        return 1
    discs = []
    for path in args.images:
        data = path.read_bytes()
        title = dfs_title(data) or path.stem
        discs.append((title, data))
    try:
        data = build_mmb(discs, args.discs)
    except ValueError as exc:
        print(f"make_mmb: {exc}", file=sys.stderr)
        return 1
    write_replacing(args.output, data)
    return 0


if __name__ == "__main__":
    sys.exit(main())
