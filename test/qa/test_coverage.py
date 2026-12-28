import pathlib
import sys
import unittest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[2] / "tools" / "qa"))
import coverage  # noqa: E402


def doc(name, lines):
    return {"files": [{"file": name, "lines": lines}]}


def line(number, count, branches=()):
    return {"line_number": number, "count": count,
            "branches": [{"count": c} for c in branches]}


class MergeTests(unittest.TestCase):
    def test_merges_binaries_and_ignores_other_trees(self):
        files = {}
        coverage.merge_report(doc("src/a.c", [line(1, 1, (1, 0)), line(2, 0)]), files)
        coverage.merge_report(doc("src/a.c", [line(1, 0, (0, 1)), line(2, 3)]), files)
        coverage.merge_report(doc("/usr/include/x.h", [line(1, 1)]), files)
        rows = coverage.summarise(files)
        self.assertEqual(len(rows), 1)
        self.assertEqual((rows[0]["lines"], rows[0]["hit"]), (2, 2))
        self.assertEqual((rows[0]["branches"], rows[0]["taken"]), (2, 2))

    def test_differing_branch_counts_are_not_merged(self):
        files = {}
        coverage.merge_report(doc("src/a.h", [line(1, 1, (1, 0))]), files)
        coverage.merge_report(doc("src/a.h", [line(1, 1, (0, 0, 1))]), files)
        row = coverage.summarise(files)[0]
        self.assertEqual((row["branches"], row["taken"]), (5, 2))

    def test_sorted_worst_first_with_total(self):
        files = {}
        coverage.merge_report(doc("src/good.c", [line(1, 1), line(2, 1)]), files)
        coverage.merge_report(doc("src/bad.c", [line(1, 1), line(2, 0)]), files)
        text = coverage.format_table(coverage.summarise(files))
        rows = text.splitlines()
        self.assertIn("src/bad.c", rows[1])
        self.assertIn("src/good.c", rows[2])
        self.assertTrue(rows[3].startswith("TOTAL"))
        self.assertIn("75.0", rows[3])


if __name__ == "__main__":
    unittest.main()
