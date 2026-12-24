#!/usr/bin/env python3
"""Control protocol tests against the host server (build/ctl-host-server)."""

from __future__ import annotations

import hmac
import pathlib
import shutil
import socket
import subprocess
import tempfile
import time
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
SERVER = REPO_ROOT / "build" / "ctl-host-server"


def free_port() -> int:
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


class Client:
    def __init__(self, port: int) -> None:
        self.sock = socket.create_connection(("127.0.0.1", port), timeout=5)
        self.buf = b""

    def data(self) -> list[str]:
        """Read a `data N` payload and return its lines."""
        head = self.line()
        assert head.startswith("data "), head
        size = int(head.split()[1])
        while len(self.buf) < size + 1:
            self.buf += self.sock.recv(4096)
        text, self.buf = self.buf[:size], self.buf[size + 1:]
        return text.decode().splitlines()

    def line(self) -> str:
        while b"\n" not in self.buf:
            data = self.sock.recv(4096)
            if not data:
                raise EOFError("connection closed")
            self.buf += data
        text, self.buf = self.buf.split(b"\n", 1)
        return text.decode()

    def ask(self, command: str) -> str:
        self.sock.sendall(command.encode() + b"\n")
        return self.line()

    def close(self) -> None:
        self.sock.close()


@unittest.skipUnless(SERVER.exists(), "build/ctl-host-server not built")
class ControlTests(unittest.TestCase):
    def start(self, *extra: str) -> tuple[int, pathlib.Path]:
        port = free_port()
        root = pathlib.Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, root, True)
        proc = subprocess.Popen([str(SERVER), str(port), str(root), *extra],
                                stdout=subprocess.DEVNULL)
        self.addCleanup(self.stop, proc)
        for _ in range(100):
            try:
                socket.create_connection(("127.0.0.1", port), timeout=0.2).close()
                break
            except OSError:
                time.sleep(0.05)
        return port, root

    @staticmethod
    def stop(proc: subprocess.Popen) -> None:
        proc.kill()
        proc.wait(timeout=5)

    def client(self, port: int) -> Client:
        c = Client(port)
        self.addCleanup(c.close)
        return c

    def test_hello_and_session(self) -> None:
        port, _ = self.start()
        c = self.client(port)
        reply = c.ask("hello")
        self.assertTrue(reply.startswith("ok name=acorn-pi proto=1 "), reply)
        self.assertIn("machine=modelb", reply)
        self.assertIn("auth=open", reply)
        self.assertEqual(c.ask("ping"), "ok")
        self.assertEqual(c.ask("nosuch"), "err 1 unknown command")
        self.assertEqual(c.ask("quit"), "ok")

    def test_password_gate(self) -> None:
        port, _ = self.start("--password", "secret")
        c = self.client(port)
        self.assertIn("auth=required", c.ask("hello"))
        self.assertEqual(c.ask("regs"), "err 11 auth required")
        self.assertEqual(c.ask("auth " + "0" * 64), "err 11 login failed")
        nonce = "00112233445566778899aabbccddeeff"
        mac = hmac.new(b"secret", nonce.encode(), "sha256").hexdigest()
        self.assertEqual(c.ask("auth " + mac), "ok")
        self.assertTrue(c.ask("regs").split()[0])

    def test_registers_and_memory(self) -> None:
        port, _ = self.start()
        c = self.client(port)
        time.sleep(0.2)
        regs = c.ask("regs").split()
        self.assertEqual(len(regs), 5)
        self.assertTrue(0xC000 <= int(regs[0], 16) < 0xC010, regs)
        full = c.ask("regs full")
        self.assertTrue(full.startswith("ok pc="), full)
        self.assertEqual(c.ask("poke 3000 DE AD BE EF"), "ok")
        self.assertEqual(c.ask("peek 3000 4"), "DEADBEEF")
        self.assertEqual(c.ask("peek ram:3001 2"), "ADBE")
        self.assertEqual(c.ask("peek 3000 5000"), "err 4 too long")
        # The OS counts into &70, so two reads differ.
        a = c.ask("peek 70 1")
        time.sleep(0.1)
        self.assertNotEqual(c.ask("peek 70 1"), a)
        self.assertEqual(c.ask("peek mos:0 3"), "A200E8")
        self.assertEqual(c.ask("peek C000 3"), "A200E8")

    def test_watch(self) -> None:
        port, _ = self.start()
        c = self.client(port)
        self.assertEqual(c.ask("watch 70"), "ok")
        time.sleep(0.2)
        reply = c.ask("watched").split()
        self.assertGreater(int(reply[0]), 0)
        self.assertEqual(len(reply) - 1, 8)
        addr, pc, _ = reply[1].split(":")
        self.assertEqual((addr, pc), ("0070", "C003"))

    def test_key_and_shot(self) -> None:
        port, root = self.start()
        c = self.client(port)
        self.assertEqual(c.ask("key 1 1"), "ok")
        self.assertEqual(c.ask("key 1 0"), "ok")
        self.assertEqual(c.ask("shot a.bmp"), "ok")
        data = (root / "a.bmp").read_bytes()
        self.assertEqual(data[:2], b"BM")
        self.assertEqual(int.from_bytes(data[2:6], "little"), len(data))
        self.assertEqual(c.ask("shot ../x.bmp"), "err 10 refused")

    def test_pause_step_resume(self) -> None:
        for extra in ((), ("--electron",)):
            port, _ = self.start(*extra)
            a, b = self.client(port), self.client(port)
            self.assertEqual(a.ask("events on"), "ok")
            self.assertEqual(a.ask("step"), "err 5 not paused")
            self.assertEqual(a.ask("pause"), "ok")
            stopped = a.line()
            self.assertTrue(stopped.startswith("! stopped reason=pause pc="), stopped)
            self.assertEqual(b.ask("status").split()[2], "state=paused")
            pc = a.ask("regs").split()[0]
            self.assertEqual(a.ask("step"), "ok")
            self.assertEqual(a.line(), "! resumed")
            self.assertTrue(a.line().startswith("! stopped reason=step"))
            self.assertNotEqual(a.ask("regs").split()[0], pc)
            # The machine stays where it stopped.
            before = a.ask("regs full")
            time.sleep(0.15)
            self.assertEqual(a.ask("regs full"), before)
            self.assertEqual(a.ask("step 3"), "ok")
            a.line()
            self.assertIn("reason=step", a.line())
            self.assertEqual(a.ask("run C005"), "ok")
            a.line()
            self.assertIn("reason=bp pc=C005", a.line())
            self.assertEqual(a.ask("resume"), "ok")
            self.assertEqual(a.line(), "! resumed")
            self.assertEqual(b.ask("status").split()[2], "state=running")

    def test_breakpoint_and_registers(self) -> None:
        for extra in ((), ("--electron",)):
            loop = "C005"
            port, _ = self.start(*extra)
            c = self.client(port)
            self.assertEqual(c.ask("events on"), "ok")
            self.assertEqual(c.ask("pause"), "ok")
            c.line()
            self.assertEqual(c.ask(f"bp add {loop} if @70 == 5"), "ok id=1")
            self.assertEqual(c.ask("resume"), "ok")
            self.assertEqual(c.line(), "! resumed")
            stop = c.line()
            self.assertIn(f"reason=bp pc={loop} id=1", stop)
            self.assertEqual(c.ask("peek 70 1"), "05")
            self.assertEqual(c.ask("eval @70 + 1"), "ok value=6")
            c.sock.sendall(b"bp list\n")
            self.assertEqual(c.data()[0].split()[:2], ["id=1", f"addr={loop}"])
            self.assertEqual(c.ask("reg X 7"), "ok")
            self.assertEqual(c.ask("regs").split()[2], "07")
            self.assertEqual(c.ask("reg PC C002"), "ok")
            self.assertEqual(c.ask("regs").split()[0], "C002")
            self.assertEqual(c.ask("bp del all"), "ok")
            c.sock.sendall(b"dis C000 3\n")
            self.assertEqual(c.data(), ["C000\tA2 00\tLDX #&00", "C002\tE8\tINX",
                                       "C003\t86 70\tSTX &70"])

    def test_wait(self) -> None:
        port, _ = self.start()
        a, b = self.client(port), self.client(port)
        self.assertEqual(a.ask("wait 100"), "ok state=running")
        self.assertEqual(a.ask("pause"), "ok")
        self.assertTrue(a.ask("wait").startswith("ok state=paused reason=pause"))
        self.assertEqual(a.ask("resume"), "ok")
        # A parked wait ends when another client pauses the machine.
        a.sock.sendall(b"wait 5000\n")
        time.sleep(0.1)
        self.assertEqual(b.ask("pause"), "ok")
        self.assertTrue(a.line().startswith("ok state=paused reason=pause"))

    def test_two_clients_and_electron(self) -> None:
        port, _ = self.start("--electron")
        a, b = self.client(port), self.client(port)
        self.assertIn("machine=electron", a.ask("hello"))
        self.assertEqual(b.ask("poke 3000 55"), "ok")
        self.assertEqual(a.ask("peek 3000 1"), "55")


if __name__ == "__main__":
    unittest.main()
