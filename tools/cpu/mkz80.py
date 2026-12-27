#!/usr/bin/env python3
"""Convert the SingleStepTests Z80 set (fetched with `fetch.py z80`) into the
line format test/cpu/z80_suite.c reads.

  mkz80.py --all       every test, one .vec file per opcode file, into
                       build/cpu-tests/z80/ (used by `make cpu-full`)
  mkz80.py --pick K    the K most varied tests of each file, written to
                       test/cpu/vectors/z80.vec (used by `make unit`)

One test per line, every number in hex:

  NAME ; initial ; final ; ports

NAME is the opcode file and test number. A state is
  pc sp a b c d e f h l i r wz ix iy af' bc' de' hl' im p q iff1 iff2 ei
followed by ' ; ' and the RAM as addr:val pairs. Ports is addr:val:r|w.
Bus cycles are not kept: the runner checks registers, memory and port
traffic after each instruction.

The SingleStepTests data is MIT licensed, copyright 2024 SingleStepTests.
"""
import argparse
import json
import os
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
SRC = os.path.join(ROOT, "build", "cpu-tests", "z80.git", "v1")
FULL = os.path.join(ROOT, "build", "cpu-tests", "z80")
UNIT = os.path.join(ROOT, "test", "cpu", "vectors", "z80.vec")

FIELDS = ("pc sp a b c d e f h l i r wz ix iy af_ bc_ de_ hl_ im p q iff1 "
          "iff2 ei").split()


def state(s):
    ram = " ".join("%x:%x" % (a, v) for a, v in s["ram"])
    return "%s ; %s" % (" ".join("%x" % s[k] for k in FIELDS), ram)


def line(name, i, t):
    ports = " ".join("%x:%x:%s" % (a, v, d) for a, v, d in t.get("ports", []))
    return "%s %d ; %s ; %s ; %s" % (name.replace(" ", "_"), i,
                                     state(t["initial"]), state(t["final"]),
                                     ports)


def features(t):
    """What a test exercises, for choosing between tests."""
    i, f = t["initial"], t["final"]
    flags = f["f"] ^ i["f"]
    out = {("f", b, f["f"] >> b & 1) for b in range(8)}
    out |= {("df", b) for b in range(8) if flags >> b & 1}
    out |= {("ic", i["f"] & 1), ("a0", f["a"] == 0), ("ei", i["ei"]),
            ("nram", len(f["ram"])), ("ports", len(t.get("ports", [])))}
    return out


def pick(tests, k):
    seen, chosen = set(), []
    pool = list(tests)
    while pool and len(chosen) < k:
        best = max(pool, key=lambda t: len(features(t) - seen))
        pool.remove(best)
        chosen.append(best)
        seen |= features(best)
    return chosen


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    g = ap.add_mutually_exclusive_group(required=True)
    g.add_argument("--all", action="store_true")
    g.add_argument("--pick", type=int, metavar="K")
    args = ap.parse_args()
    names = sorted(n for n in os.listdir(SRC) if n.endswith(".json"))
    if len(names) != 1604:
        print("expected 1604 files in %s, found %d" % (SRC, len(names)),
              file=sys.stderr)
        return 2
    picked = []
    if args.all:
        os.makedirs(FULL, exist_ok=True)
    for n in names:
        with open(os.path.join(SRC, n)) as f:
            tests = json.load(f)
        stem = n[:-5]
        if args.all:
            with open(os.path.join(FULL, stem.replace(" ", "_") + ".vec"), "w") as o:
                o.write("\n".join(line(stem, i, t) for i, t in enumerate(tests)) + "\n")
        else:
            keep = pick(tests, args.pick)
            picked += [line(stem, tests.index(t), t) for t in keep]
    if not args.all:
        with open(UNIT, "w") as o:
            o.write("# z80: from SingleStepTests/z80 (MIT, SingleStepTests). "
                    "Format: tools/cpu/mkz80.py\n" + "\n".join(picked) + "\n")
    print("done: %d files" % len(names))
    return 0


if __name__ == "__main__":
    sys.exit(main())
