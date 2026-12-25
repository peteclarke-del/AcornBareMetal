#!/usr/bin/env python3
"""Build synthetic cassette images: UEF (plain and gzip), CSW and WAV.

A tape holds one tokenised BASIC program in the Acorn cassette filing system
block format, so the machine's own OS loads it. Nothing here comes from a
commercial tape. The module is imported by build_synthetic_fixtures.py and
also writes a set of files when run on its own.
"""

from __future__ import annotations

import argparse
import gzip
import math
import pathlib
import struct
import zlib

TONE_HZ = 1200.0


def crc16(data: bytes) -> int:
    crc = 0
    for value in data:
        crc ^= value << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    return crc


def basic_program(lines: list[tuple[int, bytes]]) -> bytes:
    """Tokenised BASIC: CR, line number (big end first), length, text."""
    out = bytearray()
    for number, text in lines:
        out += bytes([0x0D, number >> 8, number & 0xFF, len(text) + 4]) + text
    return bytes(out) + b"\x0D\xFF"


def print_line(number: int, text: str) -> tuple[int, bytes]:
    """PRINT "text" with the keyword token (&F1)."""
    return number, b' \xf1"' + text.encode("ascii") + b'"'


def cfs_blocks(name: str, load: int, exec_: int, data: bytes,
               block_len: int = 256) -> list[bytes]:
    """The blocks of one file: '*', header, header CRC, data, data CRC."""
    chunks = [data[i:i + block_len] for i in range(0, len(data), block_len)]
    chunks = chunks or [b""]
    blocks = []
    for number, chunk in enumerate(chunks):
        last = number == len(chunks) - 1
        flag = 0x80 if last else 0x00
        if not chunk:
            flag |= 0x40
        header = (name.encode("ascii") + b"\x00" + struct.pack("<II", load, exec_)
                  + struct.pack("<HH", number, len(chunk)) + bytes([flag])
                  + struct.pack("<I", 0))
        block = b"*" + header + crc16(header).to_bytes(2, "big")
        if chunk:
            block += chunk + crc16(chunk).to_bytes(2, "big")
        blocks.append(block)
    return blocks


def _chunk(chunk_id: int, body: bytes) -> bytes:
    return struct.pack("<HI", chunk_id, len(body)) + body


def uef(blocks: list[bytes], baud: int = 1200, lead: int = 2400,
        between: int = 600, tail: int = 600) -> bytes:
    """A UEF: tone, each block as &0100 data, a tone after it.

    Tone lengths are in cycles of twice the base frequency (1/2400 s)."""
    out = bytearray(b"UEF File!\x00" + bytes([10, 0]))
    out += _chunk(0x0000, b"synthetic test tape\x00")
    if baud != 1200:
        out += _chunk(0x0117, struct.pack("<H", baud))
    for number, block in enumerate(blocks):
        out += _chunk(0x0110, struct.pack("<H", lead if number == 0 else between))
        out += _chunk(0x0100, block)
    out += _chunk(0x0110, struct.pack("<H", tail))
    return bytes(out)


def gz(data: bytes) -> bytes:
    return gzip.compress(data, 9, mtime=0)


def _halves(blocks: list[bytes], baud: int, lead: int, between: int,
            tail: int) -> list[float]:
    """Half cycle lengths in seconds for the same signal as uef()."""
    rep = 4 if baud == 300 else 1
    fast = 1.0 / (4 * TONE_HZ)
    slow = 1.0 / (2 * TONE_HZ)
    out: list[float] = []

    def tone(cycles: int) -> None:
        out.extend([fast] * (2 * cycles))

    for number, block in enumerate(blocks):
        tone(lead if number == 0 else between)
        for value in block:
            bits = [0] + [(value >> i) & 1 for i in range(8)] + [1]
            for bit in bits:
                out.extend(([slow] * 2 if bit == 0 else [fast] * 4) * rep)
    tone(tail)
    return out


def csw(blocks: list[bytes], rate: int = 44100, version: int = 1,
        compress: bool = False, baud: int = 1200, lead: int = 2400,
        between: int = 600, tail: int = 600) -> bytes:
    """A CSW built from the same signal, with sample counts rounded against
    the running total so the rounding does not accumulate."""
    pulses = []
    total = 0.0
    done = 0
    for half in _halves(blocks, baud, lead, between, tail):
        total += half * rate
        length = round(total) - done
        done += length
        pulses.append(max(length, 1))
    body = bytearray()
    for length in pulses:
        body += bytes([length]) if length < 256 else b"\x00" + struct.pack("<I", length)
    if compress:
        body = bytearray(zlib.compress(bytes(body), 9))
    head = b"Compressed Square Wave\x1a" + bytes([version, 0 if version == 1 else 0])
    if version == 1:
        head += struct.pack("<HBB", rate, 1, 1) + b"\x00\x00\x00"
    else:
        head += struct.pack("<IIBBB", rate, len(pulses), 2 if compress else 1, 1, 0)
        head += b"synthetic".ljust(16, b"\x00")
    return head + bytes(body)


def wav(blocks: list[bytes], rate: int = 22050, bits: int = 16,
        channels: int = 1, amp: float = 0.7, offset: float = 0.0,
        invert: bool = False, speed: float = 1.0, baud: int = 1200,
        lead: int = 2400, between: int = 600, tail: int = 600) -> bytes:
    """A recording of the same signal: each half cycle is half a sine wave,
    like a tape that has lost its high frequencies. amp and offset are
    fractions of full scale; speed above 1 plays the tape fast."""
    sign = -1.0 if invert else 1.0
    samples = bytearray()
    total = 0.0
    done = 0
    for half in _halves(blocks, baud, lead, between, tail):
        total += half * rate / speed
        length = max(round(total) - done, 1)
        done += length
        for i in range(length):
            v = offset + amp * sign * math.sin(math.pi * (i + 0.5) / length)
            v = max(-1.0, min(1.0, v))
            if bits == 8:
                frame = bytes([round(v * 127) + 128]) * channels
            else:
                frame = struct.pack("<h", round(v * 32767)) * channels
            samples += frame
        sign = -sign
    block_align = channels * bits // 8
    fmt = struct.pack("<HHIIHH", 1, channels, rate, rate * block_align,
                      block_align, bits)
    body = (b"WAVE" + b"fmt " + struct.pack("<I", len(fmt)) + fmt + b"data"
            + struct.pack("<I", len(samples)) + bytes(samples))
    return b"RIFF" + struct.pack("<I", len(body)) + body


def hello_program(text: str) -> bytes:
    return basic_program([print_line(10, text)])


def build_all(text: str = "UEF TAPE LOADED") -> dict[str, bytes]:
    """The fixture tapes, by file name."""
    prog = hello_program(text)
    blocks = cfs_blocks("HELLO", 0xFFFF1900, 0xFFFF801F, prog)
    tone = [b"\x55"]
    return {
        "tone_byte.uef": uef(tone, lead=48, tail=0),
        "tone_byte_gz.uef": gz(uef(tone, lead=48, tail=0)),
        "tone_byte.csw": csw(tone, lead=48, tail=0),
        "hello.uef": uef(blocks),
        "hello_gz.uef": gz(uef(blocks)),
        "hello_300.uef": uef(blocks, baud=300, lead=2400),
        "hello_v1.csw": csw(blocks),
        "hello_v2z.csw": csw(blocks, version=2, compress=True),
        "hello_300.csw": csw(blocks, baud=300),
        "hello_22k.wav": wav(blocks),
        "hello_44k.wav": wav(blocks, rate=44100),
        "hello_8bit.wav": wav(blocks, bits=8),
        "hello_inverted.wav": wav(blocks, invert=True),
        "hello_quiet.wav": wav(blocks, amp=0.03),
        "hello_dc.wav": wav(blocks, amp=0.3, offset=0.45),
        "hello_stereo.wav": wav(blocks, channels=2),
        "hello_300.wav": wav(blocks, baud=300),
    }


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=pathlib.Path)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    for name, data in build_all().items():
        (args.output / name).write_bytes(data)


if __name__ == "__main__":
    main()
