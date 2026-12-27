"""The command line client and its library against the host test server."""

from __future__ import annotations

import os
import pathlib
import shutil
import socket
import subprocess
import sys
import tempfile
import time
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
SERVER = REPO_ROOT / "build" / "ctl-host-server"
CLI = REPO_ROOT / "tools" / "acorn_remote.py"
sys.path.insert(0, str(REPO_ROOT / "tools"))

import acorn_ctl  # noqa: E402


@unittest.skipUnless(SERVER.exists(), "build/ctl-host-server not built")
class RemoteTests(unittest.TestCase):
    def setUp(self) -> None:
        with socket.socket() as s:
            s.bind(("127.0.0.1", 0))
            self.port = s.getsockname()[1]
        self.root = pathlib.Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.root, True)
        self.proc = subprocess.Popen(
            [str(SERVER), str(self.port), str(self.root), "--password",
             "swordfish1"], stdout=subprocess.DEVNULL)
        self.addCleanup(self.stop)
        for _ in range(100):
            try:
                socket.create_connection(("127.0.0.1", self.port), 0.2).close()
                break
            except OSError:
                time.sleep(0.05)

    def stop(self) -> None:
        self.proc.kill()
        self.proc.wait(timeout=5)

    def cli(self, *args: str, password: str = "swordfish1"):
        env = dict(os.environ, ACORN_PASSWORD=password)
        return subprocess.run(
            [sys.executable, str(CLI), "--host", "127.0.0.1", "--port",
             str(self.port), *args], capture_output=True, text=True, env=env,
            timeout=30)

    def test_wrong_password(self) -> None:
        r = self.cli("status", password="nope-nope")
        self.assertEqual(r.returncode, 1)
        self.assertIn("err 11", r.stderr)

    def test_type_screen_menu_config(self) -> None:
        self.assertEqual(self.cli("pause").stdout.strip(), "ok")
        r = self.cli("type", 'PRINT "HI"')
        self.assertEqual(r.stdout.strip(), "ok", r.stderr)
        self.assertEqual(self.cli("poke", "FE20", "4B").returncode, 0)
        self.assertEqual(self.cli("poke", "7C00", "48454C4C4F").returncode, 0)
        self.assertEqual(self.cli("screen", "text").stdout.split("\n")[0], "HELLO")
        self.assertEqual(self.cli("wait", "text", "HELLO", "500").stdout.strip(), "ok")
        r = self.cli("wait", "text", "NOPE", "100")
        self.assertEqual(r.returncode, 1)
        self.assertIn("err 14", r.stderr)
        with acorn_ctl.connect("127.0.0.1", self.port, "swordfish1") as c:
            for reg, val in enumerate((127, 80, 98, 0x28, 38, 0, 32, 34, 1, 7)):
                c.poke("FE00", bytes([reg]))
                c.poke("FE01", bytes([val]))
            c.poke("FE20", bytes([0x9C]))
        out = self.root / "shot.png"
        self.assertEqual(self.cli("screen", "shot", "png", str(out)).returncode, 0)
        self.assertEqual(out.read_bytes()[:4], b"\x89PNG")
        self.assertIn("fields=", self.cli("health").stdout)
        self.assertEqual(self.cli("config", "set", "picture", "whole").stdout.strip(), "ok")
        self.assertEqual(self.cli("config", "get", "picture").stdout.strip(), "whole")
        r = self.cli("config", "set", "control_password", "x")
        self.assertEqual(r.returncode, 1)
        r = self.cli("menu", "state")
        self.assertEqual(r.returncode, 1)
        self.assertIn("err 13", r.stderr)

    def test_every_documented_command_is_reachable(self) -> None:
        self.assertIn("sysvia.ifr=", self.cli("hw", "via").stdout)
        self.assertIn("err", self.cli("speed").stderr)  # the host server has no speed control
        self.assertTrue(self.cli("stat", "nope").returncode == 1)
        self.assertEqual(self.cli("sync").stdout.strip(), "ok")
        self.assertEqual(self.cli("events", "off").stdout.strip(), "ok")
        self.assertRegex(self.cli("watched").stdout.strip(), r"^\d+")
        self.assertIn("name=", self.cli("hello").stdout)
        self.assertIn("ok", self.cli("watch", "70").stdout)
        self.assertEqual(self.cli("ping").stdout.strip(), "ok")

    def test_help_and_unknown_command(self) -> None:
        r = self.cli("bp", "--help")
        self.assertIn("bp add", r.stdout)
        self.assertEqual(r.returncode, 0)
        self.assertIn("syncdir", self.cli("help").stdout)
        r = self.cli("nosuch")
        self.assertEqual(r.returncode, 2)
        self.assertIn("known:", r.stderr)

    def test_symbols(self) -> None:
        labels = self.root / "game.sym"
        labels.write_text("start = &C000\nnext = &C001\n")
        self.assertEqual(self.cli("--symbols", str(labels), "peek", "start", "3").stdout.strip(), "A200E8")
        r = self.cli("--symbols", str(labels), "dis", "start", "2")
        self.assertIn("C000 <start>\t", r.stdout)
        self.assertIn("C002 <next+1>\t", r.stdout)
        r = self.cli("--symbols", str(labels), "bp", "add", "next", "if", "A==0", "&&", "@start", "!=", "0")
        self.assertTrue(r.stdout.startswith("ok id="), r.stderr)
        r = self.cli("--symbols", str(labels), "bp", "list")
        self.assertIn("addr=C001 <next> ", r.stdout)
        self.assertIn("cond=A==0 && @&C000 != 0", r.stdout)
        self.assertEqual(self.cli("peek", "start", "3").returncode, 1)  # no labels: not an address
        r = self.cli("--symbols", str(self.root / "missing.sym"), "ping")
        self.assertEqual(r.returncode, 1)
        self.assertIn("cannot read symbols", r.stderr)

    def test_profile_table(self) -> None:
        labels = self.root / "game.sym"
        labels.write_text("start = &C000\nnext = &C001\n")
        self.assertEqual(self.cli("profile", "on").stdout.strip(), "ok")
        time.sleep(0.3)
        self.assertEqual(self.cli("profile", "off").stdout.strip(), "ok")
        r = self.cli("--symbols", str(labels), "profile", "get", "3")
        self.assertEqual(r.returncode, 0, r.stderr)
        rows = r.stdout.strip().split("\n")
        self.assertIn("instructions counted", rows[0])
        self.assertEqual(len(rows), 4)
        self.assertRegex(rows[1], r"^ *\d+ +\d+\.\d% C00[0-9A-F] +(start|next)")

    def test_format_profile(self) -> None:
        import acorn_remote
        import acorn_syms
        syms = acorn_syms.Symbols()
        syms.add("osrdch", 0xE000)
        syms.add("lang", 0x8100)
        text = acorn_remote.format_profile(
            "total=200\nE003 - 150\n8123 4 50", syms)
        self.assertEqual(text.split("\n"), [
            "200 instructions counted",
            "       150  75.0% E003    osrdch+3",
            "        50  25.0% 8123/4",
        ])

    def test_format_profile_saturated(self) -> None:
        import acorn_remote
        text = acorn_remote.format_profile("total=10 saturated\nC000 - 10", None)
        self.assertEqual(text.split("\n")[0], "10 instructions counted (a counter saturated)")

    def test_syncdir(self) -> None:
        local = self.root / "up"
        local.mkdir()
        (local / "a.bin").write_bytes(b"abc")
        for word in ("syncdir", "sync"):
            r = self.cli(word, str(local), "dst")
            self.assertEqual(r.returncode, 0, r.stderr)
        self.assertEqual((self.root / "dst" / "a.bin").read_bytes(), b"abc")

    def test_run_control(self) -> None:
        self.assertIn("state=running", self.cli("status").stdout)
        self.assertEqual(self.cli("pause").stdout.strip(), "ok")
        time.sleep(0.2)
        self.assertIn("state=paused", self.cli("status").stdout)
        before = self.cli("regs").stdout
        self.assertEqual(self.cli("step", "3").stdout.strip(), "ok")
        time.sleep(0.2)
        self.assertNotEqual(self.cli("regs").stdout, before)
        r = self.cli("dis", "C000", "3")
        self.assertEqual(r.returncode, 0)
        self.assertIn("LDX #&00", r.stdout)
        self.assertEqual(self.cli("resume").stdout.strip(), "ok")

    def test_media(self) -> None:
        (self.root / "my discs").mkdir()
        (self.root / "my discs" / "a.ssd").write_bytes(bytes(100 * 1024))
        self.assertEqual(self.cli("reset", "power").stdout.strip(), "ok")
        r = self.cli("disc", "insert", "1", "my discs/a.ssd", "ro")
        self.assertEqual(r.stdout.strip(), "ok", r.stderr)
        info = self.cli("machine", "info").stdout
        self.assertIn("disc1=my discs/a.ssd", info)
        self.assertIn("protect1=1", info)
        self.assertEqual(self.cli("disc", "eject", "1").stdout.strip(), "ok")
        self.assertEqual(self.cli("reset", "warm").returncode, 1)
        with acorn_ctl.connect("127.0.0.1", self.port, "swordfish1") as ctl:
            ctl.disc_insert(0, "my discs/a.ssd")
            self.assertEqual(ctl.machine_info()["disc0"], "my discs/a.ssd")
            ctl.disc_protect(0, True)
            ctl.disc_eject(0)
            ctl.reset("shift")

    def test_memory(self) -> None:
        self.assertEqual(self.cli("poke", "3000", "DEADBEEF").returncode, 0)
        self.assertEqual(self.cli("peek", "3000", "4").stdout.strip(),
                         "DEADBEEF")
        out = self.root / "mem.bin"
        self.cli("peek", "3000", "4", "--bin", str(out))
        self.assertEqual(out.read_bytes(), bytes.fromhex("DEADBEEF"))
        self.assertEqual(self.cli("find", "3000", "16", "ADBE").stdout.strip(),
                         "3001")
        blob = bytes(range(256)) * 40
        src = self.root / "in.bin"
        src.write_bytes(blob)
        self.assertEqual(self.cli("mem", "load", "2000", str(src)).returncode, 0)
        dst = self.root / "out.bin"
        self.cli("mem", "save", "2000", str(len(blob)), str(dst))
        self.assertEqual(dst.read_bytes(), blob)
        r = self.cli("peek", "zzzz", "4")
        self.assertEqual(r.returncode, 1)
        self.assertIn("err 3", r.stderr)

    def test_files(self) -> None:
        local = self.root / "local.txt"
        local.write_bytes(b"hello card\n" * 500)
        (self.root / "docs").mkdir()
        self.assertEqual(self.cli("put", str(local), "docs/a.txt").returncode, 0)
        self.assertEqual((self.root / "docs" / "a.txt").read_bytes(),
                         local.read_bytes())
        self.assertIn("a.txt", self.cli("ls", "docs").stdout)
        back = self.root / "back.txt"
        self.assertEqual(self.cli("get", "docs/a.txt", str(back)).returncode, 0)
        self.assertEqual(back.read_bytes(), local.read_bytes())
        self.assertEqual(self.cli("rm", "docs/a.txt").returncode, 0)
        self.assertEqual(self.cli("get", "docs/a.txt").returncode, 1)

    def test_basic(self) -> None:
        listing = self.root / "prog.bas"
        listing.write_bytes(b'10PRINT"HI"\n20GOTO10\n')
        for command in ("pause", "poke 18 0E", "poke 06 00 80"):
            self.cli(*command.split())
        for _ in range(50):
            if "state=paused" in self.cli("status").stdout:
                break
            time.sleep(0.05)
        r = self.cli("basic", "put", str(listing))
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertEqual(r.stdout.strip(), "20 bytes at 0E00")
        self.assertIn("top=0E14", self.cli("basic", "info").stdout)
        out = self.root / "back.bas"
        self.assertEqual(self.cli("basic", "get", str(out)).returncode, 0)
        self.assertEqual(out.read_bytes(), b'10PRINT"HI"\n20GOTO10\n')
        r = self.cli("basic", "get", "--lines", "20-20", "-")
        self.assertEqual(r.stdout, "20GOTO10\n")
        listing.write_bytes(b"10PRINT\n5X\n")
        r = self.cli("basic", "put", str(listing))
        self.assertEqual(r.returncode, 1)
        self.assertIn("prog.bas:2: error", r.stderr)
        self.assertIn("use --no-check", r.stderr)
        r = self.cli("basic", "put", "--no-check", str(listing))
        self.assertEqual(r.returncode, 1)
        self.assertIn("line 2", r.stderr)
        self.assertEqual(self.cli("basic", "check", str(listing)).returncode, 1)
        listing.write_bytes(b'10PRINT"HI"\n')
        self.assertEqual(self.cli("basic", "check", str(listing)).returncode, 0)

    def test_sync(self) -> None:
        src = self.root / "src"
        (src / "sub").mkdir(parents=True)
        (src / "one.txt").write_text("1")
        (src / "sub" / "two.txt").write_text("22")
        r = self.cli("sync", str(src), "dest")
        self.assertIn("2 files sent", r.stdout)
        self.assertEqual((self.root / "dest" / "sub" / "two.txt").read_text(),
                         "22")
        self.assertIn("0 files sent", self.cli("sync", str(src), "dest").stdout)
        (src / "one.txt").write_text("changed")
        self.assertIn("1 files sent", self.cli("sync", str(src), "dest").stdout)

    def test_library_events(self) -> None:
        with acorn_ctl.connect("127.0.0.1", self.port, "swordfish1") as ctl:
            ctl.command("events", "on")
            ctl.command("pause")
            self.assertIn("reason=pause", ctl.wait_stop(5))
            ctl.command("bp", "add", "C002")
            ctl.command("resume")
            self.assertIn("reason=bp", ctl.wait_stop(5))
            self.assertEqual(ctl.regs()["pc"], 0xC002)


if __name__ == "__main__":
    unittest.main()
