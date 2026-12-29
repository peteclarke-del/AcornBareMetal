#!/usr/bin/env python3
"""Fail scenario waits that text typed earlier in the same scenario satisfies.

Typed keys are echoed on the screen, so a wait whose literal is part of an
earlier type step can pass before the command has run. A wait that is sound
anyway (the literal is printed again by the machine) is allowed by a
"# lint: allow echo" comment on the line before it.
"""

from __future__ import annotations

import argparse
import pathlib
import re
import sys

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
SCENARIO_ROOT = REPO_ROOT / "test" / "scenarios"
WAITS = ("run_until_text", "expect_text")
ALLOW = "lint: allow echo"
CLEARS = re.compile(r"\b(CLS|MODE)\b")


def unquote(rest: str) -> str | None:
    rest = rest.strip()
    if len(rest) < 2 or rest[0] != '"' or rest[-1] != '"':
        return None
    out = []
    body = rest[1:-1]
    i = 0
    while i < len(body):
        ch = body[i]
        if ch == "\\" and i + 1 < len(body):
            i += 1
            ch = {"r": "\r", "n": "\n"}.get(body[i], body[i])
        out.append(ch)
        i += 1
    return "".join(out)


def lint_text(text: str) -> list[tuple[int, str, str]]:
    """Return (line number, literal, typed line) for each void wait."""
    problems = []
    typed: list[str] = []
    pending: list[str] = []
    allowed = False
    in_steps = False
    for number, raw in enumerate(text.splitlines(), 1):
        line = raw.strip()
        if line.startswith("#"):
            allowed = allowed or ALLOW in line
            continue
        if not line:
            continue
        if not in_steps:
            in_steps = line == "steps:"
            continue
        command, _, rest = line.partition(" ")
        if command == "reset":
            if rest.strip() in ("cold", "warm"):
                typed = []
        elif command == "type":
            value = unquote(rest)
            if value is not None:
                parts = [part for part in value.split("\r") if part]
                if CLEARS.search(value):
                    # The screen clears when the line runs, at its return:
                    # a line still waiting for press RETURN has cleared
                    # nothing yet. The clearing line's own echo stays.
                    if value.endswith("\r"):
                        typed = []
                    else:
                        pending = parts[-1:]
                typed.extend(parts)
        elif command == "press" and rest.strip() == "RETURN" and pending:
            typed = pending
            pending = []
        elif command in WAITS:
            value = unquote(rest)
            if value and not allowed:
                for earlier in typed:
                    if value in earlier:
                        problems.append((number, value, earlier))
                        break
        allowed = False
    return problems


def lint_files(paths: list[pathlib.Path]) -> list[str]:
    report = []
    for path in paths:
        text = path.read_text(encoding="utf-8")
        for number, literal, earlier in lint_text(text):
            report.append(
                f"{path}:{number}: waits on {literal!r}, which the earlier "
                f"typed line {earlier!r} already puts on the screen"
            )
    return report


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("paths", nargs="*", type=pathlib.Path)
    args = parser.parse_args(argv)
    paths = args.paths or sorted(SCENARIO_ROOT.rglob("*.scn"))
    report = lint_files(paths)
    for line in report:
        print(line)
    return 1 if report else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
