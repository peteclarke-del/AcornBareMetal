"""The installer's list of optional parts, from tools/parts.py."""

from __future__ import annotations

import unittest
from unittest import mock

from acorn_installer import parts
from acorn_installer.card import make_card


class RowTests(unittest.TestCase):
    def test_every_part_has_its_licence_and_source(self) -> None:
        rows = {r.name: r for r in parts.rows()}
        self.assertEqual(set(rows), set(make_card.parts.PARTS))
        for row in rows.values():
            self.assertTrue(row.licence)
            self.assertTrue(row.enables)
        self.assertIn("97927fa932bb", rows["mastersd-rom"].source)
        self.assertIn("pinned", rows["mastersd-rom"].source)
        self.assertIn("built on this computer", rows["wifi"].source.lower())

    def test_missing_programs_are_reported(self) -> None:
        with mock.patch.object(make_card.parts, "missing_tools",
                               return_value=["beebasm"]), \
                mock.patch.object(make_card, "wifi_missing",
                                  return_value=["make"]):
            rows = {r.name: r for r in parts.rows()}
        self.assertEqual(rows["mastersd-rom"].missing, ("beebasm",))
        self.assertEqual(rows["wifi"].missing, ("make",))


if __name__ == "__main__":
    unittest.main()
