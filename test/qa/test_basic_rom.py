"""BASIC tokeniser and direct load against the real language ROMs.

Needs the private asset index (build/asset-index.json) with the Model B OS
and BASIC 2 images, and BASIC 4 for the keyword table; skips without them.
"""

from __future__ import annotations

import json
import pathlib
import re
import shutil
import socket
import subprocess
import sys
import tempfile
import time
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "test" / "qa"))

from test_ctl import Client, free_port  # noqa: E402

sys.path.insert(0, str(REPO_ROOT / "tools"))
import acorn_ctl  # noqa: E402

SERVER = REPO_ROOT / "build" / "ctl-host-server"
TOOL = REPO_ROOT / "build" / "basictool"
TABLE = REPO_ROOT / "src" / "frontend" / "basic_tokens.c"
INDEX = REPO_ROOT / "build" / "asset-index.json"


def asset(name: str) -> pathlib.Path | None:
    if not INDEX.exists():
        return None
    entry = json.loads(INDEX.read_text()).get("assets", {}).get(name)
    if entry is None:
        return None
    path = REPO_ROOT / entry["path"]
    return path if path.exists() else None


def rom_keywords(image: bytes) -> list[tuple[str, int, int]]:
    """The keyword table of a BASIC ROM: (text, token, flags)."""
    pos = image.find(b"AND\x80")
    rows = []
    while True:
        m = re.match(rb"[A-Z$(]+", image[pos:])
        if not m:
            return rows
        text = m.group()
        pos += len(text)
        rows.append((text.decode(), image[pos], image[pos + 1]))
        pos += 2


def source_keywords() -> list[tuple[str, int, int, int]]:
    rows = re.findall(r'\{"([^"]+)", 0x([0-9A-F]{2}), 0x([0-9A-F]{2}), (\d)\}',
                      TABLE.read_text())
    return [(t, int(k, 16), int(f, 16), int(iv)) for t, k, f, iv in rows]


# Lines to type; the tokeniser must give the bytes BASIC stores for them.
TYPED = [
    '10PRINT"HI":P."X";TOTAL',
    '20 FORI%=1TO10STEP2:PRINTI%:NEXT',
    '30REM PRINT FOR:GOTO 10',
    '40DATA A,"B:C",12:PRINT',
    '50IFA THEN 10 ELSE 20',
    '60ON X GOTO 10,20,30',
    '70PROCX(1):DEFFNY(A)=A+COUNT',
    '80PAGE=&1900:A=PAGE:TIME=0:B=TIME',
    '90*FX 15',
    '100A$=LEFT$(B$,2)+STR$(PI)',
    '110COUNTER=1:ENDPROC:END',
    '120X=INKEY$(0):Y=GET$:Z=GET',
    '130LIST 10,20',
    '140GOSUB 100:RESTORE 20:ON ERROR GOTO 10',
    '150ON ERROR OFF:IF X=1 THEN PRINT ELSE PTR#F=0',
    '160X=OPENIN"A":BPUT#X,1:CLOSE#X:PRINTEXT#X',
    '170 REPEAT:UNTIL TIME>100 AND HIMEM<LOMEM',
    '180PRINT ERL;ERR;REPORT$;RND(1);VPOS;POS',
]


@unittest.skipUnless(SERVER.exists() and TOOL.exists(),
                     "build/ctl-host-server and build/basictool not built")
class BasicRomTests(unittest.TestCase):
    def test_keyword_tables(self) -> None:
        ours = source_keywords()
        for name, iv in (("basic2_rom", False),
                         ("roms_bbc_shared_basic4_1984_acorn_rom", True)):
            path = asset(name)
            if path is None:
                self.skipTest(f"{name} not in the asset index")
            theirs = rom_keywords(path.read_bytes())
            last = max(i for i, row in enumerate(theirs) if row[1] == 0xD3)
            theirs = theirs[:last + 1]
            statement = {t for t, k, f in theirs if 0xCF <= k <= 0xD3}
            want = [(t, k, f) for t, k, f, v in ours if iv or not v]
            want += [(t, k + 0x40, 0) for t, k, f, v in ours
                     if t in statement and f & 0x40]
            self.assertEqual(sorted(want), sorted(theirs), name)

    def boot(self) -> Client:
        os_rom, basic = asset("modelb_mos_rom"), asset("basic2_rom")
        if os_rom is None or basic is None:
            self.skipTest("Model B OS and BASIC 2 not in the asset index")
        port = free_port()
        root = pathlib.Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, root, True)
        proc = subprocess.Popen(
            [str(SERVER), str(port), str(root), "--os", str(os_rom), "--rom",
             f"15:{basic}", "--speed", "5"], stdout=subprocess.DEVNULL)
        self.addCleanup(proc.wait, 5)
        self.addCleanup(proc.kill)
        for _ in range(100):
            try:
                socket.create_connection(("127.0.0.1", port), 0.2).close()
                break
            except OSError:
                time.sleep(0.05)
        self.port = port
        client = Client(port)
        self.addCleanup(client.close)
        time.sleep(1.5)
        return client

    def program(self, c: Client) -> bytes:
        info = dict(w.split("=") for w in c.ask("basic info").split()[1:])
        page, top = int(info["page"], 16), int(info["top"], 16)
        out = b""
        while page + len(out) < top:
            n = min(200, top - page - len(out))
            out += bytes.fromhex(c.ask(f"peek {page + len(out):04X} {n}"))
        return out

    @staticmethod
    def lines(program: bytes) -> list[str]:
        out, pos = [], 0
        while pos + 3 < len(program) and program[pos + 1] != 0xFF:
            n = program[pos + 3]
            out.append(program[pos + 1:pos + n].hex(" "))
            pos += n
        return out

    def wait_new_line(self, c: Client, before: str) -> None:
        """Typing a numbered line moves TOP; wait for that."""
        for _ in range(300):
            time.sleep(0.1)
            if c.ask("basic info") != before:
                return
        self.fail("the line was not entered")

    def test_typed_program_matches_tokeniser(self) -> None:
        c = self.boot()
        info = c.ask("basic info")
        self.assertTrue(info.startswith("ok basic=2 page=0E00 "), info)
        for line in TYPED:
            before = c.ask("basic info")
            quoted = line.replace("\\", "\\\\").replace('"', '\\"')
            self.assertEqual(c.ask(f'basic type "{quoted}"'), "ok")
            self.wait_new_line(c, before)
        self.assertEqual(c.ask("pause"), "ok")
        for _ in range(100):
            if c.ask("status").split()[2] == "state=paused":
                break
            time.sleep(0.02)
        machine = self.program(c)
        listing = pathlib.Path(tempfile.mkdtemp()) / "typed.bas"
        self.addCleanup(shutil.rmtree, listing.parent, True)
        listing.write_text("\n".join(TYPED) + "\n")
        out = listing.with_suffix(".bin")
        subprocess.run([str(TOOL), "tok", str(listing), str(out)], check=True)
        mine = out.read_bytes()
        self.assertEqual(self.lines(machine), self.lines(mine))
        self.assertEqual(machine.hex(), mine.hex())

    def test_loaded_program_runs(self) -> None:
        c = self.boot()
        self.assertEqual(c.ask("pause"), "ok")
        for _ in range(100):
            if c.ask("status").split()[2] == "state=paused":
                break
            time.sleep(0.02)
        listing = b"10?&2000=123\n20FORI%=0TO3:I%?&2001=I%*2:NEXT\n30END\n"
        reply = c.ask(f"basic put {len(listing)}")
        self.assertEqual(reply, "ok go")
        c.sock.sendall(listing)
        done = c.line()
        self.assertTrue(done.startswith("ok page=0E00"), done)
        self.assertEqual(c.ask("resume"), "ok")
        self.assertEqual(c.ask("basic run"), "ok")
        for _ in range(100):
            time.sleep(0.1)
            if c.ask("peek 2000 1") == "7B":
                break
        self.assertEqual(c.ask("peek 2000 5"), "7B00020406")
        # The program survives a LIST: get returns the text just sent.
        self.assertEqual(c.ask("basic get"), f"data {len(listing)}")
        self.assertEqual(c.exact(len(listing) + 1), listing + b"\n")

    def test_put_and_send_while_running(self) -> None:
        self.boot()
        ctl = acorn_ctl.connect("127.0.0.1", self.port)
        self.addCleanup(ctl.sock.close)
        # At the prompt: stop, load, resume, run.
        done = ctl.basic_put_running(b"10?&2000=77\n20END\n", run=True)
        self.assertEqual(done["page"], "0E00")
        for _ in range(50):
            time.sleep(0.1)
            if ctl.peek("2000", 1) == b"M":
                break
        self.assertEqual(ctl.peek("2000", 1), b"M")
        # Typed in and left running, then replaced while it loops.
        ctl.basic_send(b"10?&2002=?&2002+1:GOTO10\n", run=True)
        time.sleep(1.0)
        first = ctl.peek("2002", 1)
        time.sleep(0.3)
        self.assertNotEqual(ctl.peek("2002", 1), first, "the loop is running")
        ctl.basic_put_running(b"10?&2000=66\n20END\n", run=True)
        for _ in range(50):
            time.sleep(0.1)
            if ctl.peek("2000", 1) == b"B":
                break
        self.assertEqual(ctl.peek("2000", 1), b"B")
        before = ctl.peek("2002", 1)
        time.sleep(0.5)
        self.assertEqual(ctl.peek("2002", 1), before, "the old loop is gone")


if __name__ == "__main__":
    unittest.main()
