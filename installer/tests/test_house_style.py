"""Prose rules for the installer's files, checked by machine."""

from __future__ import annotations

import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
TEXT_SUFFIXES = {".py", ".md", ".sh", ".xml", ".desktop", ".policy", ".svg"}

# Built from code points so this file passes its own test.
FORBIDDEN_CHARACTERS = {
    chr(0x2014): "em dash",
    chr(0x2013): "en dash",
    chr(0x201C): "curly quotation mark",
    chr(0x201D): "curly quotation mark",
    chr(0x2018): "curly apostrophe",
    chr(0x2019): "curly apostrophe",
}
FORBIDDEN_WORDS = ("seamless", "leverage", "robust", "delve", "effortless",
                   "cutting-edge", "powerful", "blazing")


def project_files() -> list[Path]:
    return [
        ROOT / "acorn-pi-installer",
        *(p for p in ROOT.rglob("*")
          if p.suffix in TEXT_SUFFIXES and "__pycache__" not in p.parts),
    ]


class HouseStyleTests(unittest.TestCase):
    def test_there_are_files_to_check(self) -> None:
        self.assertGreater(len(project_files()), 5)

    def test_no_typographic_dashes_or_curly_quotes(self) -> None:
        found = [
            f"{path.relative_to(ROOT)}: {name}"
            for path in project_files()
            for character, name in FORBIDDEN_CHARACTERS.items()
            if character in path.read_text(encoding="utf-8")
        ]
        self.assertEqual(found, [])

    def test_no_sales_vocabulary(self) -> None:
        found = [
            f"{path.relative_to(ROOT)}: {word}"
            for path in project_files()
            if path.name != Path(__file__).name
            for word in FORBIDDEN_WORDS
            if word in path.read_text(encoding="utf-8").lower()
        ]
        self.assertEqual(found, [])


if __name__ == "__main__":
    unittest.main()
