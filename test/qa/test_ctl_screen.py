"""Screen capture over the control port, against the host test server."""

from __future__ import annotations

import struct
import unittest
import zlib

from hostserver import HostServerCase

import acorn_ctl  # noqa: E402


def read_ppm(data: bytes) -> tuple[int, int, bytes]:
    magic, size, depth, body = data.split(b"\n", 3)
    assert magic == b"P6" and depth == b"255"
    w, h = (int(v) for v in size.split())
    return w, h, body


def read_png(data: bytes) -> tuple[int, int, bytes]:
    """Width, height and RGB rows of a PNG, checking every chunk's CRC."""
    assert data[:8] == b"\x89PNG\r\n\x1a\n"
    pos = 8
    idat = b""
    w = h = 0
    seen = []
    while pos < len(data):
        length, kind = struct.unpack(">I4s", data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + length]
        (crc,) = struct.unpack(">I", data[pos + 8 + length:pos + 12 + length])
        assert crc == zlib.crc32(kind + body), kind
        seen.append(kind)
        if kind == b"IHDR":
            w, h = struct.unpack(">II", body[:8])
            assert body[8:] == bytes([8, 2, 0, 0, 0])
        elif kind == b"IDAT":
            idat += body
        pos += 12 + length
    assert seen == [b"IHDR", b"IDAT", b"IEND"], seen
    raw = zlib.decompress(idat)
    stride = 1 + 3 * w
    assert len(raw) == stride * h
    rows = b"".join(raw[y * stride + 1:(y + 1) * stride] for y in range(h))
    assert all(raw[y * stride] == 0 for y in range(h))
    return w, h, rows


class ScreenTests(HostServerCase):
    def test_ppm_and_png_agree(self) -> None:
        c = self.start()
        self.show_mode0(c)
        ppm = c.payload("screen", "shot", "frame", "ppm")
        png = c.payload("screen", "shot", "frame", "png")
        w, h, rgb = read_ppm(ppm)
        self.assertGreaterEqual(w, 320)
        self.assertGreaterEqual(h, 200)
        self.assertEqual(len(rgb), w * h * 3)
        self.assertEqual(w, 640)
        self.assertIn(b"\xff", rgb)
        self.assertIn(b"\x00", rgb)
        self.assertEqual(read_png(png), (w, h, rgb))

    def test_head_names_the_image(self) -> None:
        c = self.start()
        self.show_mode0(c)
        head = c.command("screen", "shot")
        fields = acorn_ctl.fields(head)
        size = int(head.split()[1])
        body = c.exact(size)
        c.exact(1)
        self.assertEqual(fields["fmt"], "ppm")
        w, h, _ = read_ppm(body)
        self.assertEqual((int(fields["w"]), int(fields["h"])), (w, h))
        self.assertEqual(c.command("ping"), "ok")

    def test_bad_arguments_and_unsupported(self) -> None:
        c = self.start()
        with self.assertRaises(acorn_ctl.CtlError) as e:
            c.command("screen", "shot", "bmp")
        self.assertEqual(e.exception.code, 2)
        with self.assertRaises(acorn_ctl.CtlError) as e:
            c.command("screen", "shot", "display")
        self.assertEqual(e.exception.code, 13)
        with self.assertRaises(acorn_ctl.CtlError):
            c.command("screen")
        self.assertEqual(c.command("ping"), "ok")

    def test_text_of_a_teletext_screen(self) -> None:
        c = self.start()
        c.pause_now()
        c.poke("FE20", bytes([0x4B]))
        c.mem_load("7C00", b"HELLO")
        c.mem_load("7C28", b"WORLD")
        lines = c.screen_text().split("\n")
        self.assertEqual(lines[0], "HELLO")
        self.assertEqual(lines[1], "WORLD")
        self.assertEqual(c.command("ping"), "ok")

    def test_waits(self) -> None:
        c = self.start()
        c.pause_now()
        c.poke("FE20", bytes([0x4B]))
        c.mem_load("7C00", b"HELLO")
        c.wait_text("HELLO", 1000)
        with self.assertRaises(acorn_ctl.CtlError) as e:
            c.wait_text("NOPE", 200)
        self.assertEqual(e.exception.code, 14)
        c.wait_idle(500)
        with self.assertRaises(acorn_ctl.CtlError) as e:
            c.wait_fields(3, 300)  # paused: no fields run
        self.assertEqual(e.exception.code, 14)
        c.resume_quiet()
        c.wait_fields(3, 3000)
        c.pause_now()
        self.assertEqual(c.command("ping"), "ok")

    def test_needs_login(self) -> None:
        c = self.start("--password", "swordfish1")
        with self.assertRaises(acorn_ctl.CtlError) as e:
            c.command("screen", "shot")
        self.assertEqual(e.exception.code, 11)
        with self.assertRaises(acorn_ctl.CtlError) as e:
            c.command("screen", "text")
        self.assertEqual(e.exception.code, 11)


if __name__ == "__main__":
    unittest.main()
