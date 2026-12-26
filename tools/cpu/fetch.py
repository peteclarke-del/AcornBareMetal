#!/usr/bin/env python3
"""Fetch the third-party CPU test material into build/cpu-tests/.

Everything comes from git at a pinned commit, so git's object hashes are the
checksums: a file that does not match the commit cannot be checked out.

  fetch.py klaus            Klaus Dormann's 6502/65C02 test binaries
  fetch.py harte SET        one SingleStepTests/65x02 set, sampled opcodes
  fetch.py harte SET --all  the same set, every opcode (about 1.3 GB)

Sets: 6502 nes6502 synertek65c02 wdc65c02 rockwell65c02. Offline, or on any
failure, the exit status is 2 and the test runner reports a skip.
"""
import argparse
import os
import subprocess
import sys

KLAUS = ("https://github.com/Klaus2m5/6502_65C02_functional_tests.git",
         "7954e2dbb49c469ea286070bf46cdd71aeb29e4b")
HARTE = ("https://github.com/SingleStepTests/65x02.git",
         "2f6980a2d95757486c7bee24355c360e40e2a224")
SETS = ("6502", "nes6502", "synertek65c02", "wdc65c02", "rockwell65c02")
SAMPLE_STRIDE = 7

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


def opcodes(everything):
    return range(256) if everything else range(0, 256, SAMPLE_STRIDE)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("what", choices=("klaus", "harte"))
    ap.add_argument("set", nargs="?", choices=SETS)
    ap.add_argument("--all", action="store_true")
    args = ap.parse_args()
    try:
        if args.what == "klaus":
            checkout("klaus", KLAUS, ["bin_files"])
        else:
            if args.set is None:
                ap.error("harte needs a set")
            paths = ["%s/v1/%02x.json" % (args.set, op)
                     for op in opcodes(args.all)]
            checkout("harte", HARTE, paths)
    except (subprocess.CalledProcessError, OSError) as err:
        print("fetch failed: %s" % err, file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main())
