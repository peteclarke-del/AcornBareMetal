#!/usr/bin/env python3
"""Check whether kernel images contain Circle's Wi-Fi driver.

Usage: check_wifi_driver.py --expect in|out FILE... [--copy-to DIR]

Each FILE is a kernel .img or .elf. The marker string every kernel carries
(ACORN-WIFI-DRIVER:IN or ACORN-WIFI-DRIVER:OUT) must agree with --expect.
An ELF must also hold the driver's symbols when the driver is expected and
none when it is not. With --copy-to, the .img files are copied there once
every file passed. Exit status 0 when all agree, 1 when one does not.
"""

from __future__ import annotations

import argparse
import pathlib
import shutil
import sys

MARKER = b"ACORN-WIFI-DRIVER:"
SYMBOLS = (b"CBcm4343Device", b"CWPASupplicant", b"ether4330")
ELF_MAGIC = b"\x7fELF"


def marker_state(data: bytes) -> str | None:
    """"in" or "out" from the marker, None when there is none or when
    the file holds contradictory markers."""
    found = set()
    start = 0
    while (at := data.find(MARKER, start)) >= 0:
        tail = data[at + len(MARKER):at + len(MARKER) + 4]
        if tail.startswith(b"IN\0"):
            found.add("in")
        elif tail.startswith(b"OUT\0"):
            found.add("out")
        else:
            return None
        start = at + len(MARKER)
    return found.pop() if len(found) == 1 else None


def driver_symbols(data: bytes) -> list[str]:
    return [s.decode() for s in SYMBOLS if s in data]


def check(path: pathlib.Path, expect: str) -> list[str]:
    """The reasons the file does not match, empty when it does."""
    data = path.read_bytes()
    problems = []
    state = marker_state(data)
    if state is None:
        problems.append("no single Wi-Fi driver marker")
    elif state != expect:
        problems.append(f"marker says the driver is {state}, expected {expect}")
    if data.startswith(ELF_MAGIC):
        symbols = driver_symbols(data)
        if expect == "out" and symbols:
            problems.append("driver symbols present: " + ", ".join(symbols))
        if expect == "in" and "CBcm4343Device" not in symbols:
            problems.append("driver symbol CBcm4343Device missing")
    return problems


def main(argv: list[str] | None = None) -> int:
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument("--expect", choices=["in", "out"], required=True)
    p.add_argument("--copy-to", type=pathlib.Path)
    p.add_argument("files", type=pathlib.Path, nargs="+")
    args = p.parse_args(argv)
    bad = False
    for path in args.files:
        if not path.is_file():
            print(f"{path}: not found", file=sys.stderr)
            bad = True
            continue
        for problem in check(path, args.expect):
            print(f"{path}: {problem}", file=sys.stderr)
            bad = True
    if bad:
        return 1
    if args.copy_to:
        args.copy_to.mkdir(parents=True, exist_ok=True)
        for path in args.files:
            if path.suffix == ".img":
                shutil.copy2(path, args.copy_to / path.name)
    return 0


if __name__ == "__main__":
    sys.exit(main())
