#!/usr/bin/env python3
"""Check a BBC BASIC listing before it is sent to the machine.

  basic_check.py FILE [--basic 2|4] [--format gnu]

Reports `FILE:LINE: error|warning: text`, one per problem, and exits 1 when
there is an error. The tokeniser (build/basictool, or $ACORN_BASICTOOL) judges
what it can: bytes the language cannot hold, lines too long once tokenised.
The listing itself is checked for what it cannot see: line numbers out of
range or order, unnumbered lines among numbered ones, and strings left open.
"""

from __future__ import annotations

import argparse
import os
import pathlib
import re
import subprocess
import sys
import tempfile

LINE_MAX = 251  # a tokenised line holds at most 251 bytes
NUMBER_MAX = 32767

Problem = tuple[int, str, str]  # line, "error" or "warning", text


def basictool() -> pathlib.Path | None:
    """The host tokeniser, when it is built."""
    named = os.environ.get("ACORN_BASICTOOL")
    path = pathlib.Path(named) if named else pathlib.Path(__file__).resolve().parents[1] / "build" / "basictool"
    return path if path.exists() else None


def open_string(text: str) -> bool:
    """True when a quote is left open before the end of the line. REM and a
    star command are literal to the end of the line."""
    if text.lstrip().startswith("*"):
        return False
    in_string = False
    i = 0
    while i < len(text):
        c = text[i]
        if c == '"':
            in_string = not in_string
        elif not in_string and text.startswith("REM", i) and not text[i - 1:i].isalnum():
            return False
        i += 1
    return in_string


def check_listing(text: str) -> list[Problem]:
    """Problems found in the listing alone."""
    problems: list[Problem] = []
    lines = text.replace("\r\n", "\n").replace("\r", "\n").split("\n")
    numbered = any(re.match(r"\s*\d+", l) for l in lines)
    last = -1
    for at, raw in enumerate(lines, 1):
        if not raw.strip():
            continue
        match = re.match(r"\s*(\d+)\s?(.*)", raw)
        if not match:
            if numbered:
                problems.append((at, "error", "no line number among numbered lines"))
            body = raw
        else:
            number = int(match.group(1))
            body = match.group(2)
            if number > NUMBER_MAX:
                problems.append((at, "error", f"line number {number} is above {NUMBER_MAX}"))
            elif number <= last:
                problems.append((at, "error", f"line number {number} does not follow {last}"))
            last = max(last, number)
        if len(body) > LINE_MAX:
            problems.append((at, "error", f"line is {len(body)} characters, over {LINE_MAX}"))
        if open_string(body):
            problems.append((at, "warning", 'string is not closed with "'))
    return problems


def check_tokeniser(path: pathlib.Path, version: str) -> list[Problem]:
    """What the host tokeniser says about the file; nothing when it is absent."""
    tool = basictool()
    if tool is None:
        return []
    with tempfile.TemporaryDirectory() as scratch:
        run = subprocess.run(
            [str(tool), "tok", "--basic", version, str(path), str(pathlib.Path(scratch) / "out")],
            capture_output=True, text=True, timeout=30)
    if run.returncode == 0:
        return []
    match = re.match(r"line (\d+): (.*)", run.stderr.strip())
    return [(int(match.group(1)), "error", match.group(2))] if match else [(0, "error", run.stderr.strip())]


def check_file(path: pathlib.Path, version: str = "2") -> list[Problem]:
    problems = check_listing(path.read_text("latin-1"))
    flagged = {line for line, level, _ in problems if level == "error"}
    problems += [p for p in check_tokeniser(path, version) if p[0] not in flagged]
    return sorted(problems)


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("file")
    parser.add_argument("--basic", choices=("2", "4"), default="2")
    ns = parser.parse_args(argv)
    problems = check_file(pathlib.Path(ns.file), ns.basic)
    for line, level, text in problems:
        print(f"{ns.file}:{line}: {level}: {text}")
    return 1 if any(level == "error" for _, level, _ in problems) else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
