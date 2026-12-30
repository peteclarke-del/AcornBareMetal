#!/usr/bin/env python3
"""Control protocol tests against the host server (build/ctl-host-server)."""

from __future__ import annotations

import hmac
import zlib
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

    def exact(self, size: int) -> bytes:
        while len(self.buf) < size:
            data = self.sock.recv(65536)
            if not data:
                raise EOFError("connection closed")
            self.buf += data
        out, self.buf = self.buf[:size], self.buf[size:]
        return out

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
    def start(self, *extra: str, files: dict[str, bytes] | None = None) -> tuple[int, pathlib.Path]:
        port = free_port()
        root = pathlib.Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, root, True)
        for name, data in (files or {}).items():
            (root / name).parent.mkdir(parents=True, exist_ok=True)
            (root / name).write_bytes(data)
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

    def basic_ready(self, c: Client) -> None:
        """Fake the BASIC zero page: PAGE &0E00, HIMEM &8000."""
        self.assertEqual(c.ask("pause"), "ok")
        for _ in range(100):
            if c.ask("status").split()[2] == "state=paused":
                break
            time.sleep(0.02)
        self.assertEqual(c.ask("poke 18 0E"), "ok")
        self.assertEqual(c.ask("poke 06 00 80"), "ok")
        self.assertEqual(c.ask("poke 480 FF FF"), "ok")

    def send_basic(self, c: Client, text: bytes, *options: str) -> str:
        reply = c.ask(" ".join(("basic put", str(len(text)), *options)))
        if reply != "ok go":
            return reply
        c.sock.sendall(text)
        return c.line()

    def test_interrupted_puts_are_recovered_at_start(self) -> None:
        files = {
            "a/missing.putold": b"old contents",      # new file never arrived
            "a/kept": b"complete new file", "a/kept.putold": b"old",
            "config/x.putold": b"config file", "a/r.putnew": b"half",
            "top.putold": b"root file",
            "a/backup.ssd.old": b"user file", "a/notes.part": b"user file",
            "a/short": b"new", "a/short.old": b"longer user file",
        }
        for i in range(30):                           # more folders than slots
            files[f"many/d{i:02}/f.putold"] = b"x%d" % i
        _, root = self.start(files=files)
        time.sleep(0.5)
        self.assertEqual((root / "a/missing").read_bytes(), b"old contents")
        self.assertEqual((root / "a/kept").read_bytes(), b"complete new file")
        self.assertEqual((root / "top").read_bytes(), b"root file")
        self.assertEqual((root / "config/x").read_bytes(), b"config file")
        for i in range(30):
            self.assertEqual((root / f"many/d{i:02}/f").read_bytes(), b"x%d" % i)
        for gone in ("a/missing.putold", "a/kept.putold", "top.putold", "a/r.putnew"):
            self.assertFalse((root / gone).exists(), gone)
        for kept in ("a/backup.ssd.old", "a/notes.part", "a/short.old"):
            self.assertTrue((root / kept).exists(), kept)
        self.assertEqual((root / "a/short").read_bytes(), b"new")

    def test_reset(self) -> None:
        port, _ = self.start()
        c = self.client(port)
        self.assertIn("media", c.ask("hello"))
        self.assertEqual(c.ask("pause"), "ok")
        for _ in range(100):
            if c.ask("status").split()[2] == "state=paused":
                break
            time.sleep(0.02)
        self.assertEqual(c.ask("poke 70 5A"), "ok")
        self.assertEqual(c.ask("reset break"), "ok")
        self.assertEqual(c.ask("peek 70 1"), "5A")
        self.assertEqual(c.ask("reset power"), "ok")
        self.assertEqual(c.ask("peek 70 1"), "00")
        self.assertEqual(c.ask("reset ctrl"), "ok")
        self.assertEqual(c.ask("reset shift"), "ok")
        self.assertTrue(c.ask("boot").startswith("err 10"))
        self.assertTrue(c.ask("reset warm").startswith("err 2"))

    def test_case_buttons(self) -> None:
        port, _ = self.start()
        c = self.client(port)
        self.assertEqual(c.ask("pause"), "ok")
        for _ in range(100):
            if c.ask("status").split()[2] == "state=paused":
                break
            time.sleep(0.02)
        # A short press of reset is BREAK: RAM stays.
        self.assertEqual(c.ask("poke 70 5A"), "ok")
        self.assertEqual(c.ask("case press reset"), "ok")
        self.assertEqual(c.ask("case release reset"), "ok")
        self.assertEqual(c.ask("peek 70 1"), "5A")
        # Held for over a second it is a power-on reset: RAM clears.
        self.assertEqual(c.ask("case press reset 1200"), "ok")
        self.assertEqual(c.ask("peek 70 1"), "00")
        self.assertEqual(c.ask("case release reset"), "ok")
        self.assertTrue(c.ask("case press reset x").startswith("err 2"))
        self.assertTrue(c.ask("case press fire").startswith("err 2"))
        c.sock.sendall(b"machine info\n")
        info = dict(line.split("=", 1) for line in c.data())
        self.assertEqual(info["case_shutdown"], "0")
        # The slide switch moving is a shutdown.
        self.assertEqual(c.ask("case press power"), "ok")
        c.sock.sendall(b"machine info\n")
        info = dict(line.split("=", 1) for line in c.data())
        self.assertEqual(info["case_shutdown"], "1")

    def test_disc_commands(self) -> None:
        port, root = self.start()
        c = self.client(port)
        (root / "a.ssd").write_bytes(bytes(100 * 1024))
        (root / "b.txt").write_bytes(b"x")
        self.assertEqual(c.ask("disc insert 0 a.ssd"), "ok")
        self.assertTrue(c.ask("disc insert 1 a.ssd").startswith("err 6"))
        self.assertEqual(c.ask("disc protect 0 on"), "ok")
        self.assertEqual(c.ask("disc protect 0 off"), "ok")
        self.assertTrue(c.ask("disc insert 1 b.txt").startswith("err 2"))
        self.assertTrue(c.ask("disc insert 1 none.ssd").startswith("err 7"))
        self.assertTrue(c.ask("disc insert 2 a.ssd").startswith("err 2"))
        self.assertEqual(c.ask("disc eject 0"), "ok")
        self.assertTrue(c.ask("disc protect 0 on").startswith("err 7"))
        self.assertEqual(c.ask("disc insert 1 a.ssd ro"), "ok")
        self.assertTrue(c.ask("disc insert 0 config/acorn.ini").startswith("err 10"))

    def test_tape_and_machine_info(self) -> None:
        port, root = self.start()
        c = self.client(port)
        (root / "t.tap").write_text(
            "BBC-CASSETTE-CAPTURE 1\nclock_hz 16000000\ninitial_level 0\n"
            "duration_ticks 100\ntransitions 1\n10 1\n")
        (root / "bad.tap").write_bytes(b"nonsense")
        (root / "a.ssd").write_bytes(bytes(100 * 1024))
        self.assertEqual(c.ask("tape insert t.tap"), "ok")
        self.assertEqual(c.ask("tape rewind"), "ok")
        self.assertTrue(c.ask("tape insert bad.tap").startswith("err 2"))
        self.assertTrue(c.ask("tape insert none.tap").startswith("err 7"))
        self.assertEqual(c.ask("disc insert 1 a.ssd ro"), "ok")
        c.sock.sendall(b"machine info\n")
        info = dict(line.split("=", 1) for line in c.data())
        self.assertEqual(info["machine"], "modelb")
        self.assertEqual(info["disc1"], "a.ssd")
        self.assertEqual(info["protect1"], "1")
        self.assertEqual(info["tape"], "t.tap")
        self.assertEqual(c.ask("tape eject"), "ok")

    def test_basic_put_and_get(self) -> None:
        port, _ = self.start()
        c = self.client(port)
        listing = b'10PRINT"HI"\r\n20GOTO10\r\n'
        self.assertEqual(c.ask("basic put 5"), "err 5 pause the machine first, or use force")
        self.basic_ready(c)
        self.assertEqual(self.send_basic(c, listing), "ok page=0E00 top=0E14 bytes=20")
        self.assertEqual(c.ask("peek 0E00 20"),
                         "0D000A09F122484922" "0D001409E58D544A40" "0DFF")
        info = c.ask("basic info").split()
        self.assertEqual(info[:3], ["ok", "basic=2", "page=0E00"])
        self.assertIn("top=0E14", info)
        self.assertIn("lomem=0E14", info)
        self.assertEqual(c.ask("peek 480 2"), "0000")
        self.assertEqual(c.ask("basic get"), "data 21")
        text = c.exact(22)
        self.assertEqual(text, b'10PRINT"HI"\n20GOTO10\n\n')
        self.assertEqual(c.ask("basic get 20-20"), "data 9")
        self.assertEqual(c.exact(10), b"20GOTO10\n\n")
        self.assertEqual(c.ask("basic new"), "ok")
        self.assertEqual(c.ask("ping"), "ok")

    def test_basic_errors(self) -> None:
        port, _ = self.start()
        c = self.client(port)
        self.basic_ready(c)
        reply = self.send_basic(c, b"10PRINT\n32768X\n")
        self.assertEqual(reply, "err 2 line 2: bad or missing line number")
        self.assertEqual(self.send_basic(c, b"10X\n", "force", "raw"),
                         "ok page=0E00 top=0E07 bytes=7")
        self.assertEqual(c.ask("poke 06 10 0E"), "ok")
        self.assertEqual(self.send_basic(c, b"10PRINT\n"), "err 4 program too large")
        self.assertEqual(c.ask("basic frob"), "err 2 basic info|get|put|type|line|new|run")

    def test_hello_and_session(self) -> None:
        port, _ = self.start()
        c = self.client(port)
        reply = c.ask("hello")
        self.assertTrue(reply.startswith("ok name=acorn-pi proto=1 "), reply)
        self.assertIn("machine=modelb", reply)
        self.assertIn("auth=open", reply)
        self.assertIn(" build=host ", reply)
        self.assertEqual(c.ask("ping"), "ok")
        self.assertEqual(c.ask("nosuch"), "err 1 unknown command")
        self.assertEqual(c.ask("quit"), "ok")

    def test_health(self) -> None:
        port, _ = self.start()
        c = self.client(port)
        h = dict(w.split("=", 1) for w in c.ask("health").split()[1:])
        for key in ("fields", "busiest_ms", "late_ms", "resyncs", "underruns",
                    "clock_mhz", "temp_c", "throttled", "free_kb", "uptime_s", "window"):
            self.assertIn(key, h)
        self.assertEqual(h["build"], "host")
        self.assertEqual(len(h["core_idle"].split(",")), 4)
        self.assertEqual(len(h["core_wakes"].split(",")), 4)
        for key in ("temp_history", "clock_history", "idle_history"):
            samples = [int(v) for v in h[key].split(",")]
            self.assertTrue(0 < len(samples) <= 60, key)
        self.assertTrue(c.ask("health now").startswith("err 2"))

    def test_notice_and_model_keys_stay_in_their_sections(self) -> None:
        port, _ = self.start()
        c = self.client(port)
        self.assertEqual(c.ask("config set notice.timing quiet"), "ok")
        c.sock.sendall(b"config list notice.\n")
        self.assertIn("notice.timing=quiet", c.data())
        c.sock.sendall(b"config get notice.timing\n")
        self.assertEqual(c.data(), ["quiet"])
        self.assertEqual(c.ask("config set electron.plus1 on"), "ok")
        for key in ("control_password", "remote_password", "control"):
            for full in (f"modelb.{key}", f"notice.{key}"):
                self.assertTrue(c.ask(f"config set {full} x").startswith("err 2"),
                                full)
                head = c.ask(f"config get {full}")
                if head.startswith("data "):
                    self.assertEqual(head, "data 0", full)
                    c.exact(1)
                else:
                    self.assertTrue(head.startswith("err"), full)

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

    def test_card_files(self) -> None:
        port, root = self.start()
        c = self.client(port)
        (root / "discs").mkdir()
        payload = bytes(range(256)) * 40
        crc = "%08x" % (zlib.crc32(payload) & 0xFFFFFFFF)
        c.sock.sendall(b"put discs/a.ssd %d %s\n" % (len(payload), crc.encode()))
        self.assertEqual(c.line(), "ok go")
        c.sock.sendall(payload)
        self.assertEqual(c.line(), "ok size=%d crc=%s" % (len(payload), crc.upper()))
        self.assertEqual((root / "discs" / "a.ssd").read_bytes(), payload)
        self.assertFalse((root / "discs" / "a.ssd.part").exists())
        self.assertEqual(c.ask("stat discs/a.ssd"), "ok size=%d type=f" % len(payload))
        self.assertEqual(c.ask("crc discs/a.ssd"),
                         "ok crc=%s size=%d" % (crc.upper(), len(payload)))
        self.assertEqual(c.ask("get discs/a.ssd 100 5"), "data 5")
        self.assertEqual(c.exact(6), bytes(range(100, 105)) + b"\n")
        c.sock.sendall(b"get discs/a.ssd\n")
        self.assertEqual(c.line(), "data %d" % len(payload))
        self.assertEqual(c.exact(len(payload) + 1), payload + b"\n")
        listing = c.ask("ls discs")
        self.assertTrue(listing.startswith("data "), listing)
        text = c.exact(int(listing.split()[1]) + 1).decode()
        self.assertIn("a.ssd\t%d\tf" % len(payload), text)
        self.assertIn("# next=0", text)
        self.assertEqual(c.ask("mkdir sub"), "ok")
        self.assertEqual(c.ask("mv discs/a.ssd sub/b.ssd"), "ok")
        self.assertTrue((root / "sub" / "b.ssd").exists())
        self.assertTrue(c.ask("df").startswith("ok free="))
        self.assertTrue(c.ask("reboot").startswith("err 10 "))
        self.assertEqual(c.ask("rm sub/b.ssd"), "ok")
        self.assertEqual(c.ask("rmdir sub"), "ok")
        self.assertEqual(c.ask("stat sub"), "err 7 not found")

    def test_card_refusals(self) -> None:
        port, root = self.start()
        c = self.client(port)
        for line in ("get ../x", "get /etc/passwd", "ls ..", "put a~1 1",
                     "get config/wpa_supplicant.conf", "put kernel8.img 1",
                     "mv config/wpa_supplicant.conf x", "rm x.part",
                     "get config/acorn.ini", "mv config/acorn.ini leak.txt",
                     "mv x config/acorn.ini", "put config/acorn.ini 1",
                     "rm config/acorn.ini", "mv config cfg", "rm config"):
            self.assertTrue(c.ask(line).startswith("err 10"), line)
        self.assertTrue(c.ask("put discs/mounted.ssd 1").startswith("err 6"))
        # A bad checksum leaves the old file alone and no temporary behind.
        (root / "f.txt").write_bytes(b"old")
        c.sock.sendall(b"put f.txt 3 00000001\n")
        self.assertEqual(c.line(), "ok go")
        c.sock.sendall(b"new")
        self.assertEqual(c.line(), "err 10 crc mismatch")
        self.assertEqual((root / "f.txt").read_bytes(), b"old")
        self.assertFalse((root / "f.txt.part").exists())
        # Commands still work after a refused put.
        self.assertEqual(c.ask("ping"), "ok")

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
        self.assertEqual(c.ask("poke 3FFE DE AD BE EF"), "ok")
        self.assertEqual(c.ask("find 3000 8192 DEADBEEF"),
                         "ok 2 3000 3FFE")
        self.assertEqual(c.ask("find 3000 4 BEEF"), "ok 1 3002")
        self.assertEqual(c.ask("find 3000 4 FEFE"), "ok 0")
        self.assertTrue(c.ask("find 3000 4 DEA").startswith("err 2"))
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

    def test_watch_condition(self) -> None:
        port, _ = self.start()
        c = self.client(port)
        self.assertIn("wcond", c.ask("hello"))
        self.assertTrue(c.ask("watch add 70 w if V==").startswith("err 2"))
        self.assertTrue(c.ask("watch add 70 w if nonsense").startswith("err 2"))
        self.assertTrue(c.ask("watch add 70 w if ADDR==71").startswith("ok id="))
        time.sleep(0.4)
        c.sock.sendall(b"watch list\n")
        listing = " ".join(c.data())
        self.assertIn("cond=ADDR==71", listing)
        self.assertIn("hits=0", listing)
        c.ask("watch clear")

    def test_watch_condition_decides_the_stop(self) -> None:
        # The program reads &0070 in a loop. A condition that fails never
        # stops it and never counts a hit; one that passes stops it.
        port, _ = self.start()
        c = self.client(port)
        self.assertTrue(c.ask("watch add 70 r if V>&FF").startswith("ok id="))
        time.sleep(0.5)
        self.assertIn("state=running", c.ask("status"))
        c.sock.sendall(b"watch list\n")
        self.assertIn("hits=0", " ".join(c.data()))
        c.ask("watch clear")
        self.assertTrue(c.ask("watch add 70 r ignore=1 if V<=&FF").startswith("ok id="))
        for _ in range(50):
            if "state=paused" in c.ask("status"):
                break
            time.sleep(0.1)
        self.assertIn("state=paused", c.ask("status"))
        c.sock.sendall(b"watch list\n")
        self.assertNotIn("hits=0", " ".join(c.data()))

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

    def test_joy(self) -> None:
        port, _ = self.start()
        c = self.client(port)
        self.assertEqual(c.ask("joy 1 32767 -32768 1"), "ok")
        self.assertEqual(c.ask("joy 2 0 0 0"), "ok")
        self.assertEqual(c.ask("joy 1 off"), "ok")
        for bad in ("joy 0 0 0 0", "joy 1 40000 0 0", "joy 1 0 0 4", "joy 1", "joy 1 a b c"):
            self.assertTrue(c.ask(bad).startswith("err 2"), bad)

    def test_mouse(self) -> None:
        port, _ = self.start()
        c = self.client(port)
        # No mouse is fitted on the default machine.
        self.assertTrue(c.ask("mouse move 1 1").startswith("err 13"))
        self.assertTrue(c.ask("mouse button 1 down").startswith("err 13"))
        for bad in ("mouse", "mouse move 1", "mouse move 40000 0", "mouse button 0 down",
                    "mouse button 1 hold", "mouse jump 1 1"):
            self.assertTrue(c.ask(bad).startswith("err 2"), bad)

    def test_mouse_fitted(self) -> None:
        port, _ = self.start("--mouse")
        c = self.client(port)
        self.assertEqual(c.ask("mouse move 5 -3"), "ok")
        self.assertEqual(c.ask("mouse button 3 down"), "ok")
        self.assertEqual(c.ask("mouse button 3 up"), "ok")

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

    def test_trace(self) -> None:
        port, _ = self.start()
        c = self.client(port)
        self.assertEqual(c.ask("trace on"), "ok")
        time.sleep(0.3)
        self.assertEqual(c.ask("pause"), "ok")
        for _ in range(100):
            if c.ask("status").split()[2] == "state=paused":
                break
            time.sleep(0.02)
        c.sock.sendall(b"trace get 256\n")
        rows = c.data()
        self.assertEqual(len(rows), 256)
        self.assertGreater(len(rows), 3)
        for row in rows:
            self.assertTrue(0xC000 <= int(row.split()[0], 16) < 0xC010, row)
        self.assertEqual(c.ask("trace off"), "ok")
        self.assertTrue(c.ask("trace get 0").startswith("err 2"))

    def test_trace_size_and_range(self) -> None:
        port, _ = self.start()
        c = self.client(port)
        self.assertTrue(c.ask("trace size 100").startswith("err 2"))
        self.assertEqual(c.ask("trace size 4096"), "ok")
        self.assertTrue(c.ask("trace range 2000 1000").startswith("err 2"))
        self.assertEqual(c.ask("trace range C004 C005"), "ok")
        self.assertEqual(c.ask("trace on"), "ok")
        time.sleep(0.3)
        self.assertEqual(c.ask("pause"), "ok")
        for _ in range(100):
            if c.ask("status").split()[2] == "state=paused":
                break
            time.sleep(0.02)
        c.sock.sendall(b"trace get 256\n")
        rows = c.data()
        self.assertGreater(len(rows), 3)
        for row in rows:
            self.assertIn(row.split()[0], ("C004", "C005"), row)
        self.assertEqual(c.ask("trace range off"), "ok")

    def test_profile(self) -> None:
        port, _ = self.start()
        c = self.client(port)
        self.assertIn("profile", c.ask("hello"))
        self.assertTrue(c.ask("profile get 0").startswith("err 2"))
        self.assertTrue(c.ask("profile get bank=16").startswith("err 2"))
        self.assertEqual(c.ask("profile on"), "ok")
        time.sleep(0.3)
        self.assertEqual(c.ask("profile off"), "ok")
        c.sock.sendall(b"profile get 4\n")
        rows = c.data()
        self.assertTrue(rows[0].startswith("total="), rows)
        self.assertGreater(int(rows[0][6:]), 0)
        self.assertEqual(len(rows), 5)
        counts = [int(r.split()[2]) for r in rows[1:]]
        self.assertEqual(counts, sorted(counts, reverse=True))
        for row in rows[1:]:
            self.assertTrue(0xC000 <= int(row.split()[0], 16) < 0xC010, row)
        self.assertEqual(c.ask("profile clear"), "ok")
        c.sock.sendall(b"profile get\n")
        self.assertEqual(c.data(), ["total=0"])
        self.assertEqual(c.ask("profile free"), "ok")
        c.sock.sendall(b"profile get\n")
        self.assertEqual(c.data(), ["total=0"])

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
