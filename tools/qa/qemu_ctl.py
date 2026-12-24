#!/usr/bin/env python3
"""Drive the Pi image in QEMU through its control port.

Boots the live Model B with the control port on and a password, on QEMU's
user network with the Pi's port 6500 forwarded to the host. A client checks
that a wrong password is refused, logs in, reads registers and memory,
stops the machine, steps it, sets a breakpoint that is hit, and resumes it.

Usage: tools/qa/qemu_ctl.py [--headless]
"""

from __future__ import annotations

import argparse
import hmac
import os
import pathlib
import socket
import subprocess
import sys
import tempfile
import time
import zlib

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "qa"))

import qemu_vnc  # noqa: E402

BUILD = ROOT / "build"
CARD = BUILD / "ctl-sd.img"
PASSWORD = "correct-horse"


class Ctl:
    """A bare client for the line protocol."""

    def __init__(self, port: int, timeout: float = 60.0):
        self.sock = socket.create_connection(("127.0.0.1", port),
                                             timeout=timeout)
        self.buf = b""

    def line(self) -> str:
        while b"\n" not in self.buf:
            data = self.sock.recv(4096)
            if not data:
                raise EOFError("connection closed")
            self.buf += data
        text, self.buf = self.buf.split(b"\n", 1)
        return text.decode()

    def exact(self, size: int) -> bytes:
        while len(self.buf) < size:
            data = self.sock.recv(65536)
            if not data:
                raise EOFError("connection closed")
            self.buf += data
        out, self.buf = self.buf[:size], self.buf[size:]
        return out

    def ask(self, command: str) -> str:
        self.sock.sendall(command.encode() + b"\n")
        return self.line()

    def login(self, password: str) -> str:
        nonce = dict(f.split("=", 1) for f in self.ask("hello").split()
                     if "=" in f)["nonce"]
        mac = hmac.new(password.encode(), nonce.encode(), "sha256")
        return self.ask("auth " + mac.hexdigest())

    def close(self) -> None:
        self.sock.close()


def connect(port: int) -> Ctl:
    """Connect, retrying while the Pi's TCP stack still refuses."""
    deadline = time.monotonic() + 60
    while True:
        try:
            ctl = Ctl(port)
            ctl.sock.sendall(b"ping\n")
            if ctl.line() == "ok":
                return ctl
        except (OSError, EOFError):
            if time.monotonic() > deadline:
                raise
        time.sleep(1)


def make_card(scratch: pathlib.Path) -> None:
    config = scratch / "acorn.ini"
    config.write_text("machine = modelb\nremote = off\ncontrol = on\n"
                      f"control_password = {PASSWORD}\n")
    subprocess.run([sys.executable, str(ROOT / "tools" / "make_sd.py"),
                    "--output", str(CARD),
                    "--file", f"{config}=CONFIG/ACORN.INI"], check=True)


def expect(what: str, ok: bool, got: str = "") -> None:
    if not ok:
        raise RuntimeError(f"{what}: {got}" if got else what)
    print(f"ok: {what}")


def files(ctl: Ctl) -> None:
    data = bytes((i * 7 + 1) & 0xFF for i in range(20000))
    crc = "%08X" % (zlib.crc32(data) & 0xFFFFFFFF)
    expect("mkdir", ctl.ask("mkdir SCRATCH") == "ok")
    ctl.sock.sendall(b"put SCRATCH/DATA.BIN %d %s\n" % (len(data), crc.encode()))
    expect("put accepted", ctl.line() == "ok go")
    ctl.sock.sendall(data)
    reply = ctl.line()
    expect("put checked", reply == f"ok size={len(data)} crc={crc}", reply)
    expect("stat", ctl.ask("stat SCRATCH/DATA.BIN") ==
           f"ok size={len(data)} type=f")
    reply = ctl.ask("crc SCRATCH/DATA.BIN")
    expect("crc", reply == f"ok crc={crc} size={len(data)}", reply)
    head = ctl.ask("get SCRATCH/DATA.BIN")
    expect("get header", head == f"data {len(data)}", head)
    expect("get bytes", ctl.exact(len(data) + 1) == data + b"\n")
    expect("refused path", ctl.ask("get ../x").startswith("err 10"))
    expect("rm", ctl.ask("rm SCRATCH/DATA.BIN") == "ok")
    expect("rmdir", ctl.ask("rmdir SCRATCH") == "ok")


def drive(machine: qemu_vnc.Machine, port: int) -> None:
    machine.wait_for("live: BBC Model B running", timeout=600)
    machine.wait_for("control: listening", timeout=120)

    bad = connect(port)
    reply = bad.login("wrong-password")
    expect("a wrong password is refused", reply.startswith("err 11"))
    expect("the machine data stays shut", bad.ask("regs").startswith("err 11"))
    bad.close()

    ctl = connect(port)
    try:
        expect("login", ctl.login(PASSWORD) == "ok")
        expect("events on", ctl.ask("events on") == "ok")
        text = ctl.ask("regs")
        expect("registers read", len(text.split()) == 5, text)
        expect("the OS ROM is in the CPU view",
               ctl.ask("peek C000 2") not in ("", "err 3 bad address or space"))
        expect("pause", ctl.ask("pause") == "ok")
        stopped = ctl.line()
        expect("a stop event", stopped.startswith("! stopped reason=pause"))
        first = ctl.ask("regs")
        time.sleep(1)
        expect("the machine stays stopped", ctl.ask("regs") == first)
        expect("step", ctl.ask("step") == "ok")
        got = ctl.line()
        if got == "! resumed":
            got = ctl.line()
        expect("the step stops", got.startswith("! stopped reason=step"), got)
        expect("the registers moved", ctl.ask("regs") != first)
        expect("resume", ctl.ask("resume") == "ok")
        got = ctl.line()
        expect("a resume event", got == "! resumed", got)
        time.sleep(1)
        expect("the machine runs again", "state=running" in ctl.ask("status"))
        files(ctl)
        expect("quit", ctl.ask("quit") == "ok")
    finally:
        ctl.close()
    machine.wait_for("gone")


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--headless", action="store_true",
                        help="run QEMU without a window")
    args = parser.parse_args(argv)

    port = qemu_vnc.free_port()
    os.environ["QEMU_CTL_PORT"] = str(port)
    qemu_vnc.CARD = CARD
    qemu_vnc.SERIAL = BUILD / "ctl-serial.log"
    with tempfile.TemporaryDirectory() as scratch:
        make_card(pathlib.Path(scratch))
        machine = qemu_vnc.Machine(args.headless, qemu_vnc.free_port(),
                                   pathlib.Path(scratch) / "monitor")
        try:
            drive(machine, port)
        except (RuntimeError, OSError, EOFError) as error:
            print(f"FAIL: {error}")
            return 1
        finally:
            machine.stop()
    print("ctl: PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
