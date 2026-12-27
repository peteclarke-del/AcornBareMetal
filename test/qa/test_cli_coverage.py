#!/usr/bin/env python3
"""Every command of the control port is documented and reachable from the
Python client and the command line."""

from __future__ import annotations

import pathlib
import re
import sys
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "tools"))

import acorn_ctl  # noqa: E402
import acorn_remote  # noqa: E402

# Commands the command line does not offer, and why.
NOT_ON_THE_COMMAND_LINE = {
    "auth": "the login the client makes itself from the password",
}


# Command line words that are not port commands, and what they do.
COMMAND_LINE_ONLY = {
    "mem": "save and load memory through peek and poke",
    "syncdir": "copy a local folder to the card",
    "type": "type a line through the key queue",
}


def port_commands() -> set[str]:
    """Names in the ctl_command_t tables of src/frontend."""
    names: set[str] = set()
    for source in (REPO_ROOT / "src" / "frontend").glob("*.c"):
        text = source.read_text()
        for table in re.finditer(r"ctl_command_t\s+\w+\[\]\s*=\s*\{(.*?)\};", text, re.S):
            names.update(re.findall(r'\{\s*"(\w+)"\s*,', table.group(1)))
    return names


def documented_commands() -> set[str]:
    """The first word of every backticked command in a first table column."""
    names: set[str] = set()
    for line in (REPO_ROOT / "docs" / "control.md").read_text().splitlines():
        match = re.match(r"\|\s*(`(?:[^|\\]|\\.)*)\|", line)
        if match:
            for span in re.findall(r"`([^`]+)`", match.group(1)):
                word = re.match(r"[a-z]\w*", span)
                if word:
                    names.add(word.group(0))
    return names


class CliCoverageTests(unittest.TestCase):
    def test_tables_are_found(self) -> None:
        self.assertGreater(len(port_commands()), 40)
        self.assertGreater(len(documented_commands()), 40)

    def test_documented(self) -> None:
        self.assertEqual(sorted(port_commands() - documented_commands()), [])

    def test_command_line(self) -> None:
        wanted = port_commands() - set(NOT_ON_THE_COMMAND_LINE)
        self.assertEqual(sorted(wanted - set(acorn_remote.COMMANDS)), [])
        self.assertEqual(sorted(set(acorn_remote.COMMANDS) - port_commands() - set(COMMAND_LINE_ONLY)), [])

    def test_python_client(self) -> None:
        methods = [name for name in dir(acorn_ctl.Client) if not name.startswith("_")]
        missing = [
            name for name in sorted(port_commands())
            if name not in acorn_ctl.RAW_COMMANDS
            and not any(m == name or m.startswith(name + "_") for m in methods)
        ]
        self.assertEqual(missing, [])
        self.assertEqual(
            sorted(acorn_ctl.RAW_COMMANDS - port_commands()), [], "stale raw command")


if __name__ == "__main__":
    unittest.main()
