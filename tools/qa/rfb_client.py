#!/usr/bin/env python3
"""Minimal RFB (VNC) client for driving the emulator's remote display."""

from __future__ import annotations

import socket
import struct
import time
from typing import Callable, Optional

_IP = [
    58, 50, 42, 34, 26, 18, 10, 2, 60, 52, 44, 36, 28, 20, 12, 4,
    62, 54, 46, 38, 30, 22, 14, 6, 64, 56, 48, 40, 32, 24, 16, 8,
    57, 49, 41, 33, 25, 17, 9, 1, 59, 51, 43, 35, 27, 19, 11, 3,
    61, 53, 45, 37, 29, 21, 13, 5, 63, 55, 47, 39, 31, 23, 15, 7,
]
_FP = [
    40, 8, 48, 16, 56, 24, 64, 32, 39, 7, 47, 15, 55, 23, 63, 31,
    38, 6, 46, 14, 54, 22, 62, 30, 37, 5, 45, 13, 53, 21, 61, 29,
    36, 4, 44, 12, 52, 20, 60, 28, 35, 3, 43, 11, 51, 19, 59, 27,
    34, 2, 42, 10, 50, 18, 58, 26, 33, 1, 41, 9, 49, 17, 57, 25,
]
_E = [
    32, 1, 2, 3, 4, 5, 4, 5, 6, 7, 8, 9, 8, 9, 10, 11, 12, 13,
    12, 13, 14, 15, 16, 17, 16, 17, 18, 19, 20, 21, 20, 21, 22, 23, 24, 25,
    24, 25, 26, 27, 28, 29, 28, 29, 30, 31, 32, 1,
]
_P = [
    16, 7, 20, 21, 29, 12, 28, 17, 1, 15, 23, 26, 5, 18, 31, 10,
    2, 8, 24, 14, 32, 27, 3, 9, 19, 13, 30, 6, 22, 11, 4, 25,
]
_PC1 = [
    57, 49, 41, 33, 25, 17, 9, 1, 58, 50, 42, 34, 26, 18,
    10, 2, 59, 51, 43, 35, 27, 19, 11, 3, 60, 52, 44, 36,
    63, 55, 47, 39, 31, 23, 15, 7, 62, 54, 46, 38, 30, 22,
    14, 6, 61, 53, 45, 37, 29, 21, 13, 5, 28, 20, 12, 4,
]
_PC2 = [
    14, 17, 11, 24, 1, 5, 3, 28, 15, 6, 21, 10,
    23, 19, 12, 4, 26, 8, 16, 7, 27, 20, 13, 2,
    41, 52, 31, 37, 47, 55, 30, 40, 51, 45, 33, 48,
    44, 49, 39, 56, 34, 53, 46, 42, 50, 36, 29, 32,
]
_SHIFTS = [1, 1, 2, 2, 2, 2, 2, 2, 1, 2, 2, 2, 2, 2, 2, 1]
_S = [
    [14, 4, 13, 1, 2, 15, 11, 8, 3, 10, 6, 12, 5, 9, 0, 7,
     0, 15, 7, 4, 14, 2, 13, 1, 10, 6, 12, 11, 9, 5, 3, 8,
     4, 1, 14, 8, 13, 6, 2, 11, 15, 12, 9, 7, 3, 10, 5, 0,
     15, 12, 8, 2, 4, 9, 1, 7, 5, 11, 3, 14, 10, 0, 6, 13],
    [15, 1, 8, 14, 6, 11, 3, 4, 9, 7, 2, 13, 12, 0, 5, 10,
     3, 13, 4, 7, 15, 2, 8, 14, 12, 0, 1, 10, 6, 9, 11, 5,
     0, 14, 7, 11, 10, 4, 13, 1, 5, 8, 12, 6, 9, 3, 2, 15,
     13, 8, 10, 1, 3, 15, 4, 2, 11, 6, 7, 12, 0, 5, 14, 9],
    [10, 0, 9, 14, 6, 3, 15, 5, 1, 13, 12, 7, 11, 4, 2, 8,
     13, 7, 0, 9, 3, 4, 6, 10, 2, 8, 5, 14, 12, 11, 15, 1,
     13, 6, 4, 9, 8, 15, 3, 0, 11, 1, 2, 12, 5, 10, 14, 7,
     1, 10, 13, 0, 6, 9, 8, 7, 4, 15, 14, 3, 11, 5, 2, 12],
    [7, 13, 14, 3, 0, 6, 9, 10, 1, 2, 8, 5, 11, 12, 4, 15,
     13, 8, 11, 5, 6, 15, 0, 3, 4, 7, 2, 12, 1, 10, 14, 9,
     10, 6, 9, 0, 12, 11, 7, 13, 15, 1, 3, 14, 5, 2, 8, 4,
     3, 15, 0, 6, 10, 1, 13, 8, 9, 4, 5, 11, 12, 7, 2, 14],
    [2, 12, 4, 1, 7, 10, 11, 6, 8, 5, 3, 15, 13, 0, 14, 9,
     14, 11, 2, 12, 4, 7, 13, 1, 5, 0, 15, 10, 3, 9, 8, 6,
     4, 2, 1, 11, 10, 13, 7, 8, 15, 9, 12, 5, 6, 3, 0, 14,
     11, 8, 12, 7, 1, 14, 2, 13, 6, 15, 0, 9, 10, 4, 5, 3],
    [12, 1, 10, 15, 9, 2, 6, 8, 0, 13, 3, 4, 14, 7, 5, 11,
     10, 15, 4, 2, 7, 12, 9, 5, 6, 1, 13, 14, 0, 11, 3, 8,
     9, 14, 15, 5, 2, 8, 12, 3, 7, 0, 4, 10, 1, 13, 11, 6,
     4, 3, 2, 12, 9, 5, 15, 10, 11, 14, 1, 7, 6, 0, 8, 13],
    [4, 11, 2, 14, 15, 0, 8, 13, 3, 12, 9, 7, 5, 10, 6, 1,
     13, 0, 11, 7, 4, 9, 1, 10, 14, 3, 5, 12, 2, 15, 8, 6,
     1, 4, 11, 13, 12, 3, 7, 14, 10, 15, 6, 8, 0, 5, 9, 2,
     6, 11, 13, 8, 1, 4, 10, 7, 9, 5, 0, 15, 14, 2, 3, 12],
    [13, 2, 8, 4, 6, 15, 11, 1, 10, 9, 3, 14, 5, 0, 12, 7,
     1, 15, 13, 8, 10, 3, 7, 4, 12, 5, 6, 11, 0, 14, 9, 2,
     7, 11, 4, 1, 9, 12, 14, 2, 0, 6, 10, 13, 15, 3, 5, 8,
     2, 1, 14, 7, 4, 10, 8, 13, 15, 12, 9, 0, 3, 5, 6, 11],
]


def _bits(data: bytes) -> list[int]:
    return [(b >> (7 - i)) & 1 for b in data for i in range(8)]


def _bytes(bits: list[int]) -> bytes:
    return bytes(
        sum(bit << (7 - j) for j, bit in enumerate(bits[i:i + 8]))
        for i in range(0, len(bits), 8)
    )


def des_encrypt_block(key: bytes, block: bytes) -> bytes:
    """Encrypt one 8-byte block with a standard DES key."""
    kb = _bits(key)
    cd = [kb[i - 1] for i in _PC1]
    c, d = cd[:28], cd[28:]
    subkeys = []
    for n in _SHIFTS:
        c, d = c[n:] + c[:n], d[n:] + d[:n]
        merged = c + d
        subkeys.append([merged[i - 1] for i in _PC2])
    state = [_bits(block)[i - 1] for i in _IP]
    left, right = state[:32], state[32:]
    for sub in subkeys:
        expanded = [right[i - 1] ^ k for i, k in zip(_E, sub)]
        mixed: list[int] = []
        for box in range(8):
            x = expanded[box * 6:box * 6 + 6]
            row = (x[0] << 1) | x[5]
            col = (x[1] << 3) | (x[2] << 2) | (x[3] << 1) | x[4]
            v = _S[box][row * 16 + col]
            mixed += [(v >> (3 - j)) & 1 for j in range(4)]
        f = [mixed[i - 1] for i in _P]
        left, right = right, [a ^ b for a, b in zip(left, f)]
    joined = right + left
    return _bytes([joined[i - 1] for i in _FP])


def vnc_response(password: str, challenge: bytes) -> bytes:
    """The VNC authentication response to a 16-byte challenge."""
    raw = password.encode("latin-1")[:8].ljust(8, b"\0")
    key = bytes(int(f"{b:08b}"[::-1], 2) for b in raw)
    return (des_encrypt_block(key, challenge[:8]) +
            des_encrypt_block(key, challenge[8:16]))


class RFBError(Exception):
    pass


class RFBClient:
    """Protocol 3.8 client with a 32 bpp 0xRRGGBB framebuffer."""

    def __init__(self, host: str, port: int, password: Optional[str] = None,
                 timeout: float = 10.0) -> None:
        self.host = host
        self.port = port
        self.password = password
        self.timeout = timeout
        self.sock: Optional[socket.socket] = None
        self.width = 0
        self.height = 0
        self.name = ""
        self.framebuffer = bytearray()
        self.server_cut_text = b""

    # Transport

    def _read(self, n: int) -> bytes:
        assert self.sock is not None
        data = bytearray()
        while len(data) < n:
            chunk = self.sock.recv(n - len(data))
            if not chunk:
                raise RFBError("connection closed")
            data += chunk
        return bytes(data)

    def _send(self, data: bytes) -> None:
        assert self.sock is not None
        self.sock.sendall(data)

    # Handshake

    def connect(self) -> None:
        self.sock = socket.create_connection((self.host, self.port),
                                             self.timeout)
        self.sock.settimeout(self.timeout)
        version = self._read(12)
        if not version.startswith(b"RFB 003."):
            raise RFBError(f"bad server version {version!r}")
        self._send(b"RFB 003.008\n")
        count = self._read(1)[0]
        if count == 0:
            raise RFBError(self._read_string())
        types = self._read(count)
        if self.password is None:
            if 1 not in types:
                raise RFBError("server requires a password")
            self._send(b"\x01")
        else:
            if 2 not in types:
                raise RFBError("server offers no password authentication")
            self._send(b"\x02")
            challenge = self._read(16)
            self._send(vnc_response(self.password, challenge))
        if struct.unpack(">I", self._read(4))[0] != 0:
            raise RFBError("authentication failed: " + self._read_string())
        self._send(b"\x01")
        self.width, self.height = struct.unpack(">HH", self._read(4))
        self._read(16)
        self.name = self._read_string()
        self.framebuffer = bytearray(self.width * self.height * 4)
        self.set_pixel_format()
        self.set_encodings([5, 0])

    def _read_string(self) -> str:
        n = struct.unpack(">I", self._read(4))[0]
        return self._read(n).decode("latin-1")

    def close(self) -> None:
        if self.sock is not None:
            try:
                self.sock.close()
            finally:
                self.sock = None

    # Client messages

    def set_pixel_format(self) -> None:
        """32 bpp, depth 24, little endian, 0xRRGGBB."""
        self._send(struct.pack(">BxxxBBBBHHHBBBxxx", 0, 32, 24, 0, 1,
                               255, 255, 255, 16, 8, 0))

    def set_encodings(self, encodings: list[int]) -> None:
        self._send(struct.pack(">BxH", 2, len(encodings)) +
                   b"".join(struct.pack(">i", e) for e in encodings))

    def request(self, incremental: bool = False) -> None:
        self._send(struct.pack(">BBHHHH", 3, 1 if incremental else 0,
                               0, 0, self.width, self.height))

    def key(self, keysym: int, down: bool) -> None:
        self._send(struct.pack(">BBxxI", 4, 1 if down else 0, keysym))

    def tap(self, keysym: int) -> None:
        self.key(keysym, True)
        self.key(keysym, False)

    def type_text(self, text: str) -> None:
        for ch in text:
            code = ord(ch)
            if ch in "\r\n":
                code = 0xFF0D
            elif ch == "\t":
                code = 0xFF09
            elif ch == "\b":
                code = 0xFF08
            elif code > 255:
                raise ValueError(f"cannot type {ch!r}")
            self.tap(code)

    def cut_text(self, text: str) -> None:
        data = text.encode("latin-1")
        self._send(struct.pack(">BxxxI", 6, len(data)) + data)

    # Server messages

    def read_update(self) -> int:
        """Read server messages up to and including one framebuffer update.
        Returns the number of rectangles it held."""
        while True:
            kind = self._read(1)[0]
            if kind == 0:
                rects = struct.unpack(">xH", self._read(3))[0]
                for _ in range(rects):
                    self._read_rect()
                return rects
            if kind == 1:
                _, count = struct.unpack(">xHH", self._read(5))
                self._read(6 * count)
            elif kind == 2:
                continue
            elif kind == 3:
                n = struct.unpack(">xxxI", self._read(7))[0]
                self.server_cut_text = self._read(n)
            else:
                raise RFBError(f"unknown server message {kind}")

    def _read_rect(self) -> None:
        x, y, w, h, enc = struct.unpack(">HHHHi", self._read(12))
        if enc == 0:
            data = self._read(w * h * 4)
            for row in range(h):
                at = ((y + row) * self.width + x) * 4
                self.framebuffer[at:at + w * 4] = data[row * w * 4:
                                                       (row + 1) * w * 4]
        elif enc == 5:
            self._read_hextile(x, y, w, h)
        else:
            raise RFBError(f"unsupported encoding {enc}")

    def _fill(self, x: int, y: int, w: int, h: int, colour: bytes) -> None:
        row = colour * w
        for r in range(y, y + h):
            at = (r * self.width + x) * 4
            self.framebuffer[at:at + w * 4] = row

    def _read_hextile(self, rx: int, ry: int, rw: int, rh: int) -> None:
        bg = fg = b"\0\0\0\0"
        for ty in range(ry, ry + rh, 16):
            th = min(16, ry + rh - ty)
            for tx in range(rx, rx + rw, 16):
                tw = min(16, rx + rw - tx)
                flags = self._read(1)[0]
                if flags & 1:
                    data = self._read(tw * th * 4)
                    for row in range(th):
                        at = ((ty + row) * self.width + tx) * 4
                        self.framebuffer[at:at + tw * 4] = \
                            data[row * tw * 4:(row + 1) * tw * 4]
                    continue
                if flags & 2:
                    bg = self._read(4)
                if flags & 4:
                    fg = self._read(4)
                self._fill(tx, ty, tw, th, bg)
                if flags & 8:
                    count = self._read(1)[0]
                    for _ in range(count):
                        colour = self._read(4) if flags & 16 else fg
                        xy, wh = self._read(2)
                        self._fill(tx + (xy >> 4), ty + (xy & 15),
                                   (wh >> 4) + 1, (wh & 15) + 1, colour)

    def pixel(self, x: int, y: int) -> int:
        at = (y * self.width + x) * 4
        return int.from_bytes(self.framebuffer[at:at + 3], "little")

    def wait_for(self, predicate: Callable[["RFBClient"], bool],
                 timeout: float = 10.0) -> bool:
        """Request updates until predicate(client) holds or time runs out."""
        deadline = time.monotonic() + timeout
        self.request(False)
        while True:
            try:
                self.read_update()
            except socket.timeout:
                return False
            if predicate(self):
                return True
            if time.monotonic() >= deadline:
                return False
            self.request(True)
