"""The listing check run before BASIC is sent."""

from __future__ import annotations

import pathlib
import sys
import tempfile
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "tools"))

import basic_check  # noqa: E402


def found(text: str) -> list[tuple[int, str]]:
    return [(line, level) for line, level, _ in basic_check.check_listing(text)]


class ListingTests(unittest.TestCase):
    def test_clean_program(self) -> None:
        self.assertEqual(found('10PRINT "A;B"\n20 REM "never closed\n30*FX 4,1\n40GOTO 10\n'), [])

    def test_order_and_range(self) -> None:
        self.assertEqual(found("10A=1\n10A=2\n"), [(2, "error")])
        self.assertEqual(found("20A=1\n10A=2\n"), [(2, "error")])
        self.assertEqual(found("32768END\n"), [(1, "error")])
        self.assertEqual(found("32767END\n"), [])

    def test_unnumbered_among_numbered(self) -> None:
        self.assertEqual(found("10A=1\nPRINT A\n"), [(2, "error")])
        self.assertEqual(found("PRINT 1\nPRINT 2\n"), [])

    def test_open_string_is_a_warning(self) -> None:
        self.assertEqual(found('10PRINT "HI\n'), [(1, "warning")])
        self.assertEqual(found('10PRINT "A""B"\n'), [])

    def test_long_line(self) -> None:
        self.assertEqual(found("10A$=" + "1+" * 130 + "1\n"), [(1, "error")])

    def test_crlf(self) -> None:
        self.assertEqual(found("10A=1\r\n20A=2\r\n"), [])

    def test_main_exit_status(self) -> None:
        with tempfile.TemporaryDirectory() as d:
            path = pathlib.Path(d) / "p.bas"
            path.write_text('10PRINT "HI\n')
            self.assertEqual(basic_check.main([str(path)]), 0)
            path.write_text("10A=1\n5A=2\n")
            self.assertEqual(basic_check.main([str(path)]), 1)


@unittest.skipUnless(basic_check.basictool(), "build/basictool not built")
class TokeniserTests(unittest.TestCase):
    def test_high_byte_outside_string(self) -> None:
        with tempfile.TemporaryDirectory() as d:
            path = pathlib.Path(d) / "p.bas"
            path.write_bytes(b"10A=1\n20A\x90=2\n")
            self.assertEqual([(l, v) for l, v, _ in basic_check.check_file(path)], [(2, "error")])


if __name__ == "__main__":
    unittest.main()
