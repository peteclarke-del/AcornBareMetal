#!/usr/bin/env python3
"""Build the open synthetic ROMs, cassette captures and disc images.

The files follow docs/synthetic-fixtures.md. The builder needs only Python 3
and writes the logical asset index used by the scenario runner.
"""

from __future__ import annotations

import argparse
import datetime as _dt
import hashlib
import json
import os
import pathlib
import re
import sys
from typing import Callable, Iterable

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import make_mmb  # noqa: E402
import make_tapes  # noqa: E402

SCHEMA = 1
REPO_ROOT = pathlib.Path(__file__).resolve().parents[1]
DEFAULT_OUTPUT = REPO_ROOT / "build" / "fixtures"
DEFAULT_SCENARIOS = REPO_ROOT / "test" / "scenarios"
DEFAULT_PRIVATE_INDEX = REPO_ROOT / "build" / "asset-index.json"

OSWRCH = "$FFEE"
OSBYTE = "$FFF4"

# ---------------------------------------------------------------------------
# Small 6502 assembler: enough for the fixtures, with absolute addressing.


class AsmError(Exception):
    pass


OPCODES = {
    "LDA": {"imm": 0xA9, "abs": 0xAD, "absx": 0xBD, "absy": 0xB9,
            "izy": 0xB1, "izx": 0xA1},
    "LDX": {"imm": 0xA2, "abs": 0xAE, "absy": 0xBE},
    "LDY": {"imm": 0xA0, "abs": 0xAC, "absx": 0xBC},
    "STA": {"abs": 0x8D, "absx": 0x9D, "absy": 0x99,
            "izy": 0x91, "izx": 0x81},
    "STX": {"abs": 0x8E},
    "STY": {"abs": 0x8C},
    "ADC": {"imm": 0x69, "abs": 0x6D, "absx": 0x7D, "absy": 0x79,
            "izy": 0x71, "izx": 0x61},
    "SBC": {"imm": 0xE9, "abs": 0xED, "absx": 0xFD, "absy": 0xF9,
            "izy": 0xF1, "izx": 0xE1},
    "AND": {"imm": 0x29, "abs": 0x2D, "absx": 0x3D, "absy": 0x39,
            "izy": 0x31, "izx": 0x21},
    "ORA": {"imm": 0x09, "abs": 0x0D, "absx": 0x1D, "absy": 0x19,
            "izy": 0x11, "izx": 0x01},
    "EOR": {"imm": 0x49, "abs": 0x4D, "absx": 0x5D, "absy": 0x59,
            "izy": 0x51, "izx": 0x41},
    "CMP": {"imm": 0xC9, "abs": 0xCD, "absx": 0xDD, "absy": 0xD9,
            "izy": 0xD1, "izx": 0xC1},
    "CPX": {"imm": 0xE0, "abs": 0xEC},
    "CPY": {"imm": 0xC0, "abs": 0xCC},
    "BIT": {"abs": 0x2C},
    "INC": {"abs": 0xEE, "absx": 0xFE},
    "DEC": {"abs": 0xCE, "absx": 0xDE},
    "ASL": {"acc": 0x0A, "abs": 0x0E},
    "LSR": {"acc": 0x4A, "abs": 0x4E},
    "ROL": {"acc": 0x2A, "abs": 0x2E},
    "ROR": {"acc": 0x6A, "abs": 0x6E},
    "JMP": {"abs": 0x4C, "ind": 0x6C},
    "JSR": {"abs": 0x20},
}
IMPLIED = {
    "RTS": 0x60, "RTI": 0x40, "NOP": 0xEA, "CLC": 0x18, "SEC": 0x38,
    "CLI": 0x58, "SEI": 0x78, "CLD": 0xD8, "SED": 0xF8, "CLV": 0xB8,
    "TAX": 0xAA, "TXA": 0x8A, "TAY": 0xA8, "TYA": 0x98, "TXS": 0x9A,
    "TSX": 0xBA, "INX": 0xE8, "DEX": 0xCA, "INY": 0xC8, "DEY": 0x88,
    "PHA": 0x48, "PLA": 0x68, "PHP": 0x08, "PLP": 0x28,
}
BRANCHES = {
    "BPL": 0x10, "BMI": 0x30, "BVC": 0x50, "BVS": 0x70,
    "BCC": 0x90, "BCS": 0xB0, "BNE": 0xD0, "BEQ": 0xF0,
}
INVERSE_BRANCH = {
    "BPL": "BMI", "BMI": "BPL", "BVC": "BVS", "BVS": "BVC",
    "BCC": "BCS", "BCS": "BCC", "BNE": "BEQ", "BEQ": "BNE",
}
IDENT_RE = re.compile(r"^[A-Za-z_][A-Za-z0-9_]*$")


def _expand_branches(source: str) -> str:
    """Turn each conditional branch into an inverted skip plus JMP.

    This keeps labels clear of the 6502 +/-127 byte branch range without
    needing a relaxation pass. The ROM code is small, so the extra bytes do
    not matter.
    """
    out: list[str] = []
    counter = 0
    branch_re = re.compile(r"^(\s*)(BPL|BMI|BVC|BVS|BCC|BCS|BNE|BEQ)\s+(\S+)\s*$")
    for line in source.splitlines():
        match = branch_re.match(line)
        if not match:
            out.append(line)
            continue
        indent, mnemonic, target = match.groups()
        # Only distant error exits need the long form. Keep ordinary loops
        # and the canonical ROMFS RUNME byte sequence as short branches.
        if not (target.startswith("fail") or
                target.startswith("mode_") or target == "pair_fail"):
            out.append(line)
            continue
        skip = f"__br_skip_{counter}"
        counter += 1
        out.append(f"{indent}{INVERSE_BRANCH[mnemonic]} {skip}")
        out.append(f"{indent}JMP {target}")
        out.append(f"{skip}:")
    return "\n".join(out) + "\n"


def _split_outside_quotes(text: str, separator: str) -> list[str]:
    parts: list[str] = []
    start = 0
    quote = False
    for index, char in enumerate(text):
        if char == '"':
            quote = not quote
        elif char == separator and not quote:
            parts.append(text[start:index])
            start = index + 1
    parts.append(text[start:])
    return parts


def _parse_string_literal(text: str) -> str:
    text = text.strip()
    if len(text) < 2 or text[0] != '"' or text[-1] != '"':
        raise AsmError(f"expected quoted string: {text!r}")
    body = text[1:-1]
    out: list[str] = []
    index = 0
    while index < len(body):
        char = body[index]
        if char == "\\":
            index += 1
            if index >= len(body):
                raise AsmError("unterminated escape")
            char = body[index]
            mapping = {"n": "\n", "r": "\r", "t": "\t", "\\": "\\", '"': '"'}
            out.append(mapping.get(char, char))
        else:
            out.append(char)
        index += 1
    return "".join(out)


def _eval_expr(text: str, symbols: dict[str, int], pc: int) -> int:
    text = text.strip()
    if not text:
        raise AsmError("empty expression")
    # Support simple binary plus/minus outside of hex digits.
    depth = 0
    split_at = -1
    op = ""
    quote = False
    for index, char in enumerate(text):
        if char == '"':
            quote = not quote
        elif not quote:
            if char == "(":
                depth += 1
            elif char == ")":
                depth -= 1
            elif depth == 0 and char in "+-" and index > 0:
                split_at = index
                op = char
    if split_at > 0:
        left = _eval_expr(text[:split_at], symbols, pc)
        right = _eval_expr(text[split_at + 1:], symbols, pc)
        return left + right if op == "+" else left - right
    if text[0] == "<":
        return _eval_expr(text[1:], symbols, pc) & 0xFF
    if text[0] == ">":
        return (_eval_expr(text[1:], symbols, pc) >> 8) & 0xFF
    if text == "*":
        return pc
    if text.startswith("$"):
        return int(text[1:], 16)
    if text.startswith("%"):
        return int(text[1:], 2)
    if len(text) == 3 and text[0] == "'" and text[2] == "'":
        return ord(text[1])
    if text.isdigit():
        return int(text, 10)
    if IDENT_RE.match(text):
        if text not in symbols:
            raise AsmError(f"unknown symbol {text}")
        return symbols[text]
    raise AsmError(f"bad expression {text!r}")


def _strip_comment(line: str) -> str:
    quote = False
    for index, char in enumerate(line):
        if char == '"':
            quote = not quote
        elif char == ";" and not quote:
            return line[:index]
    return line


def _parse_operand(mnemonic: str, operand: str) -> tuple[str, str]:
    operand = operand.strip()
    if mnemonic in BRANCHES:
        if not operand:
            raise AsmError(f"{mnemonic} needs a target")
        return "rel", operand
    if not operand:
        if mnemonic not in IMPLIED:
            raise AsmError(f"{mnemonic} needs an operand")
        return "imp", ""
    if operand.upper() == "A" and mnemonic in OPCODES and "acc" in OPCODES[mnemonic]:
        return "acc", ""
    if operand.startswith("#"):
        return "imm", operand[1:].strip()
    if operand.startswith("("):
        close = operand.find(")")
        if close < 0:
            raise AsmError(f"bad indirect operand {operand!r}")
        tail = operand[close + 1:].strip()
        inside = operand[1:close].strip()
        if tail.upper() == ",Y":
            return "izy", inside
        if tail == "":
            if inside.upper().endswith(",X"):
                return "izx", inside[:-2].strip()
            return "ind", inside
        raise AsmError(f"bad indirect operand {operand!r}")
    upper = operand.upper()
    if upper.endswith(",X"):
        return "absx", operand[:-2].strip()
    if upper.endswith(",Y"):
        return "absy", operand[:-2].strip()
    return "abs", operand


class Assembler:
    def __init__(self, origin: int, constants: dict[str, int] | None = None):
        self.origin = origin
        self.constants = dict(constants or {})
        self.symbols: dict[str, int] = {}

    def assemble(self, source: str, label: str = "") -> bytes:
        source = _expand_branches(source)
        statements: list[tuple[int, str, object, int]] = []
        symbols = dict(self.constants)
        pc = self.origin

        for line_no, raw in enumerate(source.splitlines(), 1):
            line = _strip_comment(raw).strip()
            if not line:
                continue
            # Labels may appear before an instruction or alone.
            while True:
                match = re.match(r"^([A-Za-z_][A-Za-z0-9_]*):\s*(.*)$", line)
                if not match:
                    break
                symbols[match.group(1)] = pc
                line = match.group(2).strip()
                if not line:
                    break
            if not line:
                continue
            # Symbol assignment NAME = expr.
            assign = re.match(r"^([A-Za-z_][A-Za-z0-9_]*)\s*=\s*(.+)$", line)
            if assign and not line.startswith("."):
                symbols[assign.group(1)] = _eval_expr(
                    assign.group(2), symbols, pc)
                continue
            if line.startswith("."):
                parts = line.split(None, 1)
                directive = parts[0].lower()
                arg = parts[1].strip() if len(parts) > 1 else ""
                if directive == ".byte":
                    values: list[int] = []
                    for item in _split_outside_quotes(arg, ","):
                        item = item.strip()
                        if item.startswith('"'):
                            values.extend(_parse_string_literal(item)
                                          .encode("ascii"))
                        elif item:
                            values.append(0)  # resolved in pass 2
                    size = len(values)
                    statements.append((pc, "byte", arg, line_no))
                elif directive == ".word":
                    items = [item.strip() for item in
                             _split_outside_quotes(arg, ",") if item.strip()]
                    size = 2 * len(items)
                    statements.append((pc, "word", arg, line_no))
                elif directive == ".ascii":
                    text = _parse_string_literal(arg)
                    size = len(text.encode("ascii"))
                    statements.append((pc, "ascii", arg, line_no))
                elif directive == ".res":
                    size = _eval_expr(arg, symbols, pc)
                    if size < 0:
                        raise AsmError("negative .res")
                    statements.append((pc, "res", size, line_no))
                else:
                    raise AsmError(f"unknown directive {directive}")
                pc += size
                continue
            parts = line.split(None, 1)
            mnemonic = parts[0].upper()
            operand = parts[1].strip() if len(parts) > 1 else ""
            if mnemonic in BRANCHES:
                mode, _ = _parse_operand(mnemonic, operand)
                size = 2
            elif mnemonic in IMPLIED:
                if operand:
                    raise AsmError(f"{mnemonic} takes no operand")
                mode, size = "imp", 1
            elif mnemonic in OPCODES:
                mode, _ = _parse_operand(mnemonic, operand)
                if mode not in OPCODES[mnemonic]:
                    raise AsmError(f"{mnemonic} does not support {mode}")
                size = {
                    "imp": 1, "acc": 1, "imm": 2, "rel": 2,
                    "abs": 3, "absx": 3, "absy": 3,
                    "izy": 2, "izx": 2, "ind": 3,
                }[mode]
            else:
                raise AsmError(f"unknown instruction {mnemonic} (line {line_no})")
            statements.append((pc, "instr", (mnemonic, operand), line_no))
            pc += size

        self.symbols = symbols
        out = bytearray()
        for address, kind, payload, line_no in statements:
            if len(out) < address - self.origin:
                out.extend(b"\x00" * (address - self.origin - len(out)))
            try:
                if kind == "byte":
                    for item in _split_outside_quotes(str(payload), ","):
                        item = item.strip()
                        if not item:
                            continue
                        if item.startswith('"'):
                            out.extend(_parse_string_literal(item)
                                       .encode("ascii"))
                        else:
                            out.append(_eval_expr(item, symbols, address) & 0xFF)
                elif kind == "word":
                    for item in _split_outside_quotes(str(payload), ","):
                        item = item.strip()
                        if not item:
                            continue
                        value = _eval_expr(item, symbols, address) & 0xFFFF
                        out.extend([value & 0xFF, value >> 8])
                elif kind == "ascii":
                    out.extend(_parse_string_literal(str(payload))
                               .encode("ascii"))
                elif kind == "res":
                    out.extend(b"\x00" * int(payload))
                elif kind == "instr":
                    mnemonic, operand = payload  # type: ignore[misc]
                    if mnemonic in BRANCHES:
                        _, target_text = _parse_operand(mnemonic, operand)
                        target = _eval_expr(target_text, symbols, address)
                        offset = target - (address + 2)
                        if not -128 <= offset <= 127:
                            raise AsmError(
                                f"branch out of range at line {line_no}: "
                                f"{target_text} ({offset})")
                        out.extend([BRANCHES[mnemonic], offset & 0xFF])
                    elif mnemonic in IMPLIED:
                        out.append(IMPLIED[mnemonic])
                    else:
                        mode, expr = _parse_operand(mnemonic, operand)
                        opcode = OPCODES[mnemonic][mode]
                        out.append(opcode)
                        if mode == "acc":
                            pass
                        elif mode == "imm":
                            out.append(_eval_expr(expr, symbols, address) & 0xFF)
                        elif mode in ("abs", "absx", "absy", "ind"):
                            value = _eval_expr(expr, symbols, address) & 0xFFFF
                            out.extend([value & 0xFF, value >> 8])
                        elif mode in ("izy", "izx"):
                            value = _eval_expr(expr, symbols, address) & 0xFF
                            out.append(value)
                        else:
                            raise AsmError(f"unhandled mode {mode}")
            except AsmError as exc:
                raise AsmError(f"{label} line {line_no}: {exc}") from exc
        return bytes(out)


# ---------------------------------------------------------------------------
# Common ROM pieces and header builder.


def make_header(image: bytearray, title: str, rom_type: int,
                language: bool = True, service: bool = True) -> None:
    if language:
        image[0:3] = bytes([0x4C, 0x00, 0x81])
    if service:
        image[3:6] = bytes([0x4C, 0x00, 0x81])
    image[6] = rom_type
    image[8] = 0x01
    offset = 9
    title_bytes = title.encode("ascii")
    if len(title_bytes) + offset >= 0x100:
        raise AsmError("title is too long")
    image[offset:offset + len(title_bytes)] = title_bytes
    offset += len(title_bytes)
    image[offset] = 0
    offset += 1
    version = b"1.00"
    image[offset:offset + len(version)] = version
    version_end = offset + len(version)
    image[version_end] = 0
    image[7] = version_end
    offset = version_end + 1
    copyright_text = b"(C)2026 Synthetic"
    image[offset:offset + len(copyright_text)] = copyright_text
    image[offset + len(copyright_text)] = 0


def rom_from_source(title: str, rom_type: int, source: str,
                    language: bool = True, service: bool = True,
                    constants: dict[str, int] | None = None,
                    extra_bytes: dict[int, int] | None = None) -> bytes:
    image = bytearray(16384)
    make_header(image, title, rom_type, language, service)
    assembler = Assembler(0x8100, constants)
    code = assembler.assemble(source, title)
    if 0x0100 + len(code) > 0x3F00:
        raise AsmError(f"{title}: code overlaps the mode block")
    image[0x0100:0x0100 + len(code)] = code
    for offset, value in (extra_bytes or {}).items():
        image[offset] = value
    return bytes(image)


def puts_call(label: str) -> str:
    return (
        f"    LDA #<{label}\n"
        f"    STA $F0\n"
        f"    LDA #>{label}\n"
        f"    STA $F1\n"
        f"    JSR print_ptr\n"
    )


PRINT_ROUTINE = """
print_ptr:
    LDY #0
print_loop:
    LDA ($F0),Y
    BEQ print_done
    JSR OSWRCH
    INY
    BNE print_loop
print_done:
    RTS
"""


def string_data(label: str, text: str, cr: bool = True) -> str:
    lines = [f"{label}:", f'    .ascii "{text}"']
    if cr:
        lines.append("    .byte 13,0")
    else:
        lines.append("    .byte 0")
    return "\n".join(lines) + "\n"


def mode_compare_routine() -> str:
    return """
cmp_mode:
    LDY #0
cmp_mode_loop:
    LDA $BF00,Y
    CMP ($F2),Y
    BNE cmp_mode_no
    CMP #0
    BEQ cmp_mode_yes
    INY
    BNE cmp_mode_loop
cmp_mode_yes:
    LDA #1
    RTS
cmp_mode_no:
    LDA #0
    RTS
"""


def mode_check(label: str, target: str) -> str:
    return (
        f"    LDA #<{label}\n"
        f"    STA $F2\n"
        f"    LDA #>{label}\n"
        f"    STA $F3\n"
        f"    JSR cmp_mode\n"
        f"    BNE {target}\n"
    )


def fail_code_routine(fail_string_label: str) -> str:
    return f"""
fail_code:
    PHA
{puts_call(fail_string_label)}    PLA
    CLC
    ADC #$30
    JSR OSWRCH
    LDA #13
    JSR OSWRCH
fail_halt:
    JMP fail_halt
"""


def embed_bytes(label: str, data: bytes) -> str:
    lines = [f"{label}:"]
    for start in range(0, len(data), 16):
        chunk = data[start:start + 16]
        lines.append("    .byte " + ",".join(f"${value:02X}" for value in chunk))
    return "\n".join(lines) + "\n"


# ---------------------------------------------------------------------------
# ROM 1: synthetic_memory_paging_rom


def build_memory_paging_rom() -> bytes:
    helper_source = """
helper:
; check 2: ROMSEL readback
    LDA #$08
    STA $FE30
    LDA $FE30
    CMP #$08
    BNE fail2
    LDA #$88
    STA $FE30
    LDA $FE30
    CMP #$88
    BNE fail2
    LDA #$08
    STA $FE30

; check 3: slot 0 RAM signature and 256-byte pattern at $9100
    LDA #$00
    STA $FE30
    LDA #$A5
    STA $9000
    LDA #$5A
    STA $9001
    LDX #0
c3_write:
    TXA
    STA $9100,X
    INX
    BNE c3_write
    LDA $9000
    CMP #$A5
    BNE fail3
    LDA $9001
    CMP #$5A
    BNE fail3
    LDX #0
c3_read:
    TXA
    CMP $9100,X
    BNE fail3
    INX
    BNE c3_read

; check 4: slot 1 RAM is separate and slot 0 survives
    LDA #$01
    STA $FE30
    LDA $9000
    CMP #$A5
    BNE c4_sig_ok
    LDA $9001
    CMP #$5A
    BEQ fail4
c4_sig_ok:
    LDA #$3C
    STA $9000
    LDA #$C3
    STA $9001
    LDX #0
c4_write:
    TXA
    EOR #$FF
    STA $9100,X
    INX
    BNE c4_write
    LDA #$00
    STA $FE30
    LDA $9000
    CMP #$A5
    BNE fail4
    LDA $9001
    CMP #$5A
    BNE fail4
    LDX #0
c4_read:
    TXA
    CMP $9100,X
    BNE fail4
    INX
    BNE c4_read

; check 5: ANDY overlay with ROMSEL bit 7
    LDA #$88
    STA $FE30
    LDA #$5A
    STA $8800
    LDA $8800
    CMP #$5A
    BNE fail5
    LDA #$08
    STA $FE30
    LDA $8800
    CMP #$00
    BNE fail5

; check 6: HAZEL overlay with ACCCON Y
    LDA $FE34
    ORA #$08
    STA $FE34
    LDA #$3C
    STA $C100
    LDA $C100
    CMP #$3C
    BNE fail6
    LDA $FE34
    AND #$F7
    STA $FE34
    LDA $C100
    CMP #$00
    BNE fail6

; check 7: shadow X
    LDA $FE34
    AND #$F8
    STA $FE34
    LDA #$01
    STA $3000
    LDA $FE34
    ORA #$04
    STA $FE34
    LDA #$02
    STA $3000
    LDA $FE34
    AND #$FB
    STA $FE34
    LDA $3000
    CMP #$01
    BNE fail7
    LDA $FE34
    ORA #$04
    STA $FE34
    LDA $3000
    CMP #$02
    BNE fail7

; check 8: shadow E writes through HAZEL helper at $C000
    LDA $FE34
    AND #$F8
    ORA #$08
    STA $FE34
    LDA #$A9
    STA $C000
    LDA #$03
    STA $C001
    LDA #$8D
    STA $C002
    LDA #$00
    STA $C003
    LDA #$30
    STA $C004
    LDA #$60
    STA $C005
    LDA $FE34
    ORA #$02
    STA $FE34
    JSR $C000
    LDA $3000
    CMP #$01
    BNE fail8
    LDA $FE34
    ORA #$04
    STA $FE34
    LDA $3000
    CMP #$03
    BNE fail8
    LDA $FE34
    AND #$F0
    STA $FE34
    LDA #$08
    STA $FE30
    LDA #0
    RTS

fail2:
    LDA #2
    RTS
fail3:
    LDA #3
    RTS
fail4:
    LDA #4
    RTS
fail5:
    LDA #5
    RTS
fail6:
    LDA #6
    RTS
fail7:
    LDA #7
    RTS
fail8:
    LDA #8
    RTS
"""
    helper_asm = Assembler(0x0900)
    helper = helper_asm.assemble(helper_source, "memory_paging helper")
    helper_symbols = helper_asm.symbols
    source = (
        "main:\n"
        "    LDA $BF00\n"
        "    BEQ mode_ok\n"
        + mode_check("mode_name", "mode_ok")
        + "    LDA #1\n"
        "    JMP fail_code\n"
        "mode_ok:\n"
        + puts_call("msg_ready")
        + "    LDA $BF00\n"
        "    STA $F4\n"
        "    LDA #$5A\n"
        "    STA $BF00\n"
        "    LDA $BF00\n"
        "    CMP $F4\n"
        "    BEQ check1_ok\n"
        "    LDA #1\n"
        "    JMP fail_code\n"
        "check1_ok:\n"
        "    LDA #<helper_src\n"
        "    STA $F6\n"
        "    LDA #>helper_src\n"
        "    STA $F7\n"
        "    LDA #$00\n"
        "    STA $F8\n"
        "    LDA #$09\n"
        "    STA $F9\n"
        "    LDA #<HELPER_LEN\n"
        "    STA $FA\n"
        "    LDA #>HELPER_LEN\n"
        "    STA $FB\n"
        "    LDY #0\n"
        "copy_helper:\n"
        "    LDA ($F6),Y\n"
        "    STA ($F8),Y\n"
        "    INC $F6\n"
        "    BNE copy_s1\n"
        "    INC $F7\n"
        "copy_s1:\n"
        "    INC $F8\n"
        "    BNE copy_s2\n"
        "    INC $F9\n"
        "copy_s2:\n"
        "    LDA $FA\n"
        "    BNE copy_dec\n"
        "    DEC $FB\n"
        "copy_dec:\n"
        "    DEC $FA\n"
        "    LDA $FA\n"
        "    ORA $FB\n"
        "    BNE copy_helper\n"
        "    JSR HELPER_ENTRY\n"
        "    BEQ check9\n"
        "    JMP fail_code\n"
        "check9:\n"
        "    LDA #$05\n"
        "    STA $FE34\n"
        "    LDX #0\n"
        "    LDA #$20\n"
        "clr_lynne:\n"
        "    STA $7C00,X\n"
        "    STA $7D00,X\n"
        "    STA $7E00,X\n"
        "    STA $7F00,X\n"
        "    INX\n"
        "    BNE clr_lynne\n"
        + puts_call("msg_pass")
        + "halt:\n"
        "    JMP halt\n"
        + fail_code_routine("msg_fail")
        + PRINT_ROUTINE
        + mode_compare_routine()
        + string_data("mode_name", "memory_paging", cr=False)
        + string_data("msg_ready", "PAGING READY")
        + string_data("msg_pass", "MEMORY PAGING PASS")
        + string_data("msg_fail", "PAGING FAIL ")
        + embed_bytes("helper_src", helper)
    )
    constants = {
        "HELPER_LEN": len(helper),
        "HELPER_ENTRY": helper_symbols["helper"],
        "OSWRCH": int(OSWRCH[1:], 16),
    }
    return rom_from_source("SYNTH PAGING", 0xC2, source,
                           constants=constants)


# ---------------------------------------------------------------------------
# ROM 2: synthetic_rs423_rom


def build_rs423_rom() -> bytes:
    wait_tdre = """
wait_tdre:
    LDX #$FF
wt_outer:
    LDY #$FF
wt_inner:
    LDA $FE08
    AND #$02
    BNE wt_yes
    DEY
    BNE wt_inner
    DEX
    BNE wt_outer
    LDA #0
    RTS
wt_yes:
    LDA #1
    RTS
"""
    delay_loop = """
delay_loop:
    LDX #$FF
dl_outer:
    LDY #$00
dl_inner:
    DEY
    BNE dl_inner
    DEX
    BNE dl_outer
    RTS
"""
    mode_acia = (
        "mode_acia:\n"
        "    LDA #$03\n"
        "    STA $FE08\n"
        "    LDA $FE08\n"
        "    AND #$02\n"
        "    BEQ fail_acia1\n"
        "    LDA $FE08\n"
        "    AND #$01\n"
        "    BNE fail_acia1\n"
        "    LDA #$56\n"
        "    STA $FE08\n"
        "    LDA $FE08\n"
        "    AND #$02\n"
        "    BEQ fail_acia2\n"
        "    LDA $FE08\n"
        "    AND #$01\n"
        "    BNE fail_acia2\n"
        "    LDA #$55\n"
        "    STA $FE09\n"
        "    JSR wait_tdre\n"
        "    BEQ fail_acia3\n"
        "    LDA $FE08\n"
        "    STA $F4\n"
        "    LDA $FE0A\n"
        "    CMP $F4\n"
        "    BNE fail_acia4\n"
        "    LDA $FE0C\n"
        "    CMP $F4\n"
        "    BNE fail_acia4\n"
        "    LDA #$03\n"
        "    STA $FE08\n"
        "    LDA $FE08\n"
        "    AND #$71\n"
        "    BNE fail_acia5\n"
        + puts_call("msg_acia_pass")
        + "    JMP done\n"
        "fail_acia1:\n    LDA #1\n    JMP fail_acia\n"
        "fail_acia2:\n    LDA #2\n    JMP fail_acia\n"
        "fail_acia3:\n    LDA #3\n    JMP fail_acia\n"
        "fail_acia4:\n    LDA #4\n    JMP fail_acia\n"
        "fail_acia5:\n    LDA #5\n"
        "fail_acia:\n"
        "    PHA\n"
        + puts_call("msg_acia_fail")
        + "    PLA\n"
        "    CLC\n"
        "    ADC #$30\n"
        "    JSR OSWRCH\n"
        "    LDA #13\n"
        "    JSR OSWRCH\n"
        "    JMP halt\n"
    )
    mode_baud = (
        "mode_baud:\n"
        "    LDA #0\n"
        "    STA $F4\n"
        "baud_code_loop:\n"
        "    LDA $F4\n"
        "    ASL A\n"
        "    ASL A\n"
        "    ASL A\n"
        "    ORA $F4\n"
        "    ORA #$40\n"
        "    STA $FE10\n"
        "    LDA #0\n"
        "    STA $F5\n"
        "baud_fmt_loop:\n"
        "    LDA $F5\n"
        "    ASL A\n"
        "    ASL A\n"
        "    ORA #$16\n"
        "    STA $FE08\n"
        "    LDA #$55\n"
        "    STA $FE09\n"
        "    JSR wait_tdre\n"
        "    BEQ fail_baud1\n"
        "    LDA $FE08\n"
        "    AND #$70\n"
        "    BNE fail_baud2\n"
        "    INC $F5\n"
        "    LDA $F5\n"
        "    CMP #8\n"
        "    BNE baud_fmt_loop\n"
        "    INC $F4\n"
        "    LDA $F4\n"
        "    CMP #8\n"
        "    BNE baud_code_loop\n"
        + puts_call("msg_baud_pass")
        + "    JMP done\n"
        "fail_baud1:\n    LDA #1\n    JMP fail_baud\n"
        "fail_baud2:\n    LDA #2\n"
        "fail_baud:\n"
        "    PHA\n"
        + puts_call("msg_baud_fail")
        + "    PLA\n"
        "    CLC\n"
        "    ADC #$30\n"
        "    JSR OSWRCH\n"
        "    LDA #13\n"
        "    JSR OSWRCH\n"
        "    JMP halt\n"
    )
    mode_flow = (
        "mode_flow:\n"
        "    LDA #$40\n"
        "    STA $FE10\n"
        "    LDA #$16\n"
        "    STA $FE08\n"
        "    LDA #$55\n"
        "    STA $FE09\n"
        "    LDX #$FF\n"
        "flow_wait_outer:\n"
        "    LDY #$FF\n"
        "flow_wait_inner:\n"
        "    LDA $FE08\n"
        "    AND #$02\n"
        "    BNE fail_flow1\n"
        "    DEY\n"
        "    BNE flow_wait_inner\n"
        "    DEX\n"
        "    BNE flow_wait_outer\n"
        + puts_call("msg_tx_blocked")
        + "flow_wait_cts:\n"
        "    LDX #$FF\n"
        "flow_cts_outer:\n"
        "    LDY #$FF\n"
        "flow_cts_inner:\n"
        "    LDA $FE08\n"
        "    AND #$08\n"
        "    BNE flow_cts_seen\n"
        "    DEY\n"
        "    BNE flow_cts_inner\n"
        "    DEX\n"
        "    BNE flow_cts_outer\n"
        "    JMP fail_flow2\n"
        "flow_cts_seen:\n"
        "    JSR wait_tdre\n"
        "    BEQ fail_flow2\n"
        "    LDA #$76\n"
        "    STA $FE08\n"
        "    JSR delay_loop\n"
        "    LDA #$16\n"
        "    STA $FE08\n"
        "    LDA $FE08\n"
        "    AND #$70\n"
        "    BNE fail_flow3\n"
        + puts_call("msg_flow_pass")
        + "    JMP done\n"
        "fail_flow1:\n    LDA #1\n    JMP fail_flow\n"
        "fail_flow2:\n    LDA #2\n    JMP fail_flow\n"
        "fail_flow3:\n    LDA #3\n"
        "fail_flow:\n"
        "    PHA\n"
        + puts_call("msg_flow_fail")
        + "    PLA\n"
        "    CLC\n"
        "    ADC #$30\n"
        "    JSR OSWRCH\n"
        "    LDA #13\n"
        "    JSR OSWRCH\n"
        "    JMP halt\n"
    )
    mode_overrun = (
        "mode_overrun:\n"
        "    LDA #$40\n"
        "    STA $FE10\n"
        "    LDA #$96\n"
        "    STA $FE08\n"
        "    LDA $FE08\n"
        "    LDA $FE09\n"
        "    LDA #0\n"
        "    STA $0010\n"
        "    LDA #<irq_handler\n"
        "    STA $00FE\n"
        "    LDA #>irq_handler\n"
        "    STA $00FF\n"
        + puts_call("msg_ready")
        + "    LDX #$FF\n"
        "ov_wait_outer:\n"
        "    LDY #$FF\n"
        "ov_wait_inner:\n"
        "    LDA $FE08\n"
        "    AND #$21\n"
        "    CMP #$21\n"
        "    BEQ ov_seen\n"
        "    DEY\n"
        "    BNE ov_wait_inner\n"
        "    DEX\n"
        "    BNE ov_wait_outer\n"
        "    LDA $FE08\n"
        "    AND #$01\n"
        "    BEQ fail_ov1\n"
        "    JMP fail_ov2\n"
        "ov_seen:\n"
        "    CLI\n"
        "    NOP\n"
        "    NOP\n"
        "    NOP\n"
        "    SEI\n"
        "    LDA $0010\n"
        "    BNE ov_irq_ok\n"
        "    JMP fail_ov3\n"
        "ov_irq_ok:\n"
        "    LDA $FE08\n"
        "    LDA $FE09\n"
        "    LDA #$03\n"
        "    STA $FE08\n"
        "    LDA $FE08\n"
        "    AND #$21\n"
        "    BEQ ov_done\n"
        "    JMP fail_ov4\n"
        "ov_done:\n"
        + puts_call("msg_ov_pass")
        + "    JMP done\n"
        "fail_ov1:\n    LDA #1\n    JMP fail_ov\n"
        "fail_ov2:\n    LDA #2\n    JMP fail_ov\n"
        "fail_ov3:\n    LDA #3\n    JMP fail_ov\n"
        "fail_ov4:\n    LDA #4\n"
        "fail_ov:\n"
        "    PHA\n"
        + puts_call("msg_ov_fail")
        + "    PLA\n"
        "    CLC\n"
        "    ADC #$30\n"
        "    JSR OSWRCH\n"
        "    LDA #13\n"
        "    JSR OSWRCH\n"
        "    JMP halt\n"
        "irq_handler:\n"
        "    INC $0010\n"
        "    RTI\n"
    )
    source = (
        "main:\n"
        "    LDA $BF00\n"
        "    BEQ mode_acia\n"
        + mode_check("mode_acia_name", "mode_acia")
        + mode_check("mode_baud_name", "mode_baud")
        + mode_check("mode_flow_name", "mode_flow")
        + mode_check("mode_overrun_name", "mode_overrun")
        + "    LDA #1\n"
        "    JMP fail_bad_mode\n"
        + mode_acia + mode_baud + mode_flow + mode_overrun
        + "fail_bad_mode:\n"
        "    PHA\n"
        + puts_call("msg_acia_fail")
        + "    PLA\n"
        "    CLC\n"
        "    ADC #$30\n"
        "    JSR OSWRCH\n"
        "    LDA #13\n"
        "    JSR OSWRCH\n"
        "done:\n"
        "halt:\n"
        "    JMP halt\n"
        + PRINT_ROUTINE + mode_compare_routine()
        + wait_tdre + delay_loop
        + string_data("mode_acia_name", "acia_registers", cr=False)
        + string_data("mode_baud_name", "baud_format", cr=False)
        + string_data("mode_flow_name", "flow_control", cr=False)
        + string_data("mode_overrun_name", "overrun_irq", cr=False)
        + string_data("msg_acia_pass", "RS423 ACIA PASS")
        + string_data("msg_acia_fail", "RS423 ACIA FAIL ")
        + string_data("msg_baud_pass", "RS423 BAUD PASS")
        + string_data("msg_baud_fail", "RS423 BAUD FAIL ")
        + string_data("msg_tx_blocked", "RS423 TX BLOCKED")
        + string_data("msg_flow_pass", "RS423 FLOW PASS")
        + string_data("msg_flow_fail", "RS423 FLOW FAIL ")
        + string_data("msg_ready", "RS423 READY")
        + string_data("msg_ov_pass", "RS423 OVERRUN PASS")
        + string_data("msg_ov_fail", "RS423 OVERRUN FAIL ")
    )
    return rom_from_source("SYNTH RS423", 0xC2, source,
                           constants={"OSWRCH": int(OSWRCH[1:], 16)})


# ---------------------------------------------------------------------------
# ROM 3: synthetic_tape_rom


def build_tape_rom() -> bytes:
    wait_tdre = """
wait_tdre:
    LDX #$FF
wt_outer:
    LDY #$FF
wt_inner:
    LDA $FE08
    AND #$02
    BNE wt_yes
    DEY
    BNE wt_inner
    DEX
    BNE wt_outer
    LDA #0
    RTS
wt_yes:
    LDA #1
    RTS
"""
    wait_rdrf = """
wait_rdrf:
    LDX #$FF
wr_outer:
    LDY #$FF
wr_inner:
    LDA $FE08
    AND #$01
    BNE wr_yes
    DEY
    BNE wr_inner
    DEX
    BNE wr_outer
    LDA #0
    RTS
wr_yes:
    LDA #1
    RTS
"""
    tone = (
        "mode_tone:\n"
        "    LDA #$89\n"
        "    STA $FE10\n"
        "    LDA #$40\n"
        "    STA $FE4B\n"
        "    LDA #$FF\n"
        "    STA $FE44\n"
        "    STA $FE45\n"
        "    LDA $FE44\n"
        "    LDA #$15\n"
        "    STA $FE08\n"
        "    JSR wait_rdrf\n"
        "    BEQ fail_tone1\n"
        "    LDA $FE09\n"
        "    CMP #$55\n"
        "    BNE fail_tone2\n"
        "    LDA $FE08\n"
        "    AND #$70\n"
        "    BNE fail_tone3\n"
        "    LDA $FE44\n"
        "    STA $F4\n"
        "    LDA $FE45\n"
        "    STA $F5\n"
        "    LDA #$FF\n"
        "    SEC\n"
        "    SBC $F4\n"
        "    STA $F6\n"
        "    LDA #$FF\n"
        "    SBC $F5\n"
        "    STA $F7\n"
        "    LDA $F6\n"
        "    CMP #$4F\n"
        "    LDA $F7\n"
        "    SBC #$6D\n"
        "    BCC fail_tone4\n"
        "    LDA $F6\n"
        "    CMP #$0C\n"
        "    LDA $F7\n"
        "    SBC #$70\n"
        "    BCS fail_tone4\n"
        "    LDA #$09\n"
        "    STA $FE10\n"
        "    LDA #$03\n"
        "    STA $FE08\n"
        + puts_call("msg_tone_pass")
        + "    JMP done\n"
        "fail_tone1:\n    LDA #1\n    JMP fail_tone\n"
        "fail_tone2:\n    LDA #2\n    JMP fail_tone\n"
        "fail_tone3:\n    LDA #3\n    JMP fail_tone\n"
        "fail_tone4:\n    LDA #4\n"
        "fail_tone:\n"
        "    PHA\n"
        + puts_call("msg_tone_fail")
        + "    PLA\n"
        "    CLC\n"
        "    ADC #$30\n"
        "    JSR OSWRCH\n"
        "    LDA #13\n"
        "    JSR OSWRCH\n"
        "    JMP halt\n"
    )
    baud = (
        "mode_baud:\n"
        "    LDA #140\n"
        "    LDX #3\n"
        "    LDY #$55\n"
        "    JSR OSBYTE\n"
        "    CPX #3\n"
        "    BNE fail_baud1\n"
        "    CPY #$55\n"
        "    BNE fail_baud1\n"
        "    LDA #140\n"
        "    LDX #12\n"
        "    LDY #0\n"
        "    JSR OSBYTE\n"
        "    CPX #12\n"
        "    BNE fail_baud2\n"
        "    LDA #140\n"
        "    LDX #0\n"
        "    LDY #0\n"
        "    JSR OSBYTE\n"
        "    CPX #0\n"
        "    BNE fail_baud3\n"
        "    LDA #$AD\n"
        "    STA $FE10\n"
        "    LDA #$16\n"
        "    STA $FE08\n"
        "    LDA #$55\n"
        "    STA $FE09\n"
        "    JSR wait_tdre\n"
        "    BEQ fail_baud4\n"
        "    LDA #$89\n"
        "    STA $FE10\n"
        "    LDA #$15\n"
        "    STA $FE08\n"
        "    LDA #$55\n"
        "    STA $FE09\n"
        "    JSR wait_tdre\n"
        "    BEQ fail_baud5\n"
        "    LDA #$09\n"
        "    STA $FE10\n"
        + puts_call("msg_baud_pass")
        + "    JMP done\n"
        "fail_baud1:\n    LDA #1\n    JMP fail_baud\n"
        "fail_baud2:\n    LDA #2\n    JMP fail_baud\n"
        "fail_baud3:\n    LDA #3\n    JMP fail_baud\n"
        "fail_baud4:\n    LDA #4\n    JMP fail_baud\n"
        "fail_baud5:\n    LDA #5\n"
        "fail_baud:\n"
        "    PHA\n"
        + puts_call("msg_baud_fail")
        + "    PLA\n"
        "    CLC\n"
        "    ADC #$30\n"
        "    JSR OSWRCH\n"
        "    LDA #13\n"
        "    JSR OSWRCH\n"
        "    JMP halt\n"
    )
    source = (
        "main:\n"
        "    LDA $BF00\n"
        "    BEQ mode_tone\n"
        + mode_check("mode_tone_name", "mode_tone")
        + mode_check("mode_baud_name", "mode_baud")
        + "    LDA #1\n"
        "    JMP fail_bad_mode\n"
        + tone + baud
        + "fail_bad_mode:\n"
        "    PHA\n"
        + puts_call("msg_tone_fail")
        + "    PLA\n"
        "    CLC\n"
        "    ADC #$30\n"
        "    JSR OSWRCH\n"
        "    LDA #13\n"
        "    JSR OSWRCH\n"
        "done:\n"
        "halt:\n"
        "    JMP halt\n"
        + PRINT_ROUTINE + mode_compare_routine()
        + wait_tdre + wait_rdrf
        + string_data("mode_tone_name", "tone_timing", cr=False)
        + string_data("mode_baud_name", "baud_rates", cr=False)
        + string_data("msg_tone_pass", "CASSETTE TONE PASS")
        + string_data("msg_tone_fail", "CASSETTE TONE FAIL ")
        + string_data("msg_baud_pass", "CASSETTE BAUD PASS")
        + string_data("msg_baud_fail", "CASSETTE BAUD FAIL ")
    )
    return rom_from_source(
        "SYNTH TAPE", 0xC2, source,
        constants={
            "OSWRCH": int(OSWRCH[1:], 16),
            "OSBYTE": int(OSBYTE[1:], 16),
        })


# ---------------------------------------------------------------------------
# ROM 4: synthetic_printer_rom


def build_printer_rom() -> bytes:
    wait_ack = """
wait_ack:
    LDX #$FF
wa_outer:
    LDY #$FF
wa_inner:
    LDA $FE6D
    AND #$02
    BNE wa_yes
    DEY
    BNE wa_inner
    DEX
    BNE wa_outer
    LDA #0
    RTS
wa_yes:
    LDA #1
    RTS
"""
    source = (
        "main:\n"
        "    LDA $BF00\n"
        "    BEQ mode_ok\n"
        + mode_check("mode_name", "mode_ok")
        + "    LDA #1\n"
        "    JMP fail_code\n"
        "mode_ok:\n"
        "    LDA #$FF\n"
        "    STA $FE63\n"
        "    LDA #$0F\n"
        "    STA $FE6C\n"
        + puts_call("msg_wait")
        + "    LDA #0\n"
        "    STA $F4\n"
        "send_loop:\n"
        "    LDX $F4\n"
        "    LDA ack_test,X\n"
        "    STA $FE61\n"
        "    LDA #$0D\n"
        "    STA $FE6C\n"
        "    LDA #$0F\n"
        "    STA $FE6C\n"
        "    LDA $FE61\n"
        "    JSR wait_ack\n"
        "    BEQ fail1\n"
        "    INC $F4\n"
        "    LDA $F4\n"
        "    CMP #8\n"
        "    BNE send_loop\n"
        "    LDA $F4\n"
        "    CMP #8\n"
        "    BNE fail2\n"
        + puts_call("msg_pass")
        + "    JMP halt\n"
        "fail1:\n    LDA #1\n    JMP fail_code\n"
        "fail2:\n    LDA #2\n"
        + fail_code_routine("msg_fail")
        + "halt:\n    JMP halt\n"
        + PRINT_ROUTINE + mode_compare_routine() + wait_ack
        + string_data("mode_name", "ack_busy", cr=False)
        + string_data("msg_wait", "PRINTER WAIT")
        + string_data("msg_pass", "PRINTER ACK PASS")
        + string_data("msg_fail", "PRINTER ACK FAIL ")
        + "ack_test:\n"
        "    .ascii \"ACK-TEST\"\n"
    )
    return rom_from_source("SYNTH PRINT", 0xC2, source,
                           constants={"OSWRCH": int(OSWRCH[1:], 16)})


# ---------------------------------------------------------------------------
# synthetic_amx_rom: reads an AMX mouse on the user port


def build_amx_rom() -> bytes:
    # Port B is only read when a clock flag is set: a read clears the CB1
    # flag, so a poll in between would lose a pulse.
    source = (
        "main:\n"
        + puts_call("msg_ready")
        + "    LDA #0\n"
        "    STA $FE62\n"
        "    LDA #$20\n"
        "    STA $FE6C\n"
        "    LDA #$E0\n"
        "    STA $70\n"
        "loop:\n"
        "    LDA $FE6D\n"
        "    AND #$10\n"
        "    BEQ check_y\n"
        "    LDA $FE60\n"
        "    STA $72\n"
        "    AND #$01\n"
        "    BEQ x_left\n"
        "    LDA #$52\n"
        "    JMP x_print\n"
        "x_left:\n"
        "    LDA #$4C\n"
        "x_print:\n"
        "    JSR OSWRCH\n"
        "    JSR buttons\n"
        "check_y:\n"
        "    LDA $FE6D\n"
        "    AND #$08\n"
        "    BEQ loop\n"
        "    LDA $FE60\n"
        "    STA $72\n"
        "    LDA #$08\n"
        "    STA $FE6D\n"
        "    LDA $72\n"
        "    AND #$04\n"
        "    BEQ y_down\n"
        "    LDA #$55\n"
        "    JMP y_print\n"
        "y_down:\n"
        "    LDA #$44\n"
        "y_print:\n"
        "    JSR OSWRCH\n"
        "    JSR buttons\n"
        "    JMP loop\n"
        "buttons:\n"
        "    LDA $72\n"
        "    AND #$E0\n"
        "    CMP $70\n"
        "    BEQ buttons_done\n"
        "    STA $70\n"
        "    EOR #$E0\n"
        "    LSR A\n"
        "    LSR A\n"
        "    LSR A\n"
        "    LSR A\n"
        "    LSR A\n"
        "    ORA #$30\n"
        "    PHA\n"
        "    LDA #$42\n"
        "    JSR OSWRCH\n"
        "    PLA\n"
        "    JSR OSWRCH\n"
        "buttons_done:\n"
        "    RTS\n"
        + PRINT_ROUTINE
        + "msg_ready:\n    .ascii \"AMX READY\"\n    .byte 10,13,0\n"
    )
    return rom_from_source("SYNTH AMX", 0xC2, source,
                           constants={"OSWRCH": int(OSWRCH[1:], 16)})


# ---------------------------------------------------------------------------
# ROM 5: synthetic_user_via_rom


def build_user_via_rom() -> bytes:
    wait_ifr6 = """
wait_ifr6:
    LDX #$FF
wi6_outer:
    LDY #$FF
wi6_inner:
    LDA $FE6D
    AND #$40
    BNE wi6_yes
    DEY
    BNE wi6_inner
    DEX
    BNE wi6_outer
    LDA #0
    RTS
wi6_yes:
    LDA #1
    RTS
"""
    wait_ifr5 = """
wait_ifr5:
    LDX #$FF
wi5_outer:
    LDY #$FF
wi5_inner:
    LDA $FE6D
    AND #$20
    BNE wi5_yes
    DEY
    BNE wi5_inner
    DEX
    BNE wi5_outer
    LDA #0
    RTS
wi5_yes:
    LDA #1
    RTS
"""
    short_delay = """
short_delay:
    LDX #$80
sd_loop:
    NOP
    NOP
    DEX
    BNE sd_loop
    RTS
"""
    handler_source = """
handler:
    PHA
    TXA
    PHA
    TYA
    PHA
    LDA $FE6D
    AND #$18
    STA $0013
    LDX $0010
    BEQ port_irq_first
    CPX #1
    BEQ port_irq_second
    INC $0012
    JMP port_irq_clear
port_irq_first:
    LDA $0013
    CMP #$10
    BEQ port_irq_clear
    INC $0012
    JMP port_irq_clear
port_irq_second:
    LDA $0013
    CMP #$08
    BEQ port_irq_clear
    INC $0012
port_irq_clear:
    LDA $FE60
    LDA $FE6D
    AND #$18
    BEQ port_irq_ret
    INC $0014
port_irq_ret:
    INC $0010
    PLA
    TAY
    PLA
    TAX
    PLA
    RTI
"""
    handler = Assembler(0x0200).assemble(handler_source, "user VIA handler")
    regs = (
        "mode_regs:\n"
        "    LDA #$FF\n"
        "    STA $FE63\n"
        "    LDA $FE63\n"
        "    CMP #$FF\n"
        "    BNE fail_regs1\n"
        "    LDA #$FF\n"
        "    STA $FE62\n"
        "    LDA $FE62\n"
        "    CMP #$FF\n"
        "    BNE fail_regs1\n"
        "    LDA #$0F\n"
        "    STA $FE63\n"
        "    LDA $FE63\n"
        "    CMP #$0F\n"
        "    BNE fail_regs1\n"
        "    LDA #$0F\n"
        "    STA $FE62\n"
        "    LDA $FE62\n"
        "    CMP #$0F\n"
        "    BNE fail_regs1\n"
        "; check 2: ORA/ORB latches\n"
        "    LDA #$FF\n"
        "    STA $FE63\n"
        "    STA $FE62\n"
        "    LDA #$5A\n"
        "    STA $FE61\n"
        "    LDA #$A5\n"
        "    STA $FE60\n"
        "    LDA $FE61\n"
        "    CMP #$5A\n"
        "    BNE fail_regs2\n"
        "    LDA $FE60\n"
        "    CMP #$A5\n"
        "    BNE fail_regs2\n"
        "; check 3: T1 one-shot\n"
        "    LDA #$00\n"
        "    STA $FE6B\n"
        "    LDA #$00\n"
        "    STA $FE64\n"
        "    LDA #$01\n"
        "    STA $FE65\n"
        "    LDA $FE64\n"
        "    JSR wait_ifr6\n"
        "    BEQ fail_regs3\n"
        "    LDA $FE64\n"
        "    JSR short_delay\n"
        "    LDA $FE6D\n"
        "    AND #$40\n"
        "    BNE fail_regs3\n"
        "; check 4: T1 free-run\n"
        "    LDA #$40\n"
        "    STA $FE6B\n"
        "    LDA #$00\n"
        "    STA $FE64\n"
        "    LDA #$01\n"
        "    STA $FE65\n"
        "    LDA $FE64\n"
        "    JSR wait_ifr6\n"
        "    BEQ fail_regs4\n"
        "    LDA $FE64\n"
        "    JSR wait_ifr6\n"
        "    BEQ fail_regs4\n"
        "    LDA $FE64\n"
        "; check 5: T2 one-shot\n"
        "    LDA #$00\n"
        "    STA $FE6B\n"
        "    LDA #$00\n"
        "    STA $FE68\n"
        "    LDA #$01\n"
        "    STA $FE69\n"
        "    LDA $FE68\n"
        "    JSR wait_ifr5\n"
        "    BEQ fail_regs5\n"
        "    LDA $FE68\n"
        "    JSR short_delay\n"
        "    LDA $FE6D\n"
        "    AND #$20\n"
        "    BNE fail_regs5\n"
        "; check 6: IER/IFR\n"
        "    LDA #$FF\n"
        "    STA $FE6E\n"
        "    LDA $FE6D\n"
        "    AND #$7F\n"
        "    BNE fail_regs6\n"
        "    LDA #$7F\n"
        "    STA $FE6E\n"
        "    LDA $FE6D\n"
        "    AND #$80\n"
        "    BNE fail_regs6\n"
        "; check 7: PCR manual outputs do not corrupt latches\n"
        "    LDA #$EE\n"
        "    STA $FE6C\n"
        "    LDA #$CC\n"
        "    STA $FE6C\n"
        "    LDA $FE61\n"
        "    CMP #$5A\n"
        "    BNE fail_regs7\n"
        "    LDA $FE60\n"
        "    CMP #$A5\n"
        "    BNE fail_regs7\n"
        "    LDA #$00\n"
        "    STA $FE6C\n"
        + puts_call("msg_regs_pass")
        + "    JMP done\n"
        "fail_regs1:\n    LDA #1\n    JMP fail_regs\n"
        "fail_regs2:\n    LDA #2\n    JMP fail_regs\n"
        "fail_regs3:\n    LDA #3\n    JMP fail_regs\n"
        "fail_regs4:\n    LDA #4\n    JMP fail_regs\n"
        "fail_regs5:\n    LDA #5\n    JMP fail_regs\n"
        "fail_regs6:\n    LDA #6\n    JMP fail_regs\n"
        "fail_regs7:\n    LDA #7\n"
        "fail_regs:\n"
        "    PHA\n"
        + puts_call("msg_regs_fail")
        + "    PLA\n"
        "    CLC\n"
        "    ADC #$30\n"
        "    JSR OSWRCH\n"
        "    LDA #13\n"
        "    JSR OSWRCH\n"
        "    JMP halt\n"
    )
    port = (
        "mode_port:\n"
        "    LDA #$FF\n"
        "    STA $FE62\n"
        "    LDA #$5A\n"
        "    STA $FE60\n"
        "    LDA $FE60\n"
        "    CMP #$5A\n"
        "    BNE fail_port1\n"
        "    LDA #$A5\n"
        "    STA $FE60\n"
        "    LDA $FE60\n"
        "    CMP #$A5\n"
        "    BNE fail_port1\n"
        "    LDA #$00\n"
        "    STA $FE62\n"
        "    LDA #$00\n"
        "    STA $FE61\n"
        "    LDA #$10\n"
        "    STA $FE6C\n"
        "    LDA $FE60\n"
        "    LDA #$98\n"
        "    STA $FE6E\n"
        "    LDA #<handler_src\n"
        "    STA $F6\n"
        "    LDA #>handler_src\n"
        "    STA $F7\n"
        "    LDA #$00\n"
        "    STA $F8\n"
        "    LDA #$02\n"
        "    STA $F9\n"
        "    LDA #<HANDLER_LEN\n"
        "    STA $FA\n"
        "    LDA #>HANDLER_LEN\n"
        "    STA $FB\n"
        "    LDY #0\n"
        "copy_handler:\n"
        "    LDA ($F6),Y\n"
        "    STA ($F8),Y\n"
        "    INC $F6\n"
        "    BNE copy_h1\n"
        "    INC $F7\n"
        "copy_h1:\n"
        "    INC $F8\n"
        "    BNE copy_h2\n"
        "    INC $F9\n"
        "copy_h2:\n"
        "    LDA $FA\n"
        "    BNE copy_hdec\n"
        "    DEC $FB\n"
        "copy_hdec:\n"
        "    DEC $FA\n"
        "    LDA $FA\n"
        "    ORA $FB\n"
        "    BNE copy_handler\n"
        "    LDA #$00\n"
        "    STA $00FE\n"
        "    LDA #$02\n"
        "    STA $00FF\n"
        "    LDA #0\n"
        "    STA $0010\n"
        "    STA $0012\n"
        "    STA $0014\n"
        + puts_call("msg_port_ready")
        + "    CLI\n"
        "    LDX #$FF\n"
        "port_wait_outer:\n"
        "    LDY #$FF\n"
        "port_wait_inner:\n"
        "    LDA $0010\n"
        "    CMP #2\n"
        "    BCS port_wait_done\n"
        "    DEY\n"
        "    BNE port_wait_inner\n"
        "    DEX\n"
        "    BNE port_wait_outer\n"
        "port_wait_done:\n"
        "    JSR short_delay\n"
        "    SEI\n"
        "    LDA $0012\n"
        "    BNE fail_port2\n"
        "    LDA $0014\n"
        "    BNE fail_port4\n"
        "    LDA $0010\n"
        "    CMP #2\n"
        "    BNE fail_port3\n"
        "    LDA #$7F\n"
        "    STA $FE6E\n"
        + puts_call("msg_port_pass")
        + "    JMP done\n"
        "fail_port1:\n    LDA #1\n    JMP fail_port\n"
        "fail_port2:\n    LDA #2\n    JMP fail_port\n"
        "fail_port3:\n    LDA #3\n    JMP fail_port\n"
        "fail_port4:\n    LDA #4\n"
        "fail_port:\n"
        "    PHA\n"
        + puts_call("msg_port_fail")
        + "    PLA\n"
        "    CLC\n"
        "    ADC #$30\n"
        "    JSR OSWRCH\n"
        "    LDA #13\n"
        "    JSR OSWRCH\n"
        "    JMP halt\n"
    )
    source = (
        "main:\n"
        "    LDA $BF00\n"
        "    BEQ mode_regs\n"
        + mode_check("mode_regs_name", "mode_regs")
        + mode_check("mode_port_name", "mode_port")
        + "    LDA #1\n"
        "    JMP fail_bad_mode\n"
        + regs + port
        + "fail_bad_mode:\n"
        "    PHA\n"
        + puts_call("msg_regs_fail")
        + "    PLA\n"
        "    CLC\n"
        "    ADC #$30\n"
        "    JSR OSWRCH\n"
        "    LDA #13\n"
        "    JSR OSWRCH\n"
        "done:\n"
        "halt:\n"
        "    JMP halt\n"
        + PRINT_ROUTINE + mode_compare_routine()
        + wait_ifr6 + wait_ifr5 + short_delay
        + string_data("mode_regs_name", "registers_timers", cr=False)
        + string_data("mode_port_name", "user_port_irq", cr=False)
        + string_data("msg_regs_pass", "USER VIA REGS PASS")
        + string_data("msg_regs_fail", "USER VIA REGS FAIL ")
        + string_data("msg_port_ready", "USER VIA READY")
        + string_data("msg_port_pass", "USER VIA PORT PASS")
        + string_data("msg_port_fail", "USER VIA PORT FAIL ")
        + embed_bytes("handler_src", handler)
    )
    return rom_from_source("SYNTH UVER", 0xC2, source,
                           constants={
                               "OSWRCH": int(OSWRCH[1:], 16),
                               "HANDLER_LEN": len(handler),
                           })


# ---------------------------------------------------------------------------
# ROM 6: synthetic_cart_ram_rom


def build_cart_ram_rom() -> bytes:
    helper_source = """
helper_check:
    LDA #$00
    STA $FE30
    LDX #0
hc0:
    LDA c0_sig,X
    CMP $9000,X
    BNE hc0_no
    INX
    CPX #5
    BNE hc0
    LDA #1
    STA $F4
    JMP hc1
hc0_no:
    LDA #0
    STA $F4
hc1:
    LDA #$01
    STA $FE30
    LDX #0
hc1_loop:
    LDA c1_sig,X
    CMP $9000,X
    BNE hc1_no
    INX
    CPX #5
    BNE hc1_loop
    LDA $F4
    ORA #2
    STA $F4
    JMP hc_done
hc1_no:
hc_done:
    LDA #$08
    STA $FE30
    LDA $F4
    RTS

helper_init:
    LDA #$00
    STA $FE30
    LDX #0
hi0:
    LDA c0_sig,X
    STA $9000,X
    INX
    CPX #5
    BNE hi0
    LDX #0
hi0_pat:
    TXA
    STA $9100,X
    INX
    BNE hi0_pat
    LDA #$01
    STA $FE30
    LDX #0
hi_swap:
    LDA $9000,X
    CMP c0_sig,X
    BNE hi_swap_ok
    INX
    CPX #5
    BNE hi_swap
    LDA #1
    STA $F5
    LDA #$08
    STA $FE30
    LDA $F5
    RTS
hi_swap_ok:
    LDX #0
hi1:
    LDA c1_sig,X
    STA $9000,X
    INX
    CPX #5
    BNE hi1
    LDX #0
hi1_pat:
    TXA
    EOR #$FF
    STA $9100,X
    INX
    BNE hi1_pat
    LDA #$08
    STA $FE30
    LDA #0
    RTS

helper_verify:
    LDA #$00
    STA $FE30
    LDX #0
hv0:
    LDA c0_sig,X
    CMP $9000,X
    BNE fail_v1
    INX
    CPX #5
    BNE hv0
    LDA #$01
    STA $FE30
    LDX #0
hv1:
    LDA c1_sig,X
    CMP $9000,X
    BNE fail_v2
    INX
    CPX #5
    BNE hv1
    LDA #$00
    STA $FE30
    LDX #0
hv0_pat:
    TXA
    CMP $9100,X
    BNE fail_v3
    INX
    BNE hv0_pat
    LDA #$01
    STA $FE30
    LDX #0
hv1_pat:
    TXA
    EOR #$FF
    CMP $9100,X
    BNE fail_v4
    INX
    BNE hv1_pat
    LDA #$08
    STA $FE30
    LDA #0
    RTS
fail_v1:
    LDA #$08
    STA $FE30
    LDA #1
    RTS
fail_v2:
    LDA #$08
    STA $FE30
    LDA #2
    RTS
fail_v3:
    LDA #$08
    STA $FE30
    LDA #3
    RTS
fail_v4:
    LDA #$08
    STA $FE30
    LDA #4
    RTS

c0_sig:
    .ascii "CRAM0"
c1_sig:
    .ascii "CRAM1"
"""
    helper_asm = Assembler(0x0900)
    helper = helper_asm.assemble(helper_source, "cart_ram helper")
    helper_symbols = helper_asm.symbols
    source = (
        "main:\n"
        "    LDA $BF00\n"
        "    BEQ mode_ok\n"
        + mode_check("mode_name", "mode_ok")
        + "    LDA #1\n"
        "    JMP fail_code\n"
        "mode_ok:\n"
        "    LDA #<helper_src\n"
        "    STA $F6\n"
        "    LDA #>helper_src\n"
        "    STA $F7\n"
        "    LDA #$00\n"
        "    STA $F8\n"
        "    LDA #$09\n"
        "    STA $F9\n"
        "    LDA #<HELPER_LEN\n"
        "    STA $FA\n"
        "    LDA #>HELPER_LEN\n"
        "    STA $FB\n"
        "    LDY #0\n"
        "copy_helper:\n"
        "    LDA ($F6),Y\n"
        "    STA ($F8),Y\n"
        "    INC $F6\n"
        "    BNE copy_s1\n"
        "    INC $F7\n"
        "copy_s1:\n"
        "    INC $F8\n"
        "    BNE copy_s2\n"
        "    INC $F9\n"
        "copy_s2:\n"
        "    LDA $FA\n"
        "    BNE copy_dec\n"
        "    DEC $FB\n"
        "copy_dec:\n"
        "    DEC $FA\n"
        "    LDA $FA\n"
        "    ORA $FB\n"
        "    BNE copy_helper\n"
        "    JSR HELPER_CHECK\n"
        "    CMP #0\n"
        "    BEQ first_boot\n"
        "    JSR HELPER_VERIFY\n"
        "    CMP #0\n"
        "    BEQ second_pass\n"
        "    JMP fail_code\n"
        "first_boot:\n"
        "    JSR HELPER_INIT\n"
        "    CMP #0\n"
        "    BNE fail_code\n"
        + puts_call("msg_break")
        + "    JMP halt\n"
        "second_pass:\n"
        + puts_call("msg_pass")
        + "halt:\n"
        "    JMP halt\n"
        + fail_code_routine("msg_fail")
        + PRINT_ROUTINE + mode_compare_routine()
        + string_data("mode_name", "break_persist", cr=False)
        + string_data("msg_break", "CART RAM BREAK")
        + string_data("msg_pass", "CART RAM PASS")
        + string_data("msg_fail", "CART RAM FAIL ")
        + embed_bytes("helper_src", helper)
    )
    constants = {
        "HELPER_LEN": len(helper),
        "HELPER_CHECK": helper_symbols["helper_check"],
        "HELPER_INIT": helper_symbols["helper_init"],
        "HELPER_VERIFY": helper_symbols["helper_verify"],
        "OSWRCH": int(OSWRCH[1:], 16),
    }
    return rom_from_source("SYNTH CRAM", 0xC2, source,
                           constants=constants)


# ---------------------------------------------------------------------------
# ROM 7: synthetic_cart_ifj_rom


def build_cart_ifj_rom() -> bytes:
    """Master service ROM for the IFJ test: *IFJ probes an ABR cartridge in
    slot 1 (bank 0) through its lock registers at &FCDC and &FCDD. The
    registers answer only with IFJ set and ROMSEL bit 0 clear. Results, the
    byte read back after each write: &70 IFJ off, lock ignored (&55); &71 IFJ
    on, locked (&55); &72 IFJ off again, unlock ignored (&55); &73 IFJ
    on again, unlocked (&66); &74 ROMSEL odd, lock not delivered
    (&77). &75 is &5A when finished."""

    def check(store: int, result: int) -> str:
        return (f"    LDA #${store:02X}\n"
                "    STA $8000\n"
                "    LDA $8000\n"
                f"    STA ${result:02X}\n")

    def ifj(on: int) -> str:
        return (f"    LDA #${0x20 if on else 0:02X}\n"
                "    STA $FE34\n")

    stub_source = (
        "    LDA $F4\n"
        "    STA $7F\n"
        "    LDA #0\n"
        "    STA $F4\n"
        "    STA $FE30\n"
        "    STA $FE34\n"
        "    STA $FCDD\n"
        + check(0x55, 0x70)
        + ifj(1)
        + "    STA $FCDD\n"
        + check(0xAA, 0x71)
        + ifj(0)
        + "    STA $FCDC\n"
        + check(0x66, 0x72)
        + ifj(1)
        + "    STA $FCDC\n"
        + check(0x66, 0x73)
        + "    LDA #1\n"
        "    STA $F4\n"
        "    STA $FE30\n"
        "    STA $FCDD\n"
        "    LDA #0\n"
        "    STA $F4\n"
        "    STA $FE30\n"
        + check(0x77, 0x74)
        + ifj(0)
        + "    LDA $7F\n"
        "    STA $F4\n"
        "    STA $FE30\n"
        "    LDA #$5A\n"
        "    STA $75\n"
        "    RTS\n"
    )
    stub = Assembler(0x0A00).assemble(stub_source, "ifj")
    return stub_service_rom("SYNTH IFJ", stub, "IFJ")


# ---------------------------------------------------------------------------
# ROM 8: cartridge_help_rom_a..d


def build_help_rom(title: str) -> bytes:
    source = (
        "service:\n"
        "    CMP #$09\n"
        "    BEQ help_call\n"
        "    RTS\n"
        "help_call:\n"
        "    CPY #0\n"
        "    BEQ help_print\n"
        "    PHA\n"
        "    LDA $0700,Y\n"
        "    CMP #$20\n"
        "    BEQ help_restore\n"
        "    CMP #13\n"
        "    BEQ help_restore\n"
        "    PLA\n"
        "    RTS\n"
        "help_restore:\n"
        "    PLA\n"
        "help_print:\n"
        "    TXA\n"
        "    PHA\n"
        "    TYA\n"
        "    PHA\n"
        "    LDX #0\n"
        "help_loop:\n"
        "    LDA help_msg,X\n"
        "    BEQ help_done\n"
        "    JSR OSWRCH\n"
        "    INX\n"
        "    BNE help_loop\n"
        "help_done:\n"
        "    LDA #13\n"
        "    JSR OSWRCH\n"
        "    LDA #10\n"
        "    JSR OSWRCH\n"
        "    PLA\n"
        "    TAY\n"
        "    PLA\n"
        "    TAX\n"
        "    LDA #9\n"
        "    RTS\n"
        + string_data("help_msg", "CART HELP OK")
    )
    return rom_from_source(title, 0x82, source, language=False,
                           service=True,
                           constants={"OSWRCH": int(OSWRCH[1:], 16)})


def build_elk_ram_rom() -> bytes:
    """Service ROM for the Electron: on the auto-boot call it pages sideways
    RAM bank 2 from a stub in main RAM, writes the first and last byte of
    the bank, and leaves what it read back at &A8 and &A9. Elkulator runs
    the same image with -ram 2."""
    source = """
service:
    CMP #$03
    BEQ run
    RTS
run:
    PHA
    TXA
    PHA
    TYA
    PHA
    LDY #0
copy:
    LDA stub,Y
    STA $0A00,Y
    INY
    CPY #40
    BNE copy
    JSR $0A00
    PLA
    TAY
    PLA
    TAX
    PLA
    RTS
stub:
    LDA #$02
    STA $FE05
    LDA #$55
    STA $8000
    LDA $8000
    STA $A8
    LDA #$AA
    STA $BFFF
    LDA $BFFF
    STA $A9
    LDA $F4
    STA $FE05
    RTS
"""
    return rom_from_source("ELK RAM CHECK", 0x82, source, language=False,
                           service=True)


def stub_service_rom(title: str, stub: bytes, command: str) -> bytes:
    """Service ROM that copies a stub (assembled for &0A00, at most 256
    bytes) to main RAM and runs it on the auto-boot call and on *command."""
    source = (
        """
service:
    CMP #$03
    BEQ run
    CMP #$04
    BEQ cmd
    RTS
run:
    PHA
    TXA
    PHA
    TYA
    PHA
    JSR go
    PLA
    TAY
    PLA
    TAX
    PLA
    RTS
cmd:
    PHA
    TXA
    PHA
    TYA
    PHA
    LDX #0
cmp:
    LDA ($F2),Y
    CMP name,X
    BNE nomatch
    INY
    INX
    CPX #%d
    BNE cmp
    JSR go
    PLA
    PLA
    PLA
    LDA #0
    RTS
nomatch:
    PLA
    TAY
    PLA
    TAX
    PLA
    RTS
name:
    .byte "%s"
go:
    LDY #0
copy:
    LDA stub,Y
    STA $0A00,Y
    INY
    BNE copy
    JMP $0A00
""" % (len(command), command)
        + embed_bytes("stub", stub.ljust(256, b"\0")))
    return rom_from_source(title, 0x82, source, language=False, service=True)


def build_aqr_rom(romsel: int, bank: int, ifj: bool) -> bytes:
    """Service ROM for the AQR cartridge in the socket holding banks bank and
    bank+1. *AQR writes a pattern to &8000 and &BFFF of each of the 16 pages
    through the page register at &FCFC and reads them back. Results: &70 and
    &71 pages whose &8000 and &BFFF read wrong, &72 pages the second bank
    shows wrong. Then, on page 3, a write is made with the lock set (&73 is
    the byte read back) and again after unlock (&74), and &75 is the same
    byte on page 4. &76 is page 5's &8000 before the run, which a
    battery-backed store keeps over a cold reset. &77 is &5A when finished and
    &78 is page 3's byte before the writes."""

    on = "    LDA #$20\n    STA $FE34\n" if ifj else ""
    off = "    LDA #0\n    STA $FE34\n" if ifj else ""
    stub_source = (
        "    PHP\n"
        "    SEI\n"
        "    LDA $F4\n"
        "    STA $7F\n"
        f"    LDA #{bank}\n"
        "    STA $F4\n"
        f"    STA ${romsel:04X}\n"
        + on
        + "    LDA #5\n"
        "    STA $FCFC\n"
        "    LDA $8000\n"
        "    STA $76\n"
        "    LDA #3\n"
        "    STA $FCFC\n"
        "    LDA $8001\n"
        "    STA $78\n"
        "    LDA #0\n"
        "    STA $70\n"
        "    STA $71\n"
        "    STA $72\n"
        "    LDX #0\n"
        "wr:\n"
        "    TXA\n"
        "    STA $FCFC\n"
        "    EOR #$A0\n"
        "    STA $8000\n"
        "    STA $BFFF\n"
        "    INX\n"
        "    CPX #16\n"
        "    BNE wr\n"
        "    LDX #0\n"
        "rd:\n"
        "    TXA\n"
        "    STA $FCFC\n"
        "    EOR #$A0\n"
        "    CMP $8000\n"
        "    BEQ ok1\n"
        "    INC $70\n"
        "ok1:\n"
        "    CMP $BFFF\n"
        "    BEQ ok2\n"
        "    INC $71\n"
        "ok2:\n"
        "    INX\n"
        "    CPX #16\n"
        "    BNE rd\n"
        "    LDX #0\n"
        "tw:\n"
        f"    LDA #{bank}\n"
        f"    STA ${romsel:04X}\n"
        "    TXA\n"
        "    STA $FCFC\n"
        f"    LDA #{bank + 1}\n"
        f"    STA ${romsel:04X}\n"
        "    TXA\n"
        "    EOR #$A0\n"
        "    CMP $8000\n"
        "    BEQ ok3\n"
        "    INC $72\n"
        "ok3:\n"
        "    INX\n"
        "    CPX #16\n"
        "    BNE tw\n"
        f"    LDA #{bank}\n"
        f"    STA ${romsel:04X}\n"
        "    LDA #3\n"
        "    STA $FCFC\n"
        "    STA $FCFE\n"
        "    LDA $8001\n"
        "    EOR #$FF\n"
        "    STA $8001\n"
        "    LDA $8001\n"
        "    STA $73\n"
        "    STA $FCFD\n"
        "    LDA $78\n"
        "    EOR #$FF\n"
        "    STA $8001\n"
        "    LDA $8001\n"
        "    STA $74\n"
        "    LDA #4\n"
        "    STA $FCFC\n"
        "    LDA $8001\n"
        "    STA $75\n"
        + off
        + "    LDA $7F\n"
        "    STA $F4\n"
        f"    STA ${romsel:04X}\n"
        "    LDA #$5A\n"
        "    STA $77\n"
        "    PLP\n"
        "    RTS\n"
    )
    stub = Assembler(0x0A00).assemble(stub_source, "aqr")
    return stub_service_rom("AQR PROBE", stub, "AQR")


def build_bank_probe_rom(romsel: int) -> bytes:
    """Service ROM that probes sideways banks 0-15 on the auto-boot call.
    A stub in main RAM writes a per-bank pattern to &8000 and &BFFF of
    every bank but its own, then reads all back; then writes the inverse
    and reads again. Results, one bit per bank (bank 0-7 in the low byte):
    &70/&71 took the pattern, &72/&73 took the inverse, &74/&75 still held
    the first pattern after the inverse write. &76 is &5A when finished.
    &77/&78 banks that already held the inverse pattern before any write,
    which is what a battery-backed bank keeps over a restart.
    The same run is also started by the command *PROBE."""

    def call(pattern: str, routine: str, base: int = 0) -> str:
        return (
            f"    LDA #{pattern}\n"
            f"    STA $7E\n"
            f"    LDY #{base}\n"
            f"    JSR {routine}\n"
        )

    stub_source = (
        "    SEI\n"
        "    LDA #0\n"
        "    LDX #9\n"
        "clear:\n"
        "    DEX\n"
        "    STA $70,X\n"
        "    BNE clear\n"
        + call("$5A", "rd", 7)
        + call("$A5", "wr")
        + call("$A5", "rd", 0)
        + call("$5A", "wr")
        + call("$5A", "rd", 2)
        + call("$A5", "rd", 4)
        + "    LDA $F4\n"
        "    STA ROMSEL\n"
        "    LDA #$5A\n"
        "    STA $76\n"
        "    CLI\n"
        "    RTS\n"
        # wr: write bank EOR $7E to both ends of every bank but this one.
        "wr:\n"
        "    LDX #0\n"
        "wl:\n"
        "    CPX $F4\n"
        "    BEQ wn\n"
        "    STX ROMSEL\n"
        "    TXA\n"
        "    EOR $7E\n"
        "    STA $8000\n"
        "    STA $BFFF\n"
        "wn:\n"
        "    INX\n"
        "    CPX #16\n"
        "    BNE wl\n"
        "    RTS\n"
        # rd: set bit n of the mask at &70+Y when bank n holds bank EOR $7E.
        "rd:\n"
        "    LDX #0\n"
        "rl:\n"
        "    CPX $F4\n"
        "    BEQ rn\n"
        "    STX ROMSEL\n"
        "    TXA\n"
        "    EOR $7E\n"
        "    CMP $8000\n"
        "    BNE rn\n"
        "    CMP $BFFF\n"
        "    BNE rn\n"
        "    CPX #8\n"
        "    BCS rh\n"
        "    LDA $0070,Y\n"
        "    ORA bits,X\n"
        "    STA $0070,Y\n"
        "    JMP rn\n"
        "rh:\n"
        "    LDA $0071,Y\n"
        "    ORA bits,X\n"
        "    STA $0071,Y\n"
        "rn:\n"
        "    INX\n"
        "    CPX #16\n"
        "    BNE rl\n"
        "    RTS\n"
        "bits:\n"
        "    .byte 1,2,4,8,$10,$20,$40,$80,1,2,4,8,$10,$20,$40,$80\n"
    )
    stub = Assembler(0x0A00, {"ROMSEL": romsel}).assemble(stub_source, "probe")
    if len(stub) > 256:
        raise AsmError(f"bank probe stub is {len(stub)} bytes")
    return stub_service_rom("BANK PROBE", stub, "PROBE")


def build_mastersd_rom() -> bytes:
    """Service ROM whose *MSD command drives the MasterSD registers the way
    its driver does: IFJ set through ACCCON, a byte started by a write to
    &FC80, &FC81 polled until it reads 0, then &FC80 read back. It starts the
    SD card (CMD0, CMD8, ACMD41) and reads block 0. Results: &70 CMD0 answer,
    &71 CMD8 answer, &72 ACMD41 answer, &73 CMD17 answer, &74/&75 the last two
    bytes of the block, &76 is &5A when finished. Also runs on auto-boot."""
    stub_source = (
        "    LDA #$20\n"
        "    STA $FE34\n"
        "    LDA #1\n"
        "    STA $FC81\n"
        "    LDA #0\n"
        "    LDX #$0B\n"
        "clear:\n"
        "    STA $70,X\n"
        "    DEX\n"
        "    BPL clear\n"
        "    LDY #10\n"
        "idle:\n"
        "    LDA #$FF\n"
        "    JSR xfer\n"
        "    DEY\n"
        "    BNE idle\n"
        "    LDX #0\n"
        "    JSR send\n"
        "    STA $70\n"
        "    LDX #6\n"
        "    JSR send\n"
        "    STA $71\n"
        "    LDY #4\n"
        "r7:\n"
        "    LDA #$FF\n"
        "    JSR xfer\n"
        "    DEY\n"
        "    BNE r7\n"
        "init:\n"
        "    LDX #12\n"
        "    JSR send\n"
        "    LDX #18\n"
        "    JSR send\n"
        "    STA $72\n"
        "    BEQ ready\n"
        "    INC $7A\n"
        "    BNE init\n"
        "ready:\n"
        "    LDX #24\n"
        "    JSR send\n"
        "    STA $73\n"
        "token:\n"
        "    LDA #$FF\n"
        "    JSR xfer\n"
        "    CMP #$FE\n"
        "    BEQ block\n"
        "    INC $7B\n"
        "    BNE token\n"
        "block:\n"
        "    LDA #2\n"
        "    STA $7C\n"
        "    LDY #0\n"
        "byte:\n"
        "    LDA #$FF\n"
        "    JSR xfer\n"
        "    LDX $75\n"
        "    STX $74\n"
        "    STA $75\n"
        "    INY\n"
        "    BNE byte\n"
        "    DEC $7C\n"
        "    BNE byte\n"
        "    LDA #0\n"
        "    STA $FE34\n"
        "    LDA #$5A\n"
        "    STA $76\n"
        "    RTS\n"
        "xfer:\n"
        "    STA $FC80\n"
        "wait:\n"
        "    LDA $FC81\n"
        "    BNE wait\n"
        "    LDA $FC80\n"
        "    RTS\n"
        # send: the six command bytes at cmds+X, then the first answer.
        "send:\n"
        "    LDY #6\n"
        "out:\n"
        "    LDA cmds,X\n"
        "    JSR xfer\n"
        "    INX\n"
        "    DEY\n"
        "    BNE out\n"
        "    LDY #16\n"
        "answer:\n"
        "    LDA #$FF\n"
        "    JSR xfer\n"
        "    CMP #$FF\n"
        "    BNE got\n"
        "    DEY\n"
        "    BNE answer\n"
        "got:\n"
        "    RTS\n"
        "cmds:\n"
        "    .byte $40,0,0,0,0,$95\n"
        "    .byte $48,0,0,1,$AA,$87\n"
        "    .byte $77,0,0,0,0,$65\n"
        "    .byte $69,$40,0,0,0,$77\n"
        "    .byte $51,0,0,0,0,$55\n"
    )
    stub = Assembler(0x0A00).assemble(stub_source, "mastersd")
    if len(stub) > 256:
        raise AsmError(f"MasterSD stub is {len(stub)} bytes")
    return stub_service_rom("MASTERSD", stub, "MSD")


# ---------------------------------------------------------------------------
# ROM 9: cartridge_pair_32k_rom


def build_pair_32k_rom() -> bytes:
    lower = bytearray(16384)
    make_header(lower, "PAIR LOWER", 0x82, language=False, service=True)
    helper_source = """
helper:
    LDA #0
    STA $FE30
    LDY #0
hl0:
    LDA $8009,Y
    CMP lower_title,Y
    BNE fail
    INY
    CPY #10
    BNE hl0
    LDA #1
    STA $FE30
    LDY #0
hu0:
    LDA $8009,Y
    CMP upper_title,Y
    BNE fail
    INY
    CPY #10
    BNE hu0
    LDA #0
    STA $FE30
    LDY #0
hl1:
    LDA $8009,Y
    CMP lower_title,Y
    BNE fail
    INY
    CPY #10
    BNE hl1
    LDA #1
    RTS
fail:
    LDA #0
    STA $FE30
    LDA #0
    RTS
lower_title:
    .ascii "PAIR LOWER"
upper_title:
    .ascii "PAIR UPPER"
"""
    helper_asm = Assembler(0x0900)
    helper = helper_asm.assemble(helper_source, "pair helper")
    helper_symbols = helper_asm.symbols
    source = (
        "main:\n"
        "    CMP #$09\n"
        "    BEQ help_call\n"
        "    RTS\n"
        "help_call:\n"
        "    TXA\n"
        "    PHA\n"
        "    TYA\n"
        "    PHA\n"
        "    LDA #<helper_src\n"
        "    STA $F6\n"
        "    LDA #>helper_src\n"
        "    STA $F7\n"
        "    LDA #$00\n"
        "    STA $F8\n"
        "    LDA #$09\n"
        "    STA $F9\n"
        "    LDA #<HELPER_LEN\n"
        "    STA $FA\n"
        "    LDA #>HELPER_LEN\n"
        "    STA $FB\n"
        "    LDY #0\n"
        "copy_helper:\n"
        "    LDA ($F6),Y\n"
        "    STA ($F8),Y\n"
        "    INC $F6\n"
        "    BNE copy_s1\n"
        "    INC $F7\n"
        "copy_s1:\n"
        "    INC $F8\n"
        "    BNE copy_s2\n"
        "    INC $F9\n"
        "copy_s2:\n"
        "    LDA $FA\n"
        "    BNE copy_dec\n"
        "    DEC $FB\n"
        "copy_dec:\n"
        "    DEC $FA\n"
        "    LDA $FA\n"
        "    ORA $FB\n"
        "    BNE copy_helper\n"
        "    JSR HELPER_ENTRY\n"
        "    CMP #0\n"
        "    BEQ pair_fail\n"
        + puts_call("msg_pass")
        + "    JMP pair_done\n"
        "pair_fail:\n"
        + puts_call("msg_fail")
        + "pair_done:\n"
        "    LDA #10\n"
        "    JSR OSWRCH\n"
        "    PLA\n"
        "    TAY\n"
        "    PLA\n"
        "    TAX\n"
        "    LDA #9\n"
        "    RTS\n"
        + PRINT_ROUTINE
        + string_data("msg_pass", "PAIR BANK SWITCH OK")
        + string_data("msg_fail", "PAIR BANK SWITCH FAIL")
        + embed_bytes("helper_src", helper)
    )
    code = Assembler(0x8100, {
        "HELPER_LEN": len(helper),
        "HELPER_ENTRY": helper_symbols["helper"],
        "OSWRCH": int(OSWRCH[1:], 16),
    }).assemble(source, "PAIR LOWER")
    lower[0x0100:0x0100 + len(code)] = code
    upper = bytearray(16384)
    make_header(upper, "PAIR UPPER", 0x82, language=False, service=True)
    upper_code = Assembler(0x8100).assemble("main:\n    RTS\n", "PAIR UPPER")
    upper[0x0100:0x0100 + len(upper_code)] = upper_code
    return bytes(lower + upper)


# ---------------------------------------------------------------------------
# ROM 10: cartridge_romfs_rom


def crc_xmodem(data: bytes) -> int:
    crc = 0
    for value in data:
        crc ^= value << 8
        for _ in range(8):
            if crc & 0x8000:
                crc = ((crc << 1) ^ 0x1021) & 0xFFFF
            else:
                crc = (crc << 1) & 0xFFFF
    return crc


def build_romfs_block(name: str, load: int, execute: int, data: bytes,
                      next_addr: int) -> bytes:
    name_bytes = name.encode("ascii")
    header = bytearray()
    header.extend(name_bytes)
    header.append(0)
    header.extend(load.to_bytes(4, "little"))
    header.extend(execute.to_bytes(4, "little"))
    header.extend((0).to_bytes(2, "little"))
    header.extend(len(data).to_bytes(2, "little"))
    header.append(0x80)
    header.extend(next_addr.to_bytes(4, "little"))
    header_crc = crc_xmodem(bytes(header))
    data_crc = crc_xmodem(data)
    block = bytearray()
    block.append(0x2A)
    block.extend(header)
    block.extend(header_crc.to_bytes(2, "big"))
    block.extend(data)
    block.extend(data_crc.to_bytes(2, "big"))
    return bytes(block)


def build_romfs_rom() -> bytes:
    source = (
        "service:\n"
        "    CMP #$0D\n"
        "    BEQ rfs_init\n"
        "    CMP #$0E\n"
        "    BEQ rfs_get\n"
        "    RTS\n"
        "rfs_init:\n"
        "    TYA\n"
        "    EOR #$0F\n"
        "    CMP $F4\n"
        "    BCS rfs_claim\n"
        "    LDA #$0D\n"
        "    RTS\n"
        "rfs_claim:\n"
        "    LDA $F4\n"
        "    EOR #$0F\n"
        "    STA $F5\n"
        "    LDA #$00\n"
        "    STA $F6\n"
        "    LDA #$82\n"
        "    STA $F7\n"
        "    LDA #0\n"
        "    RTS\n"
        "rfs_get:\n"
        "    LDA $F4\n"
        "    EOR #$0F\n"
        "    CMP $F5\n"
        "    BEQ rfs_read_byte\n"
        "    LDA #$0E\n"
        "    RTS\n"
        "rfs_read_byte:\n"
        "    LDY #0\n"
        "    LDA ($F6),Y\n"
        "    TAY\n"
        "    INC $F6\n"
        "    BNE rfs_inc_ok\n"
        "    INC $F7\n"
        "rfs_inc_ok:\n"
        "    LDA #0\n"
        "    RTS\n"
    )
    image = bytearray(16384)
    make_header(image, "CART ROMFS", 0x82, language=False, service=True)
    code = Assembler(0x8100).assemble(source, "CART ROMFS")
    if 0x0100 + len(code) > 0x0200:
        raise AsmError("ROMFS service code overlaps data at $8200")
    image[0x0100:0x0100 + len(code)] = code

    runme_source = (
        "start:\n"
        "    LDX #0\n"
        "loop:\n"
        "    LDA msg,X\n"
        "    BEQ hang\n"
        "    JSR $FFEE\n"
        "    INX\n"
        "    BNE loop\n"
        "hang:\n"
        "    JMP hang\n"
        "msg:\n"
        '    .ascii "ROMFS-RUN-OK"\n'
        "    .byte 13,0\n"
    )
    runme = Assembler(0x2000).assemble(runme_source, "RUNME")
    blocks = [
        (0x8200, build_romfs_block(
            "README", 0x2100, 0x2100, b"ROMFS-README-OK", 0x8300)),
        (0x8300, build_romfs_block(
            "HELLO", 0x2000, 0x2000, b"ROMFS-HELLO-OK", 0x8400)),
        (0x8400, build_romfs_block(
            "RUNME", 0x2000, 0x2000, runme, 0x8500)),
    ]
    for address, block in blocks:
        offset = address - 0x8000
        image[offset:offset + len(block)] = block
    image[0x8500 - 0x8000] = 0x2B
    return bytes(image)


# ---------------------------------------------------------------------------
# Cassette captures.


class CassetteBuilder:
    def __init__(self, initial_level: int = 0):
        self.initial = initial_level
        self.level = initial_level
        self.u = 0
        self.events: list[tuple[int, int]] = []

    def half_cycle(self, units: int) -> None:
        self.u += units
        tick = (self.u + 1) // 3
        self.level ^= 1
        if self.events and tick <= self.events[-1][0]:
            raise AsmError("cassette transitions are not strictly increasing")
        self.events.append((tick, self.level))

    def cycle_1200(self) -> None:
        self.half_cycle(20000)
        self.half_cycle(20000)

    def cycle_2400(self) -> None:
        self.half_cycle(10000)
        self.half_cycle(10000)

    def byte_1200(self, value: int) -> None:
        bits = [0] + [(value >> index) & 1 for index in range(8)] + [1]
        for bit in bits:
            if bit == 0:
                self.cycle_1200()
            else:
                self.cycle_2400()
                self.cycle_2400()

    def render(self, duration_ticks: int) -> str:
        lines = [
            "BBC-CASSETTE-CAPTURE 1",
            "clock_hz 16000000",
            f"initial_level {self.initial}",
            f"duration_ticks {duration_ticks}",
            f"transitions {len(self.events)}",
        ]
        for tick, level in self.events:
            lines.append(f"{tick} {level}")
        return "\n".join(lines) + "\n"


def build_cassette_1200hz() -> str:
    builder = CassetteBuilder(0)
    for _ in range(48):
        builder.cycle_2400()
    builder.byte_1200(0x55)
    return builder.render(460000)


def build_cassette_bad_crc() -> str:
    builder = CassetteBuilder(0)
    for _ in range(2400):
        builder.cycle_2400()
    name = b"BAD\x00"
    load_exec = (0x2000).to_bytes(4, "little")
    header = bytearray()
    header.extend(name)
    header.extend(load_exec)
    header.extend(load_exec)
    header.extend((0).to_bytes(2, "little"))
    header.extend((4).to_bytes(2, "little"))
    header.append(0x80)
    header.extend((0).to_bytes(4, "little"))
    header_crc = crc_xmodem(bytes(header))
    block = bytearray([0x2A])
    block.extend(header)
    block.extend(header_crc.to_bytes(2, "big"))
    data = bytes([0xDE, 0xAD, 0xBE, 0xEF])
    block.extend(data)
    data_crc = crc_xmodem(data)
    bad_crc = ((data_crc >> 8) ^ 0x01) << 8 | (data_crc & 0xFF)
    block.extend(bad_crc.to_bytes(2, "big"))
    for value in block:
        builder.byte_1200(value)
    for _ in range(480):
        builder.cycle_2400()
    last_tick = builder.events[-1][0]
    return builder.render(last_tick + 10000)


# ---------------------------------------------------------------------------
# Build manifest, hashing and validation.


def build_blank_dfs_disc(title: str, tracks: int = 80) -> bytes:
    """An empty Acorn DFS single-sided disc: a catalogue and nothing else."""
    sectors = tracks * 10
    image = bytearray(sectors * 256)
    name = title.encode("ascii")[:12].ljust(12, b"\0")
    image[0:8] = name[:8]
    image[256:260] = name[8:12]
    image[256 + 6] = (sectors >> 8) & 0x03
    image[256 + 7] = sectors & 0xFF
    return bytes(image)


def crc16(data: bytes, crc: int = 0xFFFF) -> int:
    """CCITT CRC as the floppy chips compute it."""
    for byte in data:
        crc ^= byte << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else \
                (crc << 1) & 0xFFFF
    return crc


FM_TRACK_BYTES = 3125


def fm_sector(c: int, h: int, r: int, n: int, data: bytes, mark: int = 0xFB,
              bad_crc: bool = False) -> list[tuple[int, bool]]:
    """The bytes of one FM sector, each with its missing-clock flag."""
    header = bytes([0xFE, c, h, r, n])
    out = [(0, False)] * 6 + [(b, i == 0) for i, b in enumerate(header)]
    out += [(b, False) for b in crc16(header).to_bytes(2, "big")]
    out += [(0xFF, False)] * 11 + [(0, False)] * 6
    field = bytes([mark]) + data
    crc = crc16(field) ^ (1 if bad_crc else 0)
    out += [(b, i == 0) for i, b in enumerate(field)]
    out += [(b, False) for b in crc.to_bytes(2, "big")]
    return out + [(0xFF, False)] * 10


def fm_track(sectors: list[list[tuple[int, bool]]]) -> bytes:
    """An FM track as the cells HFE stores: a clock and a data cell for each
    bit, the earliest in the low bit of each byte."""
    stream = [(0xFF, False)] * 20
    for sector in sectors:
        stream += sector
    stream += [(0xFF, False)] * (FM_TRACK_BYTES - len(stream))
    if len(stream) != FM_TRACK_BYTES:
        raise AsmError("FM track does not fit")
    cells = []
    for value, mark in stream:
        clock = 0xFF
        if mark:
            clock = 0xD7 if value == 0xFC else 0xC7
        for k in range(7, -1, -1):
            cells += [(clock >> k) & 1, (value >> k) & 1]
    out = bytearray(len(cells) // 8)
    for i, cell in enumerate(cells):
        out[i >> 3] |= cell << (i & 7)
    return bytes(out)


def dfs_sector_track(image: bytes, cyl: int) -> list[list[tuple[int, bool]]]:
    """The ten sectors of one cylinder of a DFS image."""
    return [fm_sector(cyl, 0, r, 1, image[(cyl * 10 + r) * 256:][:256])
            for r in range(10)]


def build_hfe(tracks: list[bytes]) -> bytes:
    """A single-sided FM HFE version 1 file of the given track cells."""
    side_len = len(tracks[0])
    blocks = (2 * side_len + 511) // 512
    header = bytearray(b"\xFF" * 512)
    header[0:8] = b"HXCPICFE"
    header[8:12] = bytes([0, len(tracks), 1, 2])
    header[12:14] = (250).to_bytes(2, "little")
    header[14:16] = (300).to_bytes(2, "little")
    header[16:20] = bytes([7, 1, 1, 0])
    header[20] = 0xFF
    table = bytearray(512)
    body = bytearray()
    for cyl, cells in enumerate(tracks):
        at = 2 + cyl * blocks
        table[4 * cyl:4 * cyl + 4] = (at.to_bytes(2, "little")
                                      + (2 * side_len).to_bytes(2, "little"))
        data = bytearray()
        for b in range(0, side_len, 256):
            data += cells[b:b + 256].ljust(256, b"\xFF") + b"\xFF" * 256
        body += data.ljust(blocks * 512, b"\xFF")
    return bytes(header + table + body)


def build_fsd(tracks: list[list[tuple[int, int, int, int, int, bytes]]],
              title: str) -> bytes:
    """An FSD file: each track a list of (c, h, r, n, error, data)."""
    out = bytearray(b"FSD\x01\x02\x03\x04\x05" + title.encode() + b"\0")
    out.append(len(tracks) - 1)
    for cyl, sectors in enumerate(tracks):
        out += bytes([cyl, len(sectors)])
        if not sectors:
            continue
        out.append(0xFF)
        for c, h, r, n, err, data in sectors:
            code = (len(data) // 128).bit_length() - 1
            out += bytes([c, h, r, n, code, err]) + data
    return bytes(out)


# The protected-style track: a duplicate sector number, a deleted data mark,
# a bad data CRC and a 512 byte sector.
PROTECTED_CYL = 3


def protected_sectors() -> list[tuple[int, int, int, int, int, bytes]]:
    def fill(seed: int, n: int) -> bytes:
        return bytes((seed * 37 + i) & 0xFF for i in range(n))

    return [(PROTECTED_CYL, 0, 0, 1, 0x00, fill(1, 256)),
            (PROTECTED_CYL, 0, 1, 1, 0x00, fill(2, 256)),
            (PROTECTED_CYL, 0, 1, 1, 0x00, fill(3, 256)),
            (PROTECTED_CYL, 0, 2, 1, 0x20, fill(4, 256)),
            (PROTECTED_CYL, 0, 3, 1, 0x0E, fill(5, 256)),
            (PROTECTED_CYL, 0, 4, 2, 0x00, fill(6, 512))]


def build_protected_hfe(blank: bytes, tracks: int = 80) -> bytes:
    cells = []
    for cyl in range(tracks):
        if cyl == PROTECTED_CYL:
            sectors = [fm_sector(c, h, r, n, d, 0xF8 if e & 0x20 else 0xFB,
                                 bool(e & 0x0E))
                       for c, h, r, n, e, d in protected_sectors()]
            cells.append(fm_track(sectors))
        else:
            cells.append(fm_track(dfs_sector_track(blank, cyl)))
    return build_hfe(cells)


def build_protected_fsd(blank: bytes, tracks: int = 80) -> bytes:
    out = []
    for cyl in range(tracks):
        if cyl == PROTECTED_CYL:
            out.append(protected_sectors())
        else:
            out.append([(cyl, 0, r, 1, 0, blank[(cyl * 10 + r) * 256:][:256])
                        for r in range(10)])
    return build_fsd(out, "PROTECTED")


def adfs_map_check(sector: bytes) -> int:
    """ADFS old-map check byte: bytes 254 down to 0 added with end-around
    carry, starting from 255."""
    total = 255
    for value in reversed(sector[:255]):
        if total > 255:
            total = (total & 0xFF) + 1
        total += value
    return total & 0xFF


def build_blank_adfs_disc(title: str, sectors: int = 2560,
                          files: list[tuple[str, bytes]] | None = None,
                          boot: int = 0) -> bytes:
    """An ADFS disc with the old (8-bit) map; 2560 sectors is the two-sided
    80-track L format. files are (name, data) pairs placed in the root
    directory, in name order, from sector 7; boot is the boot option."""
    image = bytearray(sectors * 256)
    free_start = bytearray(256)
    free_len = bytearray(256)
    used = 7
    entries = []
    for name, data in sorted(files or []):
        count = (len(data) + 255) // 256
        entry = bytearray(26)
        leaf = bytearray(name.encode("ascii")[:10].ljust(10, b"\r"))
        leaf[0] |= 0x80
        leaf[1] |= 0x80
        entry[0:10] = leaf
        entry[18:22] = len(data).to_bytes(4, "little")
        entry[22:25] = used.to_bytes(3, "little")
        entries.append(bytes(entry))
        image[used * 256:used * 256 + len(data)] = data
        used += count
    free_start[0:3] = used.to_bytes(3, "little")
    free_start[0xFC:0xFF] = sectors.to_bytes(3, "little")
    free_len[0:3] = (sectors - used).to_bytes(3, "little")
    free_len[0xFD] = boot & 3
    free_len[0xFB:0xFD] = b"\x00\x01"
    free_len[0xFE] = 3
    free_start[0xFF] = adfs_map_check(free_start)
    free_len[0xFF] = adfs_map_check(free_len)
    image[0:256] = free_start
    image[256:512] = free_len
    root = bytearray(0x500)
    root[1:5] = b"Hugo"
    root[0x4CC:0x4D6] = b"$".ljust(10, b"\r")
    root[0x4D6:0x4D9] = (2).to_bytes(3, "little")
    root[0x4D9:0x4EC] = title.encode("ascii")[:18].ljust(19, b"\r")
    for index, entry in enumerate(entries):
        root[5 + index * 26:5 + (index + 1) * 26] = entry
    root[0x4FB:0x4FF] = b"Hugo"
    image[0x200:0x700] = root
    return bytes(image)


def build_synthetic_mmb() -> bytes:
    """A four-disc MMB: disc 0 holds one file, the others are empty."""
    hello = b"HELLO FROM DISC ZERO\r"
    discs = [
        ("MMBDISC0", make_mmb.dfs_disc(
            "MMBDISC0", [("$.HELLO", 0x1900, 0x1900, hello)])),
        ("MMBDISC1", make_mmb.dfs_disc("MMBDISC1")),
        ("MMBDISC2", make_mmb.dfs_disc("MMBDISC2")),
        ("MMBDISC3", make_mmb.dfs_disc("MMBDISC3")),
    ]
    return make_mmb.build_mmb(discs)


BOOT_MARKER = "AUTOBOOT-OK"


def boot_text() -> bytes:
    """A !BOOT for boot option 3 (*EXEC): BASIC reads it as typed input."""
    return f'PRINT "{BOOT_MARKER}"\r'.encode("ascii")


def boot_program() -> bytes:
    """A !BOOT for boot option 2 (*RUN): a routine at &1900 that prints the
    marker with OSASCI."""
    code = bytes([
        0xA2, 0x00,              # LDX #0
        0xBD, 0x0E, 0x19,        # loop: LDA msg,X
        0xF0, 0x06,              # BEQ done
        0x20, 0xE3, 0xFF,        # JSR OSASCI
        0xE8,                    # INX
        0xD0, 0xF5,              # BNE loop
        0x60,                    # done: RTS
    ])
    return code + (BOOT_MARKER + "\r").encode("ascii") + b"\0"


def build_boot_dfs_disc(option: int) -> bytes:
    """A DFS disc whose !BOOT prints the marker, with boot option option."""
    if option == 2:
        entry = ("$.!BOOT", 0x1900, 0x1900, boot_program())
    else:
        entry = ("$.!BOOT", 0, 0, boot_text())
    return make_mmb.dfs_disc("BOOTDISC", [entry], boot=option)


def build_boot_mmb() -> bytes:
    """A four-disc MMB whose disc 0 boots with *EXEC !BOOT."""
    discs = [("MMBBOOT0", build_boot_dfs_disc(3))]
    discs += [(f"MMBDISC{n}", make_mmb.dfs_disc(f"MMBDISC{n}"))
              for n in range(1, 4)]
    return make_mmb.build_mmb(discs)


def build_elk_contention_os() -> bytes:
    """Electron OS image that counts a tight RAM loop over one field in each
    display mode and prints the counts, so the ULA's RAM contention shows up
    as different numbers. Needs no BASIC and no keyboard. Characters go to a routine that OSWRCH is
    vectored to, where the text capture reads them."""
    source = """
reset:
    SEI
    CLD
    LDX #$FF
    TXS
    LDA #<wrch
    STA $020E
    LDA #>wrch
    STA $020F
    LDA #0
    STA $FE00
    STA $72
next:
    LDA $72
    ASL A
    ASL A
    ASL A
    STA $FE07
    LDA #$20
    STA $FE05
sync:
    LDA $FE00
    AND #$08
    BEQ sync
    LDA #$20
    STA $FE05
    LDA #0
    STA $70
    STA $71
loop:
    INC $70
    BNE poll
    INC $71
poll:
    LDA $FE00
    AND #$08
    BEQ loop
    LDA #$4D
    JSR wrch
    LDA $72
    CLC
    ADC #$30
    JSR wrch
    LDA #$3D
    JSR wrch
    LDA $71
    JSR hex
    LDA $70
    JSR hex
    LDA #13
    JSR wrch
    LDA #10
    JSR wrch
    INC $72
    LDA $72
    CMP #7
    BNE next
    LDX #0
done_text:
    LDA done_str,X
    BEQ halt
    JSR wrch
    INX
    JMP done_text
halt:
    JMP halt
hex:
    PHA
    LSR A
    LSR A
    LSR A
    LSR A
    TAX
    LDA digits,X
    JSR wrch
    PLA
    AND #$0F
    TAX
    LDA digits,X
    JSR wrch
    RTS
digits:
    .ascii "0123456789ABCDEF"
done_str:
    .ascii "ELK-CONTENTION-DONE"
    .byte 0
wrch:
    RTS
irq:
    RTI
"""
    assembler = Assembler(0xC000)
    code = assembler.assemble(source, "elk_contention")
    image = bytearray(b"\xFF" * 16384)
    image[0:len(code)] = code
    for offset, label in ((0x3FFA, "irq"), (0x3FFC, "reset"),
                          (0x3FFE, "irq")):
        addr = assembler.symbols[label]
        image[offset] = addr & 0xFF
        image[offset + 1] = addr >> 8
    return bytes(image)


class _Program:
    """Straight-line 6502 source with a running cycle count, so a register
    write can be placed on a chosen cycle after a reference point."""

    def __init__(self) -> None:
        self.lines: list[str] = []
        self.cycles = 0
        self.labels = 0

    def label(self) -> str:
        self.labels += 1
        return f"l{self.labels}"

    def op(self, text: str, cycles: int) -> None:
        self.lines.append("    " + text)
        self.cycles += cycles

    def raw(self, text: str) -> None:
        self.lines.append(text)

    def store(self, address: int, value: int) -> None:
        self.op(f"LDA #{value}", 2)
        self.op(f"STA ${address:04X}", 4)

    def delay(self, count: int) -> None:
        """Spend exactly 'count' cycles. A pass of the inner loop with X
        counting 255 down costs 1274 cycles, an outer pass 1281, and a loop
        of n passes costs 5 * n + 1 including its LDX."""
        if count < 2:
            raise ValueError("delay too short")
        total = count
        passes = (count - 3) // 1281
        if passes > 0:
            count -= 1281 * passes + 1
            top, inner = self.label(), self.label()
            self.op(f"LDY #{passes}", 2)
            self.raw(f"{top}:")
            self.op("LDX #255", 0)
            self.raw(f"{inner}:")
            self.op(f"DEX", 0)
            self.op(f"BNE {inner}", 0)
            self.op("DEY", 0)
            self.op(f"BNE {top}", 0)
        loops = min((count - 1) // 5, 255)
        if loops > 0 and count - (5 * loops + 1) == 1:
            loops -= 1
        if loops > 0:
            inner = self.label()
            count -= 5 * loops + 1
            self.op(f"LDX #{loops}", 0)
            self.raw(f"{inner}:")
            self.op("DEX", 0)
            self.op(f"BNE {inner}", 0)
        if count % 2 == 1:
            nxt = self.label()
            self.op(f"JMP {nxt}", 0)
            self.raw(f"{nxt}:")
            count -= 3
        for _ in range(count // 2):
            self.op("NOP", 0)
        self.cycles += total

    def source(self) -> str:
        return "\n".join(self.lines) + "\n"


# Each scan line of the BBC model is 128 cycles with R0 = 127 at the 2 MHz
# character clock, and the picture starts 40 lines after vertical sync begins
# (a 312 line frame with sync at row 34 of 8 lines).
BBC_LINE_CYCLES = 128
BBC_SYNC_TO_PICTURE = 40

BBC_CRTC_MODE0 = (127, 80, 98, 0x28, 38, 0, 32, 34, 1, 7, 0x20, 0, 0x06, 0)
# Cycles from a timer 1 expiry to the first instruction after the wait loop.
BBC_TIMER_TO_WRITE = 54

BBC_SHEILA = {"crtc_addr": 0xFE00, "crtc_data": 0xFE01, "ula": 0xFE20,
              "palette": 0xFE21, "via_t1cl": 0xFE44, "via_t1ll": 0xFE46,
              "via_t1ch": 0xFE45, "via_acr": 0xFE4B, "via_pcr": 0xFE4C,
              "via_ifr": 0xFE4D, "via_ier": 0xFE4E}


def _bbc_fill(prog: _Program, fill: Callable[[int], int]) -> None:
    """Fill the 32 character rows of 640 bytes at &3000 with a byte each."""
    for row in range(32):
        base = 0x3000 + 640 * row
        top = prog.label()
        prog.op(f"LDA #{fill(row)}", 2)
        prog.op("LDX #0", 2)
        prog.raw(f"{top}:")
        prog.op(f"STA ${base:04X},X", 5)
        prog.op(f"STA ${base + 256:04X},X", 5)
        prog.op("DEX", 2)
        prog.op(f"BNE {top}", 3)
        nxt = prog.label()
        prog.op("LDX #127", 2)
        prog.raw(f"{nxt}:")
        prog.op(f"STA ${base + 512:04X},X", 5)
        prog.op("DEX", 2)
        prog.op(f"BPL {nxt}", 3)


def _bbc_palette(prog: _Program, colour: Callable[[int], int]) -> None:
    for entry in range(16):
        prog.store(BBC_SHEILA["palette"],
                   (entry << 4) | (colour(entry) ^ 7))


def _bbc_crtc(prog: _Program, reg: int, value: int) -> None:
    prog.store(BBC_SHEILA["crtc_addr"], reg)
    prog.store(BBC_SHEILA["crtc_data"], value)


BBC_BLUE, BBC_GREEN = 4, 2
BBC_ROW_STRIPES = lambda row: 0xFF if row % 2 == 0 else 0x00  # noqa: E731
BBC_BLACK_WHITE = lambda entry: 0 if entry < 8 else 7  # noqa: E731
# One bit pixels use the pair of palette registers at &FE08 and &FE09: white
# on black, or red on black, for the pixel set to one.
ELK_PALETTE_WHITE = [0xBB, 0xFB] + [0xFF] * 6
ELK_PALETTE_RED = [0xFF, 0xFB] + [0xFF] * 6


def build_bbc_video_os(fill, palette, events, repeat: bool = True,
                       ula: int = 0x9C) -> bytes:
    """Model B operating system image that draws a MODE 0 style picture and
    changes video registers at chosen points of the field.

    'events' is a list of (line, character, writes), each write being
    ('crtc', register, value), ('ula', value), ('pal', entry, colour) or ('palette', function). The
    events are timed from the vertical sync interrupt by a line timer, and the program
    restores every register it changes before the picture starts when
    'repeat' is set. Needs no keyboard and no ROMs but itself."""
    prog = _Program()
    for reg, value in enumerate(BBC_CRTC_MODE0):
        _bbc_crtc(prog, reg, value)
    prog.store(BBC_SHEILA["ula"], ula)
    _bbc_palette(prog, palette)
    prog.store(BBC_SHEILA["via_ier"], 0x7F)
    prog.store(BBC_SHEILA["via_pcr"], 0x01)
    prog.store(BBC_SHEILA["via_acr"], 0x40)
    # Screen wrap for 20 KB, as the MOS sets it for MODE 0 to 2: addressable
    # latch bit 4 clear, bit 5 set.
    prog.store(0xFE42, 0xFF)
    prog.store(0xFE40, 0x04)
    prog.store(0xFE40, 0x0D)
    _bbc_fill(prog, fill)
    init = prog.source()

    labels = prog.labels
    prog = _Program()
    prog.labels = labels
    frame = prog.label()
    prog.raw(f"{frame}:")
    wait = prog.label()
    prog.raw(f"{wait}:")
    prog.op(f"LDA ${BBC_SHEILA['via_ifr']:04X}", 4)
    prog.op("AND #2", 2)
    prog.op(f"BEQ {wait}", 3)
    prog.store(BBC_SHEILA["via_ifr"], 2)
    # System VIA timer 1 free runs with a period of one scan line (64
    # clocks of 1 MHz) from here, as a program that splits the screen
    # locks its timer to the frame.
    prog.store(BBC_SHEILA["via_t1ll"], 62)
    prog.store(BBC_SHEILA["via_t1ch"], 0)
    if repeat:
        for reg, value in enumerate(BBC_CRTC_MODE0):
            if any(w[0] == "crtc" and w[1] == reg
                   for _, _, writes in events for w in writes):
                _bbc_crtc(prog, reg, value)
        prog.store(BBC_SHEILA["ula"], ula)
        if any(w[0] in ("palette", "pal") for _, _, writes in events
               for w in writes):
            _bbc_palette(prog, palette)
    elapsed = 0
    for line, char, writes in events:
        due = BBC_SYNC_TO_PICTURE + line
        if due > elapsed:
            top = prog.label()
            prog.op(f"LDY #{due - elapsed}", 2)
            prog.raw(f"{top}:")
            prog.op(f"LDA ${BBC_SHEILA['via_ifr']:04X}", 0)
            prog.op("AND #$40", 0)
            prog.op(f"BEQ {top}", 0)
            prog.op(f"LDA ${BBC_SHEILA['via_t1cl']:04X}", 0)
            prog.op("DEY", 0)
            prog.op(f"BNE {top}", 0)
            elapsed = due
            prog.cycles = BBC_TIMER_TO_WRITE
        # The write cycle is the last of a store, so start three cycles early.
        prog.delay(char - 3 - prog.cycles)
        for write in writes:
            if write[0] == "crtc":
                _bbc_crtc(prog, write[1], write[2])
            elif write[0] == "ula":
                prog.store(BBC_SHEILA["ula"], write[1])
            elif write[0] == "pal":
                prog.store(BBC_SHEILA["palette"], (write[1] << 4) |
                           (write[2] ^ 7))
            else:
                _bbc_palette(prog, write[1])
    prog.raw(f"    JMP {frame}" if repeat else "    JMP halt")
    loop = prog.source()
    source = f"""
reset:
    SEI
    CLD
    LDX #$FF
    TXS
{init}
{loop}
halt:
    JMP halt
irq:
    RTI
"""
    assembler = Assembler(0xC000)
    code = assembler.assemble(source, "bbc_video")
    image = bytearray(b"\xFF" * 16384)
    if len(code) > 0x3F00:
        raise AsmError("bbc_video image too large")
    image[0:len(code)] = code
    for offset, label in ((0x3FFA, "irq"), (0x3FFC, "reset"),
                          (0x3FFE, "irq")):
        addr = assembler.symbols[label]
        image[offset] = addr & 0xFF
        image[offset + 1] = addr >> 8
    return bytes(image)


ELK_LINE_TICKS = 128
ELK_RTC_LINE = 100


def build_elk_video_os(fill: int, mode: int, palette: list[int], events,
                       start: int = 0x1800) -> bytes:
    """Electron operating system image that draws a screen of one repeated
    byte and changes the mode or palette registers at chosen points of the
    field. 'events' is a list of (line, tick, writes) timed from the real
    time clock interrupt at the start of line 100, each write being
    ('mode', value) or ('palette', eight register values). The program
    restores what it changed after the picture. Needs no BASIC and no
    keyboard."""
    def palette_writes(prog: _Program, values: list[int]) -> None:
        for reg, value in enumerate(values):
            prog.store(0xFE08 + reg, value)

    prog = _Program()
    prog.store(0xFE07, mode << 3)
    prog.store(0xFE02, start & 0xFF)
    prog.store(0xFE03, start >> 8)
    palette_writes(prog, palette)
    init = prog.source()
    labels = prog.labels

    prog = _Program()
    prog.labels = labels
    frame = prog.label()
    prog.raw(f"{frame}:")
    wait = prog.label()
    prog.raw(f"{wait}:")
    prog.op("LDA $FE00", 4)
    prog.op("AND #8", 2)
    prog.op(f"BEQ {wait}", 3)
    prog.store(0xFE05, 0x20)
    prog.cycles = 0
    for line, tick, writes in events:
        due = ((line - ELK_RTC_LINE) % 312) * ELK_LINE_TICKS + tick
        prog.delay(due - 3 - prog.cycles)
        for write in writes:
            if write[0] == "mode":
                prog.store(0xFE07, write[1] << 3)
            else:
                palette_writes(prog, write[1])
    prog.raw(f"    JMP {frame}")
    loop = prog.source()
    source = f"""
reset:
    SEI
    CLD
    LDX #$FF
    TXS
    LDA #$20
    STA $FE05
{init}
    LDA #0
    STA $0070
    LDA #$30
    STA $0071
    LDY #0
fill:
    LDA #{fill}
    STA ($70),Y
    INY
    BNE fill
    INC $0071
    LDA $0071
    CMP #$80
    BNE fill
{loop}
irq:
    RTI
"""
    assembler = Assembler(0xC000)
    code = assembler.assemble(source, "elk_video")
    image = bytearray(b"\xFF" * 16384)
    if len(code) > 0x3F00:
        raise AsmError("elk_video image too large")
    image[0:len(code)] = code
    for offset, label in ((0x3FFA, "irq"), (0x3FFC, "reset"),
                          (0x3FFE, "irq")):
        addr = assembler.symbols[label]
        image[offset] = addr & 0xFF
        image[offset + 1] = addr >> 8
    return bytes(image)


def build_elk_overclock_os() -> bytes:
    """Electron OS image that counts a RAM loop in MODE 6 over five 50 Hz
    clock interrupts beside the display-end interrupts, and prints the loop
    count, the display-end count and the clock count. Characters go to the
    routine OSWRCH is vectored to, as in the contention image."""
    source = """
reset:
    SEI
    CLD
    LDX #$FF
    TXS
    LDA #<wrch
    STA $020E
    LDA #>wrch
    STA $020F
    LDA #0
    STA $FE00
    LDA #$30
    STA $FE07
    LDA #$30
    STA $FE05
sync:
    LDA $FE00
    AND #$08
    BEQ sync
    LDA #$30
    STA $FE05
    LDA #0
    STA $70
    STA $71
    STA $72
    STA $73
    STA $74
loop:
    INC $70
    BNE loop
    INC $71
    BNE poll
    INC $72
poll:
    LDA $FE00
    AND #$0C
    BEQ loop
    TAX
    AND #$04
    BEQ clock
    INC $73
    LDA #$10
    STA $FE05
clock:
    TXA
    AND #$08
    BEQ loop
    LDA #$20
    STA $FE05
    INC $74
    LDA $74
    CMP #5
    BNE loop
    LDX #0
    JSR text
    LDA $72
    JSR hex
    LDA $71
    JSR hex
    LDX #9
    JSR text
    LDA $73
    JSR hex
    LDX #14
    JSR text
    LDA $74
    JSR hex
halt:
    JMP halt
text:
    LDA str,X
    BEQ text_done
    JSR wrch
    INX
    JMP text
text_done:
    RTS
hex:
    PHA
    LSR A
    LSR A
    LSR A
    LSR A
    TAX
    LDA digits,X
    JSR wrch
    PLA
    AND #$0F
    TAX
    LDA digits,X
    JSR wrch
    RTS
digits:
    .ascii "0123456789ABCDEF"
str:
    .ascii "EC LOOP "
    .byte 0
    .ascii " DE "
    .byte 0
    .ascii " RT "
    .byte 0
wrch:
    RTS
irq:
    RTI
"""
    assembler = Assembler(0xC000)
    code = assembler.assemble(source, "elk_overclock")
    image = bytearray(b"\xFF" * 16384)
    image[0:len(code)] = code
    for offset, label in ((0x3FFA, "irq"), (0x3FFC, "reset"),
                          (0x3FFE, "irq")):
        addr = assembler.symbols[label]
        image[offset] = addr & 0xFF
        image[offset + 1] = addr >> 8
    return bytes(image)


# ---------------------------------------------------------------------------
# ROM: synthetic_overclock_rom


def build_overclock_rom() -> bytes:
    """Counts a RAM loop over five vsyncs, with a System VIA T1 free run
    beside it, and prints the loop count, the T1 timeouts and the vsyncs."""
    source = (
        "main:\n"
        "    SEI\n"
        "    LDA #$7F\n"
        "    STA $FE4E\n"
        "    LDA #$40\n"
        "    STA $FE4B\n"
        "    LDA #$0E\n"
        "    STA $FE44\n"
        "    LDA #$27\n"
        "    STA $FE45\n"
        "    LDA #$02\n"
        "    STA $FE4D\n"
        "sync:\n"
        "    LDA $FE4D\n"
        "    AND #$02\n"
        "    BEQ sync\n"
        "    LDA #$42\n"
        "    STA $FE4D\n"
        "    LDA #0\n"
        "    STA $70\n"
        "    STA $71\n"
        "    STA $72\n"
        "    STA $73\n"
        "    STA $74\n"
        "inner:\n"
        "    INC $70\n"
        "    BNE inner\n"
        "    INC $71\n"
        "    BNE poll\n"
        "    INC $72\n"
        "poll:\n"
        "    LDA $FE4D\n"
        "    AND #$42\n"
        "    BEQ inner\n"
        "    TAX\n"
        "    AND #$40\n"
        "    BEQ vsync\n"
        "    INC $73\n"
        "    LDA #$40\n"
        "    STA $FE4D\n"
        "vsync:\n"
        "    TXA\n"
        "    AND #$02\n"
        "    BEQ inner\n"
        "    LDA #$02\n"
        "    STA $FE4D\n"
        "    INC $74\n"
        "    LDA $74\n"
        "    CMP #5\n"
        "    BNE inner\n"
        + puts_call("msg_loop")
        + "    LDA $72\n"
        "    JSR print_hex\n"
        "    LDA $71\n"
        "    JSR print_hex\n"
        + puts_call("msg_t1")
        + "    LDA $73\n"
        "    JSR print_hex\n"
        + puts_call("msg_vs")
        + "    LDA $74\n"
        "    JSR print_hex\n"
        "halt:\n"
        "    JMP halt\n"
        "print_hex:\n"
        "    PHA\n"
        "    LSR A\n"
        "    LSR A\n"
        "    LSR A\n"
        "    LSR A\n"
        "    JSR hex_digit\n"
        "    PLA\n"
        "    AND #$0F\n"
        "hex_digit:\n"
        "    CMP #10\n"
        "    BCC hex_low\n"
        "    ADC #6\n"
        "hex_low:\n"
        "    ADC #$30\n"
        "    JMP OSWRCH\n"
        + PRINT_ROUTINE
        + string_data("msg_loop", "OC LOOP ", cr=False)
        + string_data("msg_t1", " T1 ", cr=False)
        + string_data("msg_vs", " VS ", cr=False)
    )
    return rom_from_source("SYNTH OVERCLOCK", 0xC2, source,
                           constants={"OSWRCH": int(OSWRCH[1:], 16)})


def build_all(output: pathlib.Path) -> dict[str, dict[str, object]]:
    rom_builders = {
        "synthetic_memory_paging_rom": build_memory_paging_rom,
        "synthetic_elk_contention_os_rom": build_elk_contention_os,
        "synthetic_bbc_palette_video_os_rom": lambda: build_bbc_video_os(
            lambda r: 0xFF, lambda i: BBC_BLUE,
            [(100, 70, [("pal", 15, BBC_GREEN)])]),
        "synthetic_bbc_mode_video_os_rom": lambda: build_bbc_video_os(
            lambda r: 0xF0, BBC_BLACK_WHITE, [(128, 70, [("ula", 0xD8)])]),
        "synthetic_bbc_rupture_video_os_rom": lambda: build_bbc_video_os(
            BBC_ROW_STRIPES, BBC_BLACK_WHITE,
            [(35, 70, [("crtc", 12, 0x09), ("crtc", 13, 0x20),
                       ("crtc", 4, 4)]),
             (45, 70, [("crtc", 4, 38)])]),
        "synthetic_bbc_start_video_os_rom": lambda: build_bbc_video_os(
            BBC_ROW_STRIPES, BBC_BLACK_WHITE,
            [(100, 70, [("crtc", 12, 0x06), ("crtc", 13, 0x50)])],
            repeat=False),
        "synthetic_elk_palette_video_os_rom": lambda: build_elk_video_os(
            0xFF, 0, ELK_PALETTE_WHITE,
            [(150, 50, [("palette", ELK_PALETTE_RED)]),
             (280, 0, [("palette", ELK_PALETTE_WHITE)])]),
        "synthetic_elk_mode_video_os_rom": lambda: build_elk_video_os(
            0xF0, 0, ELK_PALETTE_WHITE,
            [(150, 50, [("mode", 4)]), (280, 0, [("mode", 0)])]),
        "synthetic_rs423_rom": build_rs423_rom,
        "synthetic_overclock_rom": build_overclock_rom,
        "synthetic_elk_overclock_os_rom": build_elk_overclock_os,
        "synthetic_tape_rom": build_tape_rom,
        "synthetic_printer_rom": build_printer_rom,
        "synthetic_user_via_rom": build_user_via_rom,
        "synthetic_amx_rom": build_amx_rom,
        "synthetic_cart_ram_rom": build_cart_ram_rom,
        "synthetic_cart_ifj_rom": build_cart_ifj_rom,
        "synthetic_elk_ram_rom": build_elk_ram_rom,
        "synthetic_bank_probe_rom": lambda: build_bank_probe_rom(0xFE30),
        "synthetic_elk_bank_probe_rom": lambda: build_bank_probe_rom(0xFE05),
        "synthetic_mastersd_rom": build_mastersd_rom,
        "synthetic_aqr_rom": lambda: build_aqr_rom(0xFE30, 0, True),
        "synthetic_elk_aqr_rom": lambda: build_aqr_rom(0xFE05, 2, False),
        "cartridge_help_rom_a": lambda: build_help_rom("CART-S0-OK"),
        "cartridge_help_rom_b": lambda: build_help_rom("CART-S1-OK"),
        "cartridge_help_rom_c": lambda: build_help_rom("CART-S2-OK"),
        "cartridge_help_rom_d": lambda: build_help_rom("CART-S3-OK"),
        "cartridge_pair_32k_rom": build_pair_32k_rom,
        "cartridge_romfs_rom": build_romfs_rom,
    }
    assets: dict[str, dict[str, object]] = {}
    for name, builder in rom_builders.items():
        data = builder()
        rel = f"roms/{name}.rom"
        path = output / rel
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
        assets[name] = {
            "path": rel,
            "kind": "rom",
            "size": len(data),
            "sha256": hashlib.sha256(data).hexdigest(),
        }
    cassettes = {
        "cassette_1200hz_capture": build_cassette_1200hz,
        "cassette_bad_crc_capture": build_cassette_bad_crc,
    }
    for name, builder in cassettes.items():
        text = builder()
        rel = f"media/tape/{name}.cass"
        path = output / rel
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding="ascii", newline="\n")
        data = path.read_bytes()
        assets[name] = {
            "path": rel,
            "kind": "tape",
            "size": len(data),
            "sha256": hashlib.sha256(data).hexdigest(),
        }
    for fname, data in make_tapes.build_all().items():
        name = "tape_" + fname.replace(".", "_")
        rel = f"media/tape/{fname}"
        path = output / rel
        path.write_bytes(data)
        assets[name] = {
            "path": rel,
            "kind": "tape",
            "size": len(data),
            "sha256": hashlib.sha256(data).hexdigest(),
        }
    data = build_blank_dfs_disc("BLANK")
    rel = "media/floppy/dfs_blank_80t.ssd"
    path = output / rel
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data)
    assets["dfs_blank_80t_disc"] = {
        "path": rel,
        "kind": "floppy",
        "size": len(data),
        "sha256": hashlib.sha256(data).hexdigest(),
    }
    blank = build_blank_dfs_disc("BLANK")
    protected = build_blank_dfs_disc("PROTECTED")
    for name, rel, data in (
            ("dfs_blank_80t_hfe", "media/floppy/dfs_blank_80t.hfe",
             build_hfe([fm_track(dfs_sector_track(blank, c))
                        for c in range(80)])),
            ("protected_style_hfe", "media/floppy/protected_style.hfe",
             build_protected_hfe(protected)),
            ("protected_style_fsd", "media/floppy/protected_style.fsd",
             build_protected_fsd(protected))):
        (output / rel).write_bytes(data)
        assets[name] = {
            "path": rel,
            "kind": "floppy",
            "size": len(data),
            "sha256": hashlib.sha256(data).hexdigest(),
        }
    data = build_blank_adfs_disc("BLANK")
    rel = "media/floppy/adfs_blank_l.adl"
    path = output / rel
    path.write_bytes(data)
    assets["adfs_blank_l_disc"] = {
        "path": rel,
        "kind": "floppy",
        "size": len(data),
        "sha256": hashlib.sha256(data).hexdigest(),
    }
    data = make_mmb.dfs_disc("VIEWDOC", [("$.VIEW", 0x1900, 0x8023,
                                          b"A text document, not BASIC.\r" * 8)])
    rel = "media/floppy/dfs_view_doc.ssd"
    (output / rel).write_bytes(data)
    assets["dfs_view_doc_disc"] = {
        "path": rel,
        "kind": "floppy",
        "size": len(data),
        "sha256": hashlib.sha256(data).hexdigest(),
    }
    data = bytes((sector * 5 + i) & 0xFF for sector in range(16)
                 for i in range(256))
    rel = "media/hdd/scsi_pattern.dat"
    (output / "media/hdd").mkdir(parents=True, exist_ok=True)
    (output / rel).write_bytes(data)
    assets["scsi_pattern_hdd"] = {
        "path": rel,
        "kind": "hdd",
        "size": len(data),
        "sha256": hashlib.sha256(data).hexdigest(),
    }
    boot_discs = {
        "dfs_boot_opt3_80t_disc": ("dfs_boot_opt3_80t.ssd",
                                   build_boot_dfs_disc(3)),
        "dfs_boot_opt2_80t_disc": ("dfs_boot_opt2_80t.ssd",
                                   build_boot_dfs_disc(2)),
        "dfs_boot_opt0_80t_disc": ("dfs_boot_opt0_80t.ssd",
                                   build_boot_dfs_disc(0)),
        "adfs_boot_opt3_l_disc": (
            "adfs_boot_opt3_l.adl",
            build_blank_adfs_disc("BOOTDISC", files=[("!BOOT", boot_text())],
                                  boot=3)),
        "adfs_boot_opt0_l_disc": (
            "adfs_boot_opt0_l.adl",
            build_blank_adfs_disc("BOOTDISC", files=[("!BOOT", boot_text())],
                                  boot=0)),
    }
    for name, (fname, data) in boot_discs.items():
        rel = f"media/floppy/{fname}"
        (output / rel).write_bytes(data)
        assets[name] = {
            "path": rel,
            "kind": "floppy",
            "size": len(data),
            "sha256": hashlib.sha256(data).hexdigest(),
        }
    for name, rel, data in (
            ("synthetic_mmb", "media/mmc/synthetic.mmb", build_synthetic_mmb()),
            ("synthetic_boot_mmb", "media/mmc/synthetic_boot.mmb",
             build_boot_mmb())):
        path = output / rel
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
        assets[name] = {
            "path": rel,
            "kind": "mmc",
            "size": len(data),
            "sha256": hashlib.sha256(data).hexdigest(),
        }
    return assets


def write_index(output: pathlib.Path, index_path: pathlib.Path,
                assets: dict[str, dict[str, object]],
                required: list[str]) -> None:
    payload = {
        "schema": SCHEMA,
        "generated_utc": _dt.datetime.now(_dt.timezone.utc).isoformat(),
        "assets": {name: assets[name] for name in sorted(assets)},
        "required": sorted(required),
        "missing_required": [name for name in sorted(required)
                             if name not in assets],
    }
    index_path.parent.mkdir(parents=True, exist_ok=True)
    index_path.write_text(json.dumps(payload, indent=2) + "\n",
                          encoding="utf-8")


def merge_asset_index(index_path: pathlib.Path, root: pathlib.Path,
                      output: pathlib.Path,
                      assets: dict[str, dict[str, object]]) -> None:
    if index_path.is_file():
        try:
            payload = json.loads(index_path.read_text(encoding="utf-8"))
        except (OSError, json.JSONDecodeError) as exc:
            raise AsmError(f"cannot read asset index {index_path}: {exc}") from exc
        if not isinstance(payload, dict):
            raise AsmError(f"asset index is not a JSON object: {index_path}")
    else:
        payload = {"schema": SCHEMA, "assets": {}}
    existing_assets = payload.get("assets", {})
    if not isinstance(existing_assets, dict):
        raise AsmError(f"asset index has a bad assets section: {index_path}")
    existing_required = payload.get("required", [])
    if not isinstance(existing_required, list):
        raise AsmError(f"asset index has a bad required list: {index_path}")
    merged = dict(existing_assets)
    for name, entry in assets.items():
        full = output / str(entry["path"])
        rel = os.path.relpath(full, root).replace(os.sep, "/")
        merged[name] = {
            "path": rel,
            "kind": entry["kind"],
            "size": entry["size"],
            "sha256": entry["sha256"],
        }
    required = sorted(set(existing_required) | set(assets))
    payload = {
        "schema": SCHEMA,
        "generated_utc": _dt.datetime.now(_dt.timezone.utc).isoformat(),
        "assets": {name: merged[name] for name in sorted(merged)},
        "required": required,
        "missing_required": [name for name in required
                             if name not in merged],
    }
    index_path.parent.mkdir(parents=True, exist_ok=True)
    index_path.write_text(json.dumps(payload, indent=2) + "\n",
                          encoding="utf-8")


def scenario_requirements(scenario_root: pathlib.Path) -> dict[str, set[str]]:
    requirements: dict[str, set[str]] = {}
    for path in sorted(scenario_root.rglob("*.scn")):
        names: set[str] = set()
        for line in path.read_text(encoding="utf-8").splitlines():
            stripped = line.strip()
            if not stripped or stripped.startswith("#"):
                continue
            if stripped == "steps:":
                break
            if ":" not in stripped:
                continue
            key, value = stripped.split(":", 1)
            if key.strip() == "requires":
                names.update(item.strip() for item in value.split(",")
                             if item.strip())
        requirements[str(path)] = names
    return requirements


def load_index_names(index_path: pathlib.Path) -> set[str]:
    if not index_path.is_file():
        return set()
    try:
        payload = json.loads(index_path.read_text(encoding="utf-8"))
        return set(payload.get("assets", {}))
    except (OSError, json.JSONDecodeError):
        return set()


def validate_scenarios(scenario_root: pathlib.Path,
                       fixture_names: set[str],
                       private_index: pathlib.Path | None
                       ) -> tuple[bool, list[tuple[str, str]]]:
    available = set(fixture_names)
    if private_index is not None:
        available |= load_index_names(private_index)
    unresolved: list[tuple[str, str]] = []
    for scenario, names in scenario_requirements(scenario_root).items():
        for name in sorted(names):
            if name not in available:
                unresolved.append((scenario, name))
    return not unresolved, unresolved


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", default=str(DEFAULT_OUTPUT),
                        help="fixture output folder (default: build/fixtures)")
    parser.add_argument("--index", default=None,
                        help="fixture index path (default: <output>/index.json)")
    parser.add_argument("--scenarios", default=str(DEFAULT_SCENARIOS),
                        help="scenario folder to validate")
    parser.add_argument("--private-index", default=str(DEFAULT_PRIVATE_INDEX),
                        help="existing asset index for non-synthetic assets")
    parser.add_argument("--merge-index", default=None,
                        help="merge fixture entries into this asset index")
    parser.add_argument("--merge-root", default=".",
                        help="root folder for merged index relative paths")
    parser.add_argument("--validate-scenarios", action="store_true",
                        help="also resolve every scenario requires name "
                             "against the fixture and private asset indexes")
    parser.add_argument("--no-validate", action="store_true",
                        help="do not check synthetic fixture coverage")
    return parser.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    args = parse_args(argv)
    output = pathlib.Path(args.output).resolve()
    index_path = (pathlib.Path(args.index).resolve() if args.index
                  else output / "index.json")
    try:
        assets = build_all(output)
        required = sorted(assets)
        write_index(output, index_path, assets, required)
    except (OSError, AsmError) as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 2

    if args.merge_index:
        merge_path = pathlib.Path(args.merge_index).resolve()
        merge_root = pathlib.Path(args.merge_root).resolve()
        try:
            merge_asset_index(merge_path, merge_root, output, assets)
        except (OSError, AsmError) as exc:
            print(f"error: {exc}", file=sys.stderr)
            return 2

    print(f"fixtures: {output}")
    print(f"assets: {len(assets)}")
    print(f"index: {index_path}")
    if args.merge_index:
        print(f"asset index: {pathlib.Path(args.merge_index).resolve()}")
    for name in sorted(assets):
        entry = assets[name]
        print(f"  {name}: {entry['path']} ({entry['size']} bytes)")

    if not args.no_validate:
        manifest = REPO_ROOT / "test" / "manifests" / "synthetic-assets.txt"
        manifest_names = set()
        if manifest.is_file():
            for line in manifest.read_text(encoding="utf-8").splitlines():
                name = line.split("#", 1)[0].strip()
                if name:
                    manifest_names.add(name)
        missing_fixtures = sorted(manifest_names - set(assets))
        if missing_fixtures:
            for name in missing_fixtures:
                print(f"missing fixture: {name}", file=sys.stderr)
            print(f"validation: FAIL ({len(missing_fixtures)} fixtures)")
            return 1
        print(f"fixtures: {len(assets)} assets, manifest complete")

    if args.validate_scenarios:
        scenarios = pathlib.Path(args.scenarios).resolve()
        private_index = (pathlib.Path(args.private_index).resolve()
                         if args.private_index else None)
        if not scenarios.is_dir():
            print(f"error: scenario folder not found: {scenarios}",
                  file=sys.stderr)
            return 2
        ok, unresolved = validate_scenarios(
            scenarios, set(assets), private_index)
        if not ok:
            missing_names = sorted({name for _, name in unresolved})
            for scenario, name in unresolved:
                print(f"unresolved: {scenario}: {name}", file=sys.stderr)
            print(f"scenario validation: FAIL "
                  f"({len(missing_names)} missing names: "
                  f"{', '.join(missing_names)})")
            return 1
        print("scenario validation: OK "
              "(every scenario requires name resolves)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
