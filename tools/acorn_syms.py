"""Symbol files for the command line tools.

Reads the formats the VS Code extension reads: BeebAsm's label dictionary,
ld65 debug (`--dbgfile`) and label (`-Ln`) files, and plain `name = &ADDR`
lines. A Symbols object turns names into addresses in the arguments of a
control port command and addresses into `label+offset` in its replies.
"""

from __future__ import annotations

import pathlib
import re

REGISTERS = {"A", "X", "Y", "S", "PC", "P", "ROM", "V", "ADDR"}

# An address further than this above the nearest label is not named after it.
NAME_REACH = 0x400


class SymbolError(ValueError):
    pass


class Symbols:
    def __init__(self) -> None:
        self.labels: list[tuple[str, int]] = []
        self._by_name: dict[str, set[int]] = {}
        self._sorted: list[tuple[int, str]] | None = None

    def __bool__(self) -> bool:
        return bool(self.labels)

    def add(self, name: str, addr: int) -> None:
        if 0 <= addr <= 0xFFFF and (name, addr) not in self.labels:
            self.labels.append((name, addr))
            self._by_name.setdefault(name, set()).add(addr)
            self._sorted = None

    def load(self, path: str | pathlib.Path) -> None:
        for name, addr in parse_symbols(pathlib.Path(path).read_text("latin-1")):
            self.add(name, addr)

    def lookup(self, name: str) -> int | None:
        """The address of a label; an error when two differ."""
        found = self._by_name.get(name)
        if not found:
            return None
        if len(found) > 1:
            where = ", ".join(f"&{a:04X}" for a in sorted(found))
            raise SymbolError(f"{name} is ambiguous: {where}")
        return next(iter(found))

    def resolve(self, text: str) -> int | None:
        """The address for `name`, `name+N` or `name-N` (N in hex, `#` for
        decimal); None when text does not start with a known label."""
        match = re.fullmatch(r"([A-Za-z_.][\w.]*?)(?:([+-])(#?[0-9A-Fa-f]+))?", text)
        if not match:
            return None
        base = self.lookup(match.group(1))
        if base is None:
            return None
        offset = 0
        if match.group(3):
            digits = match.group(3)
            offset = int(digits[1:], 10) if digits.startswith("#") else int(digits, 16)
            if match.group(2) == "-":
                offset = -offset
        return (base + offset) & 0xFFFF

    def name(self, addr: int) -> str | None:
        """`label` or `label+N` for the nearest label at or below addr, within
        NAME_REACH bytes."""
        if self._sorted is None:
            self._sorted = sorted((a, n) for n, a in self.labels)
        best = None
        for at, name in self._sorted:
            if at > addr:
                break
            if best is None or at > best[0]:
                best = (at, name)
            elif at == best[0] and best[1].startswith(".") and not name.startswith("."):
                best = (at, name)
        if best is None or addr - best[0] >= NAME_REACH:
            return None
        return best[1] if best[0] == addr else f"{best[1]}+{addr - best[0]:X}"

    # Command lines --------------------------------------------------

    def address(self, text: str) -> str:
        """An address word with a label turned into hex; `SPACE:` is kept. A
        word that starts with `&`, `$` or `0x` is always hex."""
        space, colon, rest = text.rpartition(":")
        value = self.resolve(rest)
        return text if value is None else f"{space}{colon}{value:04X}"

    def expression(self, words: list[str]) -> list[str]:
        """Condition words with each known label as `&HEX`."""
        text = " ".join(words)

        def swap(match: re.Match[str]) -> str:
            token = match.group(0)
            if token.upper() in REGISTERS or not re.match(r"[A-Za-z_.]", token):
                return token
            value = self.lookup(token)
            return token if value is None else f"&{value:X}"

        return [re.sub(r"0[xX][0-9A-Fa-f]+|[&$][0-9A-Fa-f]+|[A-Za-z_.][\w.]*", swap, text)]

    def rewrite(self, command: str, args: list[str]) -> list[str]:
        """The arguments of a command with labels resolved."""
        out = list(args)

        def at(index: int) -> None:
            if index < len(out):
                out[index] = self.address(out[index])

        def condition() -> None:
            if "if" in out:
                i = out.index("if") + 1
                out[i:] = self.expression(out[i:])

        if command in ("dis", "peek", "poke", "find", "run"):
            at(0)
        elif command == "bp" and out[:1] == ["add"]:
            at(1)
            condition()
        elif command == "watch":
            if out[:1] == ["add"]:
                at(1)
                condition()
            elif out and out[0] not in ("del", "list", "clear"):
                at(0)
        elif command == "mem" and out[:1] in (["save"], ["load"]):
            at(1)
        elif command == "wait" and out[:1] == ["pc"]:
            at(1)
        elif command == "reg" and out[:1] and out[0].upper() == "PC":
            at(1)
        elif command == "trace" and out[:1] == ["range"]:
            at(1)
            at(2)
        elif command == "eval":
            out = self.expression(out)
        return out

    # Replies --------------------------------------------------------

    def annotate(self, command: str, args: list[str], text: str) -> str:
        """Add `<label+N>` after the addresses of a reply."""
        first = args[0] if args else ""
        if command == "dis" or (command == "trace" and first == "get"):
            pattern = r"^[0-9A-F]{4}(?=\s)"
        elif command in ("regs", "status"):
            pattern = r"^(?:ok )?(?:pc=)?[0-9A-F]{4}(?=\s)|\bpc=[0-9A-F]{4}\b"
        elif command in ("bp", "watch") and first == "list":
            pattern = r"\baddr=[0-9A-F]{4}\b"
        elif command == "find":
            pattern = r"(?<= )[0-9A-F]{4}\b"
        elif command == "watched":
            pattern = r"(?<=:)[0-9A-F]{4}(?=:)"
        else:
            return text

        def tag(match: re.Match[str]) -> str:
            name = self.name(int(match.group(0)[-4:], 16))
            return match.group(0) + (f" <{name}>" if name else "")

        return "\n".join(re.sub(pattern, tag, line) for line in text.split("\n"))


def parse_symbols(text: str) -> list[tuple[str, int]]:
    """(name, address) pairs from a symbol file; the format follows from its content."""
    if re.search(r"^\s*\[\{'", text, re.M):
        return parse_beebasm(text)
    if re.search(r"^version\s+major=", text, re.M):
        return parse_ld65_debug(text)
    if re.search(r"^al\s+[0-9A-Fa-f]+\s+\.", text, re.M):
        return parse_ld65_labels(text)
    return parse_plain(text)


def parse_beebasm(text: str) -> list[tuple[str, int]]:
    dicts = [x for x in text.splitlines() if re.match(r"\s*\[\{'", x)]
    out = []
    for name, value in re.findall(r"'((?:[^'\\]|\\.)*)':(-?\d+)L?", dicts[-1] if dicts else ""):
        out.append((re.sub(r"\\(.)", r"\1", name), int(value)))
    return out


def parse_ld65_debug(text: str) -> list[tuple[str, int]]:
    out = []
    for row in text.splitlines():
        if row.startswith("sym") and re.search(r"\btype=lab\b", row):
            name = re.search(r'\bname="([^"]*)"', row)
            value = re.search(r"\bval=(0[xX][0-9A-Fa-f]+|\d+)", row)
            if name and value:
                out.append((name.group(1), int(value.group(1), 0)))
    return out


def parse_ld65_labels(text: str) -> list[tuple[str, int]]:
    out = []
    for row in text.splitlines():
        match = re.match(r"al\s+([0-9A-Fa-f]+)\s+\.?(\S+)", row)
        if match:
            out.append((match.group(2), int(match.group(1), 16)))
    return out


def parse_plain(text: str) -> list[tuple[str, int]]:
    out = []
    pattern = re.compile(r"^\s*\.?([A-Za-z_][\w.]*)\s*(?:=|equ)\s*(&|\$|0x)?([0-9A-Fa-f]+)\s*(?:[;#].*)?$", re.I)
    for row in text.splitlines():
        match = pattern.match(row)
        if match:
            out.append((match.group(1), int(match.group(3), 16 if match.group(2) else 10)))
    return out


def load_files(paths: list[str]) -> Symbols:
    symbols = Symbols()
    for path in paths:
        symbols.load(path)
    return symbols
