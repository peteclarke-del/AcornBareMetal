#!/usr/bin/env python3
"""Turn the boot screen owl's picture into the table the kernel compiles.

src/frontend/owl.png is the picture: dark ink on a transparent or white
background, any size. The ink is cropped to its bounding box, scaled to
HEIGHT lines and written as one brightness byte a pixel, 0 for background
and 255 for full ink, which the boot screen draws as white on black.

Usage: tools/owl_to_c.py OUTPUT.inc

Only 8-bit non-interlaced PNGs are read (grey, RGB, with or without alpha).
"""

from __future__ import annotations

import pathlib
import struct
import sys
import zlib

ROOT = pathlib.Path(__file__).resolve().parents[1]
ART = ROOT / "src" / "frontend" / "owl.png"
HEIGHT = 600  # leaves room for the status line on a 720-line screen
CHANNELS = {0: 1, 2: 3, 4: 2, 6: 4}


def decode(data: bytes) -> tuple[int, int, int, bytes]:
    """Width, height, channels and the unfiltered pixel bytes of a PNG."""
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("not a PNG file")
    at = 8
    header = None
    packed = b""
    while at + 8 <= len(data):
        size, kind = struct.unpack(">I4s", data[at:at + 8])
        body = data[at + 8:at + 8 + size]
        at += 12 + size
        if kind == b"IHDR":
            header = struct.unpack(">IIBBBBB", body)
        elif kind == b"IDAT":
            packed += body
        elif kind == b"IEND":
            break
    if header is None:
        raise ValueError("no header")
    width, height, depth, colour, _, _, interlace = header
    if depth != 8 or colour not in CHANNELS or interlace:
        raise ValueError("only 8-bit non-interlaced grey or RGB is read")
    n = CHANNELS[colour]
    stride = width * n
    raw = zlib.decompress(packed)
    if len(raw) != height * (stride + 1):
        raise ValueError("the picture data is the wrong length")
    out = bytearray(height * stride)
    before = bytearray(stride)
    for y in range(height):
        kind = raw[y * (stride + 1)]
        line = bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        if kind == 1:
            for i in range(n, stride):
                line[i] = (line[i] + line[i - n]) & 255
        elif kind == 2:
            for i in range(stride):
                line[i] = (line[i] + before[i]) & 255
        elif kind == 3:
            for i in range(stride):
                left = line[i - n] if i >= n else 0
                line[i] = (line[i] + (left + before[i]) // 2) & 255
        elif kind == 4:
            for i in range(stride):
                a = line[i - n] if i >= n else 0
                b = before[i]
                c = before[i - n] if i >= n else 0
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                near = a if pa <= pb and pa <= pc else b if pb <= pc else c
                line[i] = (line[i] + near) & 255
        elif kind != 0:
            raise ValueError(f"line {y}: unknown filter {kind}")
        out[y * stride:(y + 1) * stride] = line
        before = line
    return width, height, n, bytes(out)


def ink(width: int, height: int, n: int, pixels: bytes) -> list[bytearray]:
    """How much ink each pixel holds, 0 to 255: dark and opaque is ink."""
    rows = []
    for y in range(height):
        line = pixels[y * width * n:(y + 1) * width * n]
        if n == 1:
            row = bytearray(255 - v for v in line)
        elif n == 2:
            row = bytearray((255 - line[i]) * line[i + 1] // 255
                            for i in range(0, len(line), 2))
        else:
            row = bytearray()
            for i in range(0, len(line), n):
                dark = 255 - (line[i] * 299 + line[i + 1] * 587
                              + line[i + 2] * 114) // 1000
                row.append(dark * line[i + 3] // 255 if n == 4 else dark)
        rows.append(row)
    return rows


def crop(rows: list[bytearray]) -> list[bytearray]:
    used = [y for y, row in enumerate(rows) if any(row)]
    if not used:
        raise ValueError("the picture has no ink")
    rows = rows[used[0]:used[-1] + 1]
    left = min(next(x for x, v in enumerate(row) if v)
               for row in rows if any(row))
    right = max(len(row) - next(x for x, v in enumerate(reversed(row)) if v)
                for row in rows if any(row))
    return [row[left:right] for row in rows]


def scale(rows: list[bytearray], height: int) -> list[bytearray]:
    """Shrink to height lines, each pixel the mean of the box it covers."""
    old_h, old_w = len(rows), len(rows[0])
    if old_h <= height:
        return rows
    width = max(1, old_w * height // old_h)
    out = []
    for y in range(height):
        top, bottom = y * old_h // height, max((y + 1) * old_h // height,
                                               y * old_h // height + 1)
        sums = [sum(column) for column in zip(*rows[top:bottom])]
        line = bytearray()
        for x in range(width):
            a, b = x * old_w // width, max((x + 1) * old_w // width,
                                           x * old_w // width + 1)
            line.append(sum(sums[a:b]) // ((b - a) * (bottom - top)))
        out.append(line)
    return out


def table(rows: list[bytearray]) -> str:
    out = [
        "/* Made from owl.png by tools/owl_to_c.py. */",
        f"#define OWL_ART_WIDTH {len(rows[0])}",
        f"#define OWL_ART_HEIGHT {len(rows)}",
        "",
        "static const unsigned char k_owl[OWL_ART_WIDTH * OWL_ART_HEIGHT] = {",
    ]
    for row in rows:
        out.append(",".join(str(v) for v in row) + ",")
    out.append("};")
    return "\n".join(out) + "\n"


def main(argv: list[str]) -> int:
    if len(argv) != 2:
        print(__doc__.strip().splitlines()[-3], file=sys.stderr)
        return 2
    try:
        rows = scale(crop(ink(*decode(ART.read_bytes()))), HEIGHT)
    except (OSError, ValueError, zlib.error) as error:
        print(f"owl_to_c: {ART}: {error}", file=sys.stderr)
        return 1
    target = pathlib.Path(argv[1])
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text(table(rows), encoding="ascii")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
