"""Symbol files and labels in control port commands (tools/acorn_syms.py)."""

from __future__ import annotations

import pathlib
import sys
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "tools"))

import acorn_syms  # noqa: E402

DATA = REPO_ROOT / "tools" / "vscode-debug" / "test" / "data"


def load(*names: str) -> acorn_syms.Symbols:
    return acorn_syms.load_files([str(DATA / n) for n in names])


class FormatTests(unittest.TestCase):
    def test_plain(self) -> None:
        s = load("game.sym")
        self.assertEqual(s.resolve("oswrch"), 0xFFEE)
        self.assertEqual(s.resolve("page"), 0x1900)
        self.assertEqual(s.resolve("rom_entry"), 0x8000)
        self.assertEqual(s.resolve("count"), 6400)

    def test_ld65_labels_and_debug(self) -> None:
        self.assertEqual(load("game.lbl").resolve("loop"), 0xC002)
        d = load("game.dbg")
        self.assertEqual((d.resolve("start"), d.resolve("loop")), (0xC000, 0xC002))
        self.assertIsNone(d.resolve("SCREEN"))  # an equate, not a label

    def test_beebasm(self) -> None:
        s = load("game.beebasm")
        self.assertEqual(s.resolve(".start"), 0x2000)
        self.assertEqual(s.resolve("._0.inner"), 0x2001)

    def test_addresses_above_64k_are_skipped(self) -> None:
        self.assertEqual(acorn_syms.parse_beebasm("[{'big':70000L,'ok':5L}]"), [("big", 70000), ("ok", 5)])
        s = acorn_syms.Symbols()
        for name, addr in acorn_syms.parse_beebasm("[{'big':70000L,'ok':5L}]"):
            s.add(name, addr)
        self.assertEqual(s.labels, [("ok", 5)])


class NameTests(unittest.TestCase):
    def setUp(self) -> None:
        self.s = load("game.lbl")

    def test_offsets(self) -> None:
        self.assertEqual(self.s.resolve("loop+3"), 0xC005)
        self.assertEqual(self.s.resolve("done-#3"), 0xC002)
        self.assertIsNone(self.s.resolve("nosuch"))
        self.assertIsNone(self.s.resolve("C000"))

    def test_nearest_below(self) -> None:
        self.assertEqual(self.s.name(0xC002), "loop")
        self.assertEqual(self.s.name(0xC009), "done+4")
        self.assertIsNone(self.s.name(0xBFFF))

    def test_ambiguous_name_is_refused(self) -> None:
        s = acorn_syms.Symbols()
        s.add("x", 0x1000)
        s.add("x", 0x2000)
        with self.assertRaisesRegex(acorn_syms.SymbolError, "x is ambiguous: &1000, &2000"):
            s.resolve("x")

    def test_plain_label_beats_a_local_one_at_the_same_address(self) -> None:
        s = acorn_syms.Symbols()
        s.add(".loc1", 0x2000)
        s.add("main", 0x2000)
        self.assertEqual(s.name(0x2001), "main+1")


class RewriteTests(unittest.TestCase):
    def setUp(self) -> None:
        self.s = load("game.lbl")

    def test_address_arguments(self) -> None:
        r = self.s.rewrite
        self.assertEqual(r("bp", ["add", "loop+2", "temp"]), ["add", "C004", "temp"])
        self.assertEqual(r("watch", ["add", "done", "1", "w"]), ["add", "C005", "1", "w"])
        self.assertEqual(r("watch", ["done", "4"]), ["C005", "4"])
        self.assertEqual(r("dis", ["start", "5"]), ["C000", "5"])
        self.assertEqual(r("peek", ["ram:done", "4"]), ["ram:C005", "4"])
        self.assertEqual(r("wait", ["pc", "loop", "500"]), ["pc", "C002", "500"])
        self.assertEqual(r("reg", ["pc", "start"]), ["pc", "C000"])
        self.assertEqual(r("reg", ["a", "start"]), ["a", "start"])
        self.assertEqual(r("mem", ["save", "start", "10", "f.bin"]), ["save", "C000", "10", "f.bin"])

    def test_numbers_and_other_commands_are_left_alone(self) -> None:
        self.assertEqual(self.s.rewrite("peek", ["70", "2"]), ["70", "2"])
        self.assertEqual(self.s.rewrite("get", ["start"]), ["start"])
        self.assertEqual(self.s.rewrite("watch", ["list"]), ["list"])

    def test_conditions(self) -> None:
        self.assertEqual(
            self.s.rewrite("bp", ["add", "start", "if", "A==5", "&&", "@loop", "!=", "0"]),
            ["add", "C000", "if", "A==5 && @&C002 != 0"])
        self.assertEqual(self.s.rewrite("eval", ["pc", ">=", "done"]), ["pc >= &C005"])
        self.assertEqual(self.s.rewrite("watch", ["add", "70", "1", "w", "if", "V==6"])[-1], "V==6")

    def test_hex_literals_are_not_labels(self) -> None:
        s = acorn_syms.Symbols()
        s.add("x1F", 0x1234)
        s.add("DEAD", 0x2000)
        self.assertEqual(s.rewrite("eval", ["A==0x1F"]), ["A==0x1F"])
        self.assertEqual(s.rewrite("eval", ["A==&1F", "&&", "x1F"]), ["A==&1F && &1234"])
        self.assertEqual(s.rewrite("eval", ["@$DEAD"]), ["@$DEAD"])
        self.assertEqual(s.rewrite("dis", ["DEAD"]), ["2000"])
        self.assertEqual(s.rewrite("dis", ["&DEAD"]), ["&DEAD"])

    def test_trace_range(self) -> None:
        self.assertEqual(self.s.rewrite("trace", ["range", "loop", "loop+10"]), ["range", "C002", "C012"])
        self.assertEqual(self.s.rewrite("trace", ["range", "off"]), ["range", "off"])
        self.assertEqual(self.s.rewrite("trace", ["get", "5"]), ["get", "5"])


class AnnotateTests(unittest.TestCase):
    def setUp(self) -> None:
        self.s = load("game.lbl")

    def test_distant_labels_are_not_used(self) -> None:
        s = acorn_syms.Symbols()
        s.add("DEAD", 0xDEAD)
        self.assertEqual(s.name(0xDEAD + 0x10), "DEAD+10")
        self.assertIsNone(s.name(0xC0FF))
        self.assertIsNone(s.name(0xDEAD + 0x400))

    def test_replies(self) -> None:
        a = self.s.annotate
        self.assertEqual(a("regs", [], "C003 00 01 02 FF"), "C003 <loop+1> 00 01 02 FF")
        self.assertEqual(a("status", [], "ok state=paused pc=C005 fields=4"),
                         "ok state=paused pc=C005 <done> fields=4")
        self.assertEqual(a("dis", ["C000"], "C000\tA9 00\tLDA #&00\nC002\t4C\tJMP &C000"),
                         "C000 <start>\tA9 00\tLDA #&00\nC002 <loop>\t4C\tJMP &C000")
        self.assertEqual(a("trace", ["get"], "C005 00 00 00 FF 24 05"), "C005 <done> 00 00 00 FF 24 05")
        self.assertEqual(a("bp", ["list"], "id=1 addr=C002 hits=0 on=1"), "id=1 addr=C002 <loop> hits=0 on=1")
        self.assertEqual(a("find", [], "ok 2 C000 C005"), "ok 2 C000 <start> C005 <done>")
        self.assertEqual(a("watched", [], "1 0070:C003:05"), "1 0070:C003 <loop+1>:05")
        self.assertEqual(a("peek", ["70", "2"], "0102"), "0102")


if __name__ == "__main__":
    unittest.main()
