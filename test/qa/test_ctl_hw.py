#!/usr/bin/env python3
"""The hw command: hardware registers, read only, against the host server."""

from __future__ import annotations

import unittest

import test_ctl

SERVER = test_ctl.SERVER


def parse(lines: list[str]) -> dict[str, int]:
    return {k: int(v, 16) for k, v in (l.split("=") for l in lines)}


@unittest.skipUnless(SERVER.exists(), "build/ctl-host-server not built")
class HardwareTests(unittest.TestCase):
    start = test_ctl.ControlTests.start
    stop = staticmethod(test_ctl.ControlTests.stop)
    client = test_ctl.ControlTests.client

    def test_bbc_groups(self) -> None:
        port, _ = self.start()
        c = self.client(port)
        self.assertEqual(c.ask("hello").count("hw"), 1)
        c.sock.sendall(b"hw\n")
        every = parse(c.data())
        for key in ("sysvia.ier", "uservia.acr", "crtc.r12", "crtc.r17",
                    "ula.control", "ula.p15", "paging.romsel", "paging.s15"):
            self.assertIn(key, every)
        c.sock.sendall(b"hw crtc\n")
        crtc = parse(c.data())
        self.assertTrue(all(k.startswith("crtc.") for k in crtc))
        self.assertEqual(len(crtc), 19)
        c.sock.sendall(b"hw via\n")
        self.assertEqual({k.split(".")[0] for k in parse(c.data())}, {"sysvia", "uservia"})

    def test_reads_do_not_change_state(self) -> None:
        port, _ = self.start()
        c = self.client(port)
        self.assertEqual(c.ask("pause"), "ok")
        c.ask("wait 500")
        c.sock.sendall(b"hw all\n")
        first = parse(c.data())
        c.sock.sendall(b"hw all\n")
        self.assertEqual(parse(c.data()), first)

    def test_electron_and_errors(self) -> None:
        port, _ = self.start("--electron")
        c = self.client(port)
        c.sock.sendall(b"hw ula\n")
        ula = parse(c.data())
        self.assertIn("ula.mode", ula)
        self.assertIn("ula.p7", ula)
        c.sock.sendall(b"hw paging\n")
        self.assertIn("paging.rompage", parse(c.data()))
        c.sock.sendall(b"hw crtc\n")
        self.assertEqual(c.data(), [])
        self.assertTrue(c.ask("hw bogus").startswith("err 2"))
        self.assertTrue(c.ask("hw ula extra").startswith("err 2"))


if __name__ == "__main__":
    unittest.main()
