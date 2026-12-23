import pathlib
import re
import sys
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "qa"))

import elk_cycles  # noqa: E402


class ElkContentionModel(unittest.TestCase):
    def test_scenario_counts_match_the_model(self):
        text = (ROOT / "test/scenarios/electron/contention.scn").read_text()
        expected = {int(m): int(v, 16) for m, v in
                    re.findall(r'expect_text "M(\d)=([0-9A-F]{4})"', text)}
        self.assertEqual(sorted(expected), list(range(7)))
        for mode, value in expected.items():
            counts = elk_cycles.count(mode)
            self.assertTrue(all(abs(c - value) <= 2 for c in counts),
                            (mode, value, counts))

    def test_modes_with_fetch_are_slower(self):
        self.assertLess(elk_cycles.count(0)[0], elk_cycles.count(4)[0])


if __name__ == "__main__":
    unittest.main()
