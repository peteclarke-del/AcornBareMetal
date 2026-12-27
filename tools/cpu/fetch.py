#!/usr/bin/env python3
"""Fetch the third-party CPU test material into build/cpu-tests/.

Everything comes from git at a pinned commit, so git's object hashes are the
checksums: a file that does not match the commit cannot be checked out.

  fetch.py klaus            Klaus Dormann's 6502/65C02 test binaries
  fetch.py decimal          assemble Dormann's decimal test with ca65 (needs cc65)
  fetch.py interrupt        the same for the interrupt test
  fetch.py extended         the 65C02 extended test without bit ops, WAI, STP
  fetch.py harte SET        one complete SingleStepTests/65x02 set (about 450 MB)
  fetch.py z80              the complete SingleStepTests/z80 set (about 1.5 GB)
  fetch.py i8088            the SingleStepTests/8088 v2 JSON set (about 730 MB)

Sets: 6502 synertek65c02 wdc65c02 rockwell65c02. Used by `make cpu-full`;
`make unit` runs the vendored copies and never fetches. On any failure the
exit status is 2.
"""
import argparse
import os
import re
import shutil
import subprocess
import sys

KLAUS = ("https://github.com/Klaus2m5/6502_65C02_functional_tests.git",
         "7954e2dbb49c469ea286070bf46cdd71aeb29e4b")
HARTE = ("https://github.com/SingleStepTests/65x02.git",
         "2f6980a2d95757486c7bee24355c360e40e2a224")
Z80 = ("https://github.com/SingleStepTests/z80.git",
       "ebe1875d48f374bcfd4b505d8eb8ee751568b5f7")
I8088 = ("https://github.com/SingleStepTests/8088.git",
         "d9d99b76bad5457042fff1ac946c03901f2dc045")
SETS = ("6502", "synertek65c02", "wdc65c02", "rockwell65c02")

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
OUT = os.path.join(ROOT, "build", "cpu-tests")


def git(repo, *args):
    subprocess.run(["git", "-C", repo, *args], check=True,
                   stdout=subprocess.DEVNULL)


def checkout(name, source, paths):
    """Fetch the pinned commit without blobs, then check out only paths."""
    url, commit = source
    repo = os.path.join(OUT, name + ".git")
    os.makedirs(repo, exist_ok=True)
    if not os.path.isdir(os.path.join(repo, ".git")):
        git(repo, "init", "-q")
        git(repo, "remote", "add", "origin", url)
    git(repo, "fetch", "-q", "--depth", "1", "--filter=blob:none",
        "origin", commit)
    git(repo, "-c", "advice.detachedHead=false", "checkout", "-q",
        "--no-overlay", commit, "--", *paths)
    return repo


LD65_CONFIG = """\
MEMORY {
    MAIN: start = $000A, size = $FFF6, file = %%O, fill = yes;
}
SEGMENTS {
    ZEROPAGE: load = MAIN, type = rw;
    DATA:     load = MAIN, type = rw, start = $0200, optional = yes;
    CODE:     load = MAIN, type = ro, start = $%04X;
    VECTORS:  load = MAIN, type = ro, start = $FFFA, optional = yes;
}
"""

# Dormann's sources are for AS65. These rewrites turn them into ca65 input;
# the test logic is untouched. Segment changes follow the origins the
# interrupt test uses.
AS65_TO_CA65 = (
    (r"^\s*noopt\s*(;.*)?$", r""),
    (r"^\s*data\s*(;.*)?$", r'.segment "DATA"'),
    (r"^\s*code\s*(;.*)?$", r'.segment "CODE"'),
    (r"^\s*org\s+zero_page\b.*$", r'.segment "ZEROPAGE"'),
    (r"^\s*org\s+data_segment\b.*$", r'.segment "DATA"'),
    (r"^\s*org\s+code_segment\b.*$", r'.segment "CODE"'),
    (r"^\s*org\s+\$fffa\b.*$", r'.segment "VECTORS"'),
    (r"^\s*org\s.*$", r""),
    (r"^(\w+)\s+equ\s+", r"\1 = "),
    (r"^(\w+)\s+macro\b\s*(.*?)\s*(;.*)?$", r".macro \1 \2"),
    (r"^\s*endm\b", r".endmacro"),
    (r"^(\s*)if\s+(.*?)\s*(;.*)?$", r"\1.if \2"),
    (r"^(\s*)else\b", r"\1.else"),
    (r"^(\s*)endif\b", r"\1.endif"),
    (r"^\s*bss\b.*$", r'.segment "ZEROPAGE"'),
    (r"^(\w+)\s+ds\s+(\S+)", r"\1: .res \2"),
    (r"^(\s*)ds\s+(\S+)", r"\1.res \2"),
    (r"^(\w+)\s+db\s+", r"\1: .byte "),
    (r"^(\w+)\s+dw\s+", r"\1: .word "),
    (r"^(\s+)db\s+", r"\1.byte "),
    (r"^(\s+)dw\s+", r"\1.word "),
    (r"^test_num\s*=", r"test_num .set"),
    (r"\blo~(\w+)", r"<(~\1)"),
    (r"\blo\(", r"<("),
    (r"\bhi\(", r">("),
    (r"\(lo\s+([^,)]+)", r"(<(\1)"),
    (r"^\s*end\b.*$", r""),
)


def convert(text, defs):
    """AS65 source to ca65 source; defs overrides config symbols."""
    out = []
    params = []
    header = 0
    labels = []
    marked = False
    src = text.splitlines()
    for n, line in enumerate(src):
        for pat, rep in AS65_TO_CA65:
            line = re.sub(pat, rep, line)
        for name, value in defs.items():
            line = re.sub(r"^%s\s*=\s*[-\w$]+" % name,
                          "%s = %s" % (name, value), line)
        line = line.replace("!=", "<>")
        if not marked and re.match(r"\s+success\s*(;.*)?$", line):
            line = "pass_trap:\n.export pass_trap\n" + line
            marked = True
        m = re.match(r"\.macro\s+\w+\s*(.*)$", line)
        if m:
            params = m.group(1).split()
            if not params:
                used = 0
                for body in src[n + 1:]:
                    if re.match(r"\s*endm\b", body):
                        break
                    for d in re.findall(r"\\(\d)", body):
                        used = max(used, int(d))
                params = ["p%d" % i for i in range(1, used + 1)]
                line = ".macro %s %s" % (line.split()[1], ", ".join(params))
            header = len(out)
            labels = []
        for i, name in enumerate(params, 1):
            line = line.replace("\\%d" % i, name)
            line = re.sub(r"#%s\b" % name, "#<(%s)" % name, line)
        for lab in re.findall(r"(\w+)\\\?", line):
            if lab not in labels:
                labels.append(lab)
        line = line.replace("\\?", "")
        out.append(line)
        if line.startswith(".endmacro") and labels:
            out.insert(header + 1, ".local " + ", ".join(labels))
    return ".feature labels_without_colons\n%s\n" % "\n".join(out)


def build(name, ext, cputype, defs, code, cpu="6502", nmos_hijack=False):
    """Assemble to NAME<cputype>.bin, a 64 KB image from $000A, and record
    the address of the pass trap, if the source has one, in .pass."""
    src = os.path.join(OUT, "klaus.git", name + ext)
    text = ".setcpu \"%s\"\n" % cpu + convert(open(src).read(), defs)
    if nmos_hijack:
        text = re.sub(r"^\s*trap_ne\s*;(unexpected B-flag!|lost an interrupt)"
                      r".*$", "        nop", text, flags=re.M)
    base = os.path.join(OUT, "%s%d" % (name.split("_")[1], cputype))
    open(base + ".s", "w").write(text)
    open(base + ".cfg", "w").write(LD65_CONFIG % code)
    subprocess.run(["ca65", "-o", base + ".o", base + ".s"], check=True)
    subprocess.run(["ld65", "-C", base + ".cfg", "-o", base + ".bin",
                    "-Ln", base + ".lbl", base + ".o"], check=True)
    for line in open(base + ".lbl"):
        fields = line.split()
        if fields[2] == ".pass_trap":
            open(base + ".pass", "w").write(fields[1][-4:] + "\n")


def decimal(cputype):
    """Dormann's decimal test; every flag is checked, and the end is a trap."""
    defs = {"cputype": cputype, "chk_n": 1, "chk_v": 1, "chk_z": 1}
    build("6502_decimal_test", ".a65", cputype, defs, 0x200)


def interrupt(cputype):
    """Dormann's interrupt test, with the feedback port at $BFFC.

    An NMI that lands in a BRK's vector fetch takes the NMI vector with B
    still set on the stack, and an NMI that arrives with a BRK masks the BRK.
    The source notes that a real NMOS 6502 does both, so the NMOS build does
    not trap on them; the runner checks that only the BRK was lost.
    """
    defs = {"D_clear": cputype}
    build("6502_interrupt_test", ".a65", cputype, defs, 0x400,
          nmos_hijack=cputype == 0)


def extended():
    """Dormann's 65C02 extended opcode test for a part without the Rockwell
    bit instructions, WAI or STP: those opcodes run as the NOPs they are."""
    build("65C02_extended_opcodes_test", ".a65c", 1,
          {"rkwl_wdc_op": 0, "wdc_op": 0}, 0x400, cpu="65C02")


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("what", choices=("klaus", "decimal", "interrupt", "extended", "harte", "z80", "i8088"))
    ap.add_argument("set", nargs="?", choices=SETS)
    args = ap.parse_args()
    try:
        if args.what == "klaus":
            repo = checkout("klaus", KLAUS, ["bin_files"])
            for name in ("6502_functional_test.bin",
                         "65C02_extended_opcodes_test.bin"):
                shutil.copy(os.path.join(repo, "bin_files", name), OUT)
        elif args.what == "decimal":
            checkout("klaus", KLAUS, ["6502_decimal_test.a65"])
            decimal(0)
            decimal(1)
        elif args.what == "interrupt":
            checkout("klaus", KLAUS, ["6502_interrupt_test.a65"])
            interrupt(0)
            interrupt(1)
        elif args.what == "extended":
            checkout("klaus", KLAUS, ["65C02_extended_opcodes_test.a65c"])
            extended()
        elif args.what == "z80":
            checkout("z80", Z80, ["v1"])
        elif args.what == "i8088":
            checkout("i8088", I8088, ["v2"])
        else:
            if args.set is None:
                ap.error("harte needs a set")
            paths = ["%s/v1/%02x.json" % (args.set, op) for op in range(256)]
            checkout("harte", HARTE, paths)
    except (subprocess.CalledProcessError, OSError) as err:
        print("fetch failed: %s" % err, file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main())
