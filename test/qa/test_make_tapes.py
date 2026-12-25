#!/usr/bin/env python3
"""Tests for tools/make_tapes.py."""

import gzip
import pathlib
import struct
import sys
import unittest
import zlib

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "tools"))

import make_tapes  # noqa: E402


def uef_chunks(data):
    assert data[:10] == b"UEF File!\x00"
    pos = 12
    out = []
    while pos < len(data):
        chunk_id, length = struct.unpack_from("<HI", data, pos)
        out.append((chunk_id, data[pos + 6:pos + 6 + length]))
        pos += 6 + length
    assert pos == len(data)
    return out


class MakeTapesTest(unittest.TestCase):
    def test_block_layout_and_crc(self):
        data = make_tapes.hello_program("HI")
        (block,) = make_tapes.cfs_blocks("HELLO", 0x1900, 0x801F, data)
        self.assertEqual(block[0], 0x2A)
        header_end = 1 + 6 + 8 + 4 + 1 + 4
        header = block[1:header_end]
        self.assertEqual(block[header_end:header_end + 2],
                         make_tapes.crc16(header).to_bytes(2, "big"))
        self.assertEqual(header[6:14], struct.pack("<II", 0x1900, 0x801F))
        self.assertEqual(header[6 + 8 + 4], 0x80)
        self.assertEqual(block[-2:], make_tapes.crc16(data).to_bytes(2, "big"))

    def test_long_file_splits_and_flags_last(self):
        blocks = make_tapes.cfs_blocks("BIG", 0, 0, bytes(600))
        self.assertEqual(len(blocks), 3)
        flags = [b[1 + 4 + 8 + 4] for b in blocks]
        self.assertEqual(flags, [0x00, 0x00, 0x80])

    def test_crc_check_value(self):
        self.assertEqual(make_tapes.crc16(b"123456789"), 0x31C3)

    def test_uef_chunks(self):
        blocks = make_tapes.cfs_blocks("A", 0, 0, b"xy")
        chunks = uef_chunks(make_tapes.uef(blocks, baud=300))
        ids = [c[0] for c in chunks]
        self.assertEqual(ids, [0x0000, 0x0117, 0x0110, 0x0100, 0x0110])
        self.assertEqual(chunks[1][1], struct.pack("<H", 300))
        self.assertEqual(chunks[3][1], blocks[0])

    def test_gzip_wraps_the_same_bytes(self):
        tapes = make_tapes.build_all()
        self.assertEqual(gzip.decompress(tapes["hello_gz.uef"]),
                         tapes["hello.uef"])
        self.assertEqual(gzip.decompress(tapes["tone_byte_gz.uef"]),
                         tapes["tone_byte.uef"])

    def test_csw_headers(self):
        tapes = make_tapes.build_all()
        v1 = tapes["hello_v1.csw"]
        self.assertEqual(v1[:23], b"Compressed Square Wave\x1a")
        self.assertEqual(struct.unpack_from("<HB", v1, 25), (44100, 1))
        v2 = tapes["hello_v2z.csw"]
        rate, pulses, comp = struct.unpack_from("<IIB", v2, 25)
        self.assertEqual((rate, comp), (44100, 2))
        body = zlib.decompress(v2[0x34:])
        count = 0
        pos = 0
        while pos < len(body):
            pos += 5 if body[pos] == 0 else 1
            count += 1
        self.assertEqual(count, pulses)

    def test_csw_length_matches_uef_length(self):
        blocks = make_tapes.cfs_blocks("A", 0, 0, b"xy")
        halves = make_tapes._halves(blocks, 1200, 2400, 600, 600)
        seconds = sum(halves)
        csw = make_tapes.csw(blocks, rate=44100)
        body = csw[0x20:]
        samples = 0
        pos = 0
        while pos < len(body):
            if body[pos] == 0:
                samples += struct.unpack_from("<I", body, pos + 1)[0]
                pos += 5
            else:
                samples += body[pos]
                pos += 1
        self.assertAlmostEqual(samples / 44100, seconds, delta=1 / 44100)


if __name__ == "__main__":
    unittest.main()
