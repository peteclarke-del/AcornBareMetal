#!/usr/bin/env python3
"""Line and branch coverage per source file from gcov data.

Reads every .gcda under a build folder, runs gcov on it, merges the results of
all test binaries (a source file is compiled into many of them) and prints a
table of the files under src/, worst line coverage first, with a total.
"""

from __future__ import annotations

import argparse
import gzip
import json
import pathlib
import subprocess
import sys

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]


def merge_report(report: dict, files: dict) -> None:
    """Fold one gcov JSON document into files: path -> {lines, branches}."""
    for entry in report.get("files", []):
        path = pathlib.Path(entry["file"])
        if path.is_absolute():
            try:
                path = path.relative_to(REPO_ROOT)
            except ValueError:
                continue
        name = path.as_posix()
        if not name.startswith("src/"):
            continue
        slot = files.setdefault(name, {"lines": {}, "branches": {}})
        for line in entry.get("lines", []):
            number = line["line_number"]
            slot["lines"][number] = slot["lines"].get(number, 0) + line["count"]
            # A line with a different branch count in another binary (inline
            # code under #ifdef) is kept apart rather than mis-merged.
            width = len(line.get("branches", []))
            for index, branch in enumerate(line.get("branches", [])):
                key = (number, width, index)
                slot["branches"][key] = (slot["branches"].get(key, False)
                                         or branch["count"] > 0)


def summarise(files: dict) -> list[dict]:
    rows = []
    for name, slot in files.items():
        lines = len(slot["lines"])
        hit = sum(1 for count in slot["lines"].values() if count > 0)
        branches = len(slot["branches"])
        taken = sum(1 for flag in slot["branches"].values() if flag)
        rows.append({"file": name, "lines": lines, "hit": hit,
                     "branches": branches, "taken": taken})
    rows.sort(key=lambda r: (percent(r["hit"], r["lines"]), r["file"]))
    return rows


def percent(part: int, whole: int) -> float:
    return 100.0 * part / whole if whole else 100.0


def format_table(rows: list[dict]) -> str:
    out = [f"{'file':<46} {'lines':>13} {'line%':>6} {'branches':>13} {'br%':>6}"]
    total = {"lines": 0, "hit": 0, "branches": 0, "taken": 0}
    for row in rows:
        for key in total:
            total[key] += row[key]
        out.append(_row(row["file"], row))
    out.append(_row("TOTAL", total))
    return "\n".join(out) + "\n"


def _row(name: str, row: dict) -> str:
    return (f"{name:<46} {row['hit']:>6}/{row['lines']:<6} "
            f"{percent(row['hit'], row['lines']):>6.1f} "
            f"{row['taken']:>6}/{row['branches']:<6} "
            f"{percent(row['taken'], row['branches']):>6.1f}")


def collect(build: pathlib.Path) -> dict:
    files: dict = {}
    for gcda in sorted(build.rglob("*.gcda")):
        proc = subprocess.run(
            ["gcov", "--json-format", "--branch-probabilities", "--stdout",
             str(gcda)],
            cwd=REPO_ROOT, capture_output=True, check=False)
        if proc.returncode != 0:
            print(f"gcov failed on {gcda}", file=sys.stderr)
            continue
        data = proc.stdout
        if data[:2] == b"\x1f\x8b":
            data = gzip.decompress(data)
        for chunk in data.splitlines():
            if chunk.strip():
                merge_report(json.loads(chunk), files)
    return files


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--dir", default="build/cov")
    parser.add_argument("--out", default=None, help="text file (default DIR/coverage.txt)")
    args = parser.parse_args()
    build = REPO_ROOT / args.dir
    files = collect(build)
    if not files:
        print(f"no coverage data under {build}", file=sys.stderr)
        return 1
    text = format_table(summarise(files))
    (pathlib.Path(args.out) if args.out else build / "coverage.txt").write_text(text)
    sys.stdout.write(text)
    return 0


if __name__ == "__main__":
    sys.exit(main())
