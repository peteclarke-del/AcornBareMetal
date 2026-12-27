#!/usr/bin/env python3
"""Convert the SingleStepTests 8088 v2 set (fetched with `fetch.py i8088`)
into the line format test/cpu/i86_suite.c reads. The 80186 has no public
hardware set, so the instructions the two parts share are checked against the
8088.

  mk8088.py --all       every kept test, one .vec file per opcode file, into
                        build/cpu-tests/i8088/ (used by `make cpu-full`)
  mk8088.py --pick K    the K most varied tests of each file, written to
                        test/cpu/vectors/i8088.vec (used by `make unit`)

Left out: opcode files whose metadata status is not normal (FPU escapes,
aliases, undocumented forms), opcodes the 80186 defines differently from the
8086 (EXCLUDED), and shift or rotate by CL with a count of 32 or more, which
the 80186 masks to five bits, PUSH SP through FF /6, and REP-prefixed IDIV,
whose quotient the 8086 and 8088 negate.

One test per line, every number in hex:

  NAME IDX ; bytes ; regs ; ram ; final regs ; final ram ; flag mask

regs are ax bx cx dx cs ss ds es sp bp si di ip flags. Final registers are
complete. The mask has a bit set for each flag the 8088 defines after the
instruction. Bus cycles are not kept.

The SingleStepTests data is MIT licensed, copyright 2024 SingleStepTests.
"""
import argparse
import gzip
import json
import os
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
SRC = os.path.join(ROOT, "build", "cpu-tests", "i8088.git", "v2")
FULL = os.path.join(ROOT, "build", "cpu-tests", "i8088")
UNIT = os.path.join(ROOT, "test", "cpu", "vectors", "i8088.vec")

REGS = "ax bx cx dx cs ss ds es sp bp si di ip flags".split()
# PUSH SP stores the decremented value on the 8086 and the old one on the 80186.
EXCLUDED = {"54"}
SHIFT_CL = {"D2", "D3"}


def status(meta, stem):
    op, _, reg = stem.partition(".")
    e = meta["opcodes"].get(op, {})
    if reg:
        e = e.get("reg", {}).get(reg, {})
    return e


PREFIXES = {0x26, 0x2e, 0x36, 0x3e, 0xf2, 0xf3}


def opcode_bytes(t):
    """The instruction's bytes after its prefixes: the opcode and the ModRM."""
    b = t["bytes"]
    n = 0
    while b[n] in PREFIXES:
        n += 1
    return b[:n], b[n:]


def keep(stem, t):
    prefixes, rest = opcode_bytes(t)
    op = stem.split(".")[0]
    if op in SHIFT_CL and (t["initial"]["regs"]["cx"] & 0xff) >= 32:
        return False
    if stem == "FF.6" and rest[1] == 0xf4:
        return False
    if stem in ("F6.7", "F7.7") and {0xf2, 0xf3} & set(prefixes):
        return False
    return True


def regs(r):
    return " ".join("%x" % r[k] for k in REGS)


def ram(r):
    return " ".join("%x:%x" % (a, v) for a, v in r)


def line(stem, t, mask):
    i, f = t["initial"], t["final"]
    full = dict(i["regs"])
    full.update(f["regs"])
    return "%s %d ; %s ; %s ; %s ; %s ; %s ; %x" % (
        stem, t["idx"], " ".join("%x" % b for b in t["bytes"]), regs(i["regs"]),
        ram(i["ram"]), regs(full), ram(f["ram"]), mask)


def features(t):
    i, f = t["initial"]["regs"], t["final"]["regs"]
    fl = f.get("flags", i["flags"])
    out = {("f", b, fl >> b & 1) for b in range(16)}
    out |= {("df", b) for b in range(16) if (fl ^ i["flags"]) >> b & 1}
    out |= {("cf", i["flags"] & 1), ("af", i["flags"] >> 4 & 1),
            ("nram", len(t["final"]["ram"])), ("len", len(t["bytes"])),
            ("rep", t["bytes"][0] in (0xf2, 0xf3)),
            ("al9x", 0x9a <= (i["ax"] & 0xff) <= 0x9f)}
    # Offsets at the end of a segment wrap.
    out |= {("edge", k) for k in ("sp", "bp", "si", "di", "bx")
            if i[k] >= 0xfffe}
    return out


def pick(tests, k):
    seen, chosen = set(), []
    pool = [(features(t), t) for t in tests]
    while pool and len(chosen) < k:
        best = max(pool, key=lambda p: len(p[0] - seen))
        pool.remove(best)
        chosen.append(best[1])
        seen |= best[0]
    return chosen


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    g = ap.add_mutually_exclusive_group(required=True)
    g.add_argument("--all", action="store_true")
    g.add_argument("--pick", type=int, metavar="K")
    args = ap.parse_args()
    with open(os.path.join(SRC, "metadata.json")) as f:
        meta = json.load(f)
    names = sorted(n for n in os.listdir(SRC) if n.endswith(".json.gz"))
    if len(names) != 323:
        print("expected 323 files in %s, found %d" % (SRC, len(names)),
              file=sys.stderr)
        return 2
    if args.all:
        os.makedirs(FULL, exist_ok=True)
    picked, used = [], 0
    for n in names:
        stem = n[:-8]
        st = status(meta, stem)
        if st.get("status") != "normal" or stem.split(".")[0] in EXCLUDED:
            continue
        mask = st.get("flags-mask", 0xffff)
        with gzip.open(os.path.join(SRC, n), "rt") as f:
            tests = [t for t in json.load(f) if keep(stem, t)]
        used += 1
        if args.all:
            with open(os.path.join(FULL, stem + ".vec"), "w") as o:
                o.write("\n".join(line(stem, t, mask) for t in tests) + "\n")
        else:
            picked += [line(stem, t, mask) for t in pick(tests, args.pick)]
    if not args.all:
        with open(UNIT, "w") as o:
            o.write("# 8088: from SingleStepTests/8088 (MIT, SingleStepTests). "
                    "Format: tools/cpu/mk8088.py\n" + "\n".join(picked) + "\n")
    print("done: %d files" % used)
    return 0


if __name__ == "__main__":
    sys.exit(main())
