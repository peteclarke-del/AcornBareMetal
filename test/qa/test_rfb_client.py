#!/usr/bin/env python3
"""Tests for the RFB client against the host test server."""

from __future__ import annotations

import pathlib
import select
import socket
import subprocess
import sys
import time
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "tools" / "qa"))

import rfb_client  # noqa: E402

SERVER = REPO_ROOT / "build" / "rfb-host-server"


def free_port() -> int:
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def palette_colour(i: int) -> int:
    return ((i * 17) << 16) | ((255 - i * 17) << 8) | (i * 8)


class DesTests(unittest.TestCase):
    def test_standard_vector(self) -> None:
        out = rfb_client.des_encrypt_block(
            bytes.fromhex("133457799BBCDFF1"), bytes.fromhex("0123456789ABCDEF"))
        self.assertEqual(out.hex().upper(), "85E813540F0AB405")

    def test_vnc_response(self) -> None:
        out = rfb_client.vnc_response("secret", bytes(range(16)))
        self.assertEqual(out.hex(), "ee22539f33a5983ec12f9c2edbc995dd")


@unittest.skipUnless(SERVER.exists(), "build/rfb-host-server not built")
class HostServerTests(unittest.TestCase):
    def start(self, password: str | None = None) -> tuple[subprocess.Popen, int]:
        port = free_port()
        args = [str(SERVER), str(port)] + ([password] if password else [])
        proc = subprocess.Popen(args, stdout=subprocess.PIPE, text=True)
        self.addCleanup(self.stop, proc)
        return proc, port

    @staticmethod
    def stop(proc: subprocess.Popen) -> None:
        if proc.poll() is None:
            proc.kill()
        proc.wait(timeout=5)
        if proc.stdout:
            proc.stdout.close()

    def connect(self, port: int, password: str | None = None) -> rfb_client.RFBClient:
        deadline = time.monotonic() + 5
        while True:
            client = rfb_client.RFBClient("127.0.0.1", port, password, timeout=5)
            try:
                client.connect()
            except ConnectionRefusedError:
                client.close()
                if time.monotonic() > deadline:
                    raise
                time.sleep(0.05)
                continue
            except rfb_client.RFBError:
                client.close()
                raise
            self.addCleanup(client.close)
            return client

    def check_login(self, password: str | None) -> None:
        proc, port = self.start(password)
        client = self.connect(port, password)
        self.assertEqual((client.width, client.height), (100, 70))
        self.assertEqual(client.name, "host test")
        self.assertTrue(client.wait_for(lambda c: c.pixel(0, 0) == palette_colour(0)))
        self.assertEqual(client.pixel(25, 5), palette_colour(1))
        self.assertEqual(client.pixel(99, 69), palette_colour((4 + 6) % 16))
        client.tap(ord("e"))
        want = palette_colour(ord("e") % 16)
        self.assertTrue(client.wait_for(
            lambda c: c.pixel(0, 0) == want and c.pixel(99, 69) == want))
        client.cut_text("hello")
        ready, _, _ = select.select([proc.stdout], [], [], 10)
        self.assertTrue(ready, "the server never reported the pasted text")
        self.assertEqual(proc.stdout.readline().strip(), "text:hello")
        client.close()
        proc.wait(timeout=5)

    def test_no_password(self) -> None:
        self.check_login(None)

    def test_password(self) -> None:
        self.check_login("secret")

    def test_wrong_password(self) -> None:
        _, port = self.start("secret")
        with self.assertRaises(rfb_client.RFBError) as ctx:
            self.connect(port, "wrong")
        self.assertIn("authentication failed", str(ctx.exception))


if __name__ == "__main__":
    unittest.main()
