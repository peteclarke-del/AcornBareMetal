#!/usr/bin/env python3
"""Turn the boot screen owl's text art into the table the kernel compiles.

src/frontend/owl.txt is the picture, any size, drawn with spaces and the
four shade blocks U+2591, U+2592, U+2593 and U+2588 (a quarter, a half,
three quarters and full brightness). The characters . + and # stand for a
quarter, a half and full. Blank lines above and below the picture and the
indent common to every line are dropped, and each line is padded to the width
of the longest. The table holds a space or a digit 1 to 4 for each cell.

Usage: tools/owl_to_c.py [--check]

With --check nothing is written; the exit status is 1 when
src/frontend/bbc_owl_art.inc does not match the text file.
"""

from __future__ import annotations

import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
ART = ROOT / "src" / "frontend" / "owl.txt"
TABLE = ROOT / "src" / "frontend" / "bbc_owl_art.inc"
SHADES = {" ": " ", "\u2591": "1", "\u2592": "2", "\u2593": "3", "\u2588": "4",
          ".": "1", "+": "2", "#": "4"}


def picture(text: str) -> list[str]:
    lines = [line.rstrip() for line in text.splitlines()]
    while lines and not lines[0]:
        lines.pop(0)
    while lines and not lines[-1]:
        lines.pop()
    if not lines:
        raise ValueError("the owl is empty")
    for number, line in enumerate(lines, 1):
        for c in line:
            if c not in SHADES:
                raise ValueError(f"line {number}: {c!r} is not a shade")
    indent = min(len(line) - len(line.lstrip()) for line in lines if line)
    lines = ["".join(SHADES[c] for c in line[indent:]) for line in lines]
    width = max(len(line) for line in lines)
    return [line.ljust(width) for line in lines]


def table(lines: list[str]) -> str:
    out = [
        "/* Made from owl.txt by tools/owl_to_c.py; edit the text file. */",
        f"#define OWL_ART_WIDTH {len(lines[0])}",
        f"#define OWL_ART_HEIGHT {len(lines)}",
        "",
        "static const char *const k_owl[OWL_ART_HEIGHT] = {",
    ]
    for line in lines:
        out.append(f'    "{line}",')
    out.append("};")
    return "\n".join(out) + "\n"


def main(argv: list[str]) -> int:
    try:
        made = table(picture(ART.read_text(encoding="utf-8")))
    except (OSError, ValueError) as error:
        print(f"owl_to_c: {ART}: {error}", file=sys.stderr)
        return 1
    if argv[1:] == ["--check"]:
        if not TABLE.exists() or TABLE.read_text(encoding="ascii") != made:
            print(f"owl_to_c: {TABLE.name} is out of date; run tools/owl_to_c.py",
                  file=sys.stderr)
            return 1
        return 0
    TABLE.write_text(made, encoding="ascii")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
