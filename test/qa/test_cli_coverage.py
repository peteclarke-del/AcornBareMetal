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


def command_sources() -> dict[str, str]:
    """The text of the source file each port command is registered in."""
    where: dict[str, str] = {}
    for source in (REPO_ROOT / "src" / "frontend").glob("*.c"):
        text = source.read_text()
        for table in re.finditer(r"ctl_command_t\s+\w+\[\]\s*=\s*\{(.*?)\};", text, re.S):
            for name in re.findall(r'\{\s*"(\w+)"\s*,', table.group(1)):
                where[name] = text
    return where


def documented_forms() -> set[tuple[str, str]]:
    """(command, sub-command) for each documented `cmd sub ...` form whose
    second word is a plain lower-case word."""
    forms: set[tuple[str, str]] = set()
    for line in (REPO_ROOT / "docs" / "control.md").read_text().splitlines():
        match = re.match(r"\|\s*(`(?:[^|\\]|\\.)*)\|", line)
        for span in re.findall(r"`([^`]+)`", match.group(1)) if match else []:
            words = span.split()
            if len(words) > 1 and re.fullmatch(r"[a-z]\w*", words[0]) and re.fullmatch(r"[a-z]+", words[1]):
                forms.add((words[0], words[1]))
    return forms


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

    def test_documented_commands_exist(self) -> None:
        # The settings table of the same document is not a command table.
        stale = {n for n in documented_commands() - port_commands() if not n.startswith("control")}
        self.assertEqual(sorted(stale), [])

    def test_every_command_literal_is_in_a_table(self) -> None:
        # A command registered in another form than `ctl_command_t NAME[]`
        # would escape the checks above.
        found: set[str] = set()
        for source in (REPO_ROOT / "src" / "frontend").glob("ctl_*.c"):
            found.update(re.findall(r'\{\s*"(\w+)"\s*,\s*cmd_\w+', source.read_text()))
        self.assertEqual(sorted(found - port_commands()), [])

    def test_documented_sub_commands_are_handled(self) -> None:
        sources = command_sources()
        forms = documented_forms()
        self.assertIn(("profile", "get"), forms)
        missing = [f"{cmd} {sub}" for cmd, sub in sorted(forms)
                   if cmd in sources and f'"{sub}"' not in sources[cmd]]
        self.assertEqual(missing, [])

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
