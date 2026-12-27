#!/usr/bin/env python3
"""Distil the SingleStepTests 65x02 sets into the small vector files under
test/cpu/vectors/, which `make unit` runs offline.

  mkvectors.py SET [-k N]    read build/cpu-tests/harte.git/SET/v1 (fetch it
                             first with `fetch.py harte SET --all`) and write
                             test/cpu/vectors/SET.vec

A vector file holds, for each opcode the core does not document, the first N
tests that between them cover the most distinct situations: carry and decimal
flag in, page crossing, result flags, bus cycle shape. The choice is
deterministic. One test per line, every number in hex:

  OP pc s a x y p ; addr:val ... ; pc s a x y p ; addr:val ... ; addr:val:k ...

The three groups are the initial and final state with their RAM, then the bus
cycles, k being r or w and val '-' when the reference leaves it open.

The SingleStepTests data is MIT licensed, copyright 2022 Tom Harte.
"""
import argparse
import json
import os
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
SRC = os.path.join(ROOT, "build", "cpu-tests", "harte.git")
OUT = os.path.join(ROOT, "test", "cpu", "vectors")

# Opcodes of the documented 6502.
DOCUMENTED = set()
for op, names in (
    ("ADC", "69 65 75 6D 7D 79 61 71"), ("AND", "29 25 35 2D 3D 39 21 31"),
    ("ASL", "0A 06 16 0E 1E"), ("BCC", "90"), ("BCS", "B0"), ("BEQ", "F0"),
    ("BIT", "24 2C"), ("BMI", "30"), ("BNE", "D0"), ("BPL", "10"),
    ("BRK", "00"), ("BVC", "50"), ("BVS", "70"), ("CLC", "18"), ("CLD", "D8"),
    ("CLI", "58"), ("CLV", "B8"), ("CMP", "C9 C5 D5 CD DD D9 C1 D1"),
    ("CPX", "E0 E4 EC"), ("CPY", "C0 C4 CC"), ("DEC", "C6 D6 CE DE"),
    ("DEX", "CA"), ("DEY", "88"), ("EOR", "49 45 55 4D 5D 59 41 51"),
    ("INC", "E6 F6 EE FE"), ("INX", "E8"), ("INY", "C8"), ("JMP", "4C 6C"),
    ("JSR", "20"), ("LDA", "A9 A5 B5 AD BD B9 A1 B1"),
    ("LDX", "A2 A6 B6 AE BE"), ("LDY", "A0 A4 B4 AC BC"),
    ("LSR", "4A 46 56 4E 5E"), ("NOP", "EA"),
    ("ORA", "09 05 15 0D 1D 19 01 11"), ("PHA", "48"), ("PHP", "08"),
    ("PLA", "68"), ("PLP", "28"), ("ROL", "2A 26 36 2E 3E"),
    ("ROR", "6A 66 76 6E 7E"), ("RTI", "40"), ("RTS", "60"),
    ("SBC", "E9 E5 F5 ED FD F9 E1 F1"), ("SEC", "38"), ("SED", "F8"),
    ("SEI", "78"), ("STA", "85 95 8D 9D 99 81 91"), ("STX", "86 96 8E"),
    ("STY", "84 94 8C"), ("TAX", "AA"), ("TAY", "A8"), ("TSX", "BA"),
    ("TXA", "8A"), ("TXS", "9A"), ("TYA", "98")):
    DOCUMENTED.update(int(x, 16) for x in names.split())

# The 65C02 opcodes that run as no-operations, by what each set defines.
NOP_COMMON = ({0x02, 0x22, 0x42, 0x62, 0x82, 0xC2, 0xE2, 0x44, 0x54, 0xD4,
               0xF4, 0x5C, 0xDC, 0xFC}
              | {op | 3 for op in range(0, 256, 16)}
              | {op | 0xB for op in range(0, 256, 16)}) - {0xCB, 0xDB}
NOP_BITS = {op for op in range(256) if op & 0xF in (7, 0xF)}


def undefined(name):
    if name == "6502":
        return sorted(set(range(256)) - DOCUMENTED)
    if name == "synertek65c02":
        return sorted(NOP_COMMON | NOP_BITS | {0xCB, 0xDB})
    if name == "rockwell65c02":
        return sorted(NOP_COMMON | {0xCB, 0xDB})
    return sorted(NOP_COMMON)


def features(t):
    """What a test exercises, for choosing between tests."""
    i, f, cyc = t["initial"], t["final"], t["cycles"]
    kinds = "".join(c[2][0] for c in cyc)
    cross = any((a[0] ^ b[0]) & 0xFF00 and abs(a[0] - b[0]) < 0x100
                for a, b in zip(cyc, cyc[1:]))
    return {("c", i["p"] & 1), ("d", i["p"] >> 3 & 1), ("v", i["p"] >> 6 & 1),
            ("fc", f["p"] & 1), ("fz", f["p"] >> 1 & 1), ("fn", f["p"] >> 7),
            ("fv", f["p"] >> 6 & 1), ("kinds", kinds), ("x", cross),
            ("a0", f["a"] == 0), ("a80", f["a"] >> 7), ("same", f["a"] == i["a"])}


def pick(tests, k):
    seen, chosen = set(), []
    pool = list(tests)
    while pool and len(chosen) < k:
        best = max(pool[:4096], key=lambda t: len(features(t) - seen))
        pool.remove(best)
        chosen.append(best)
        seen |= features(best)
    return chosen


def state(s):
    ram = " ".join("%x:%x" % (a, v) for a, v in s["ram"])
    return "%x %x %x %x %x %x ; %s" % (s["pc"], s["s"], s["a"], s["x"], s["y"],
                                         s["p"], ram)


def line(op, t):
    cyc = " ".join("%x:%s:%s" % (a, "-" if v is None else "%x" % v, k[0])
                   for a, v, k in t["cycles"])
    return "%02X %s ; %s ; %s" % (op, state(t["initial"]), state(t["final"]), cyc)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("set")
    ap.add_argument("-k", type=int, default=8)
    args = ap.parse_args()
    os.makedirs(OUT, exist_ok=True)
    lines = []
    for op in undefined(args.set):
        path = os.path.join(SRC, args.set, "v1", "%02x.json" % op)
        if not os.path.exists(path) or os.path.getsize(path) == 0:
            print("no data for %02X" % op, file=sys.stderr)
            continue
        with open(path) as f:
            tests = json.load(f)
        jam = args.set == "6502" and op & 0xF == 2 and op not in (
            0x82, 0xA2, 0xC2, 0xE2)
        lines += [line(op, t) for t in pick(tests, 1 if jam else args.k)]
    header = ("# %s: undocumented opcodes, from SingleStepTests/65x02 (MIT, "
              "Tom Harte). Format: tools/cpu/mkvectors.py\n" % args.set)
    with open(os.path.join(OUT, args.set + ".vec"), "w") as f:
        f.write(header + "\n".join(lines) + "\n")
    print("%s: %d tests" % (args.set, len(lines)))


if __name__ == "__main__":
    main()
