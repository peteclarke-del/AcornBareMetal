#!/usr/bin/env python3
"""Count the AArch64 instructions the Pi image spends on each emulated field.

QEMU's wall-clock speed says nothing about the Pi, but under -icount the
guest's instruction count is exact, so instructions per field is a stable
measure of how heavy the emulator is. Each scenario boots the live image
from a generated card in its own QEMU run, lets the machine reach a steady
state, and counts the instructions between the field markers over a fixed
window. The plugin is tools/qemu-plugins/perfprof.c.
"""

from __future__ import annotations

import argparse
import bisect
import collections
import json
import os
import pathlib
import signal
import socket
import statistics
import subprocess
import sys
import tempfile
import time

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(ROOT / "tools" / "qa"))

import fat_image  # noqa: E402
import make_mmb  # noqa: E402

BUILD = ROOT / "build"
KERNEL = BUILD / "pi-phase0-qemu" / "kernel8.img"
PLUGIN = BUILD / "qemu-plugins" / "libperfprof.so"
REPORT = BUILD / "qemu-perf.json"
BASELINE = ROOT / "test" / "perf" / "baseline.json"
NM = os.environ.get("PREFIX64", "aarch64-none-elf-") + "nm"

# Fields from the keyboard attaching to the machine being at its prompt.
SETTLE_FIELDS = 200

# How long SHIFT+BREAK is held, in guest milliseconds.
SHIFT_HOLD_MS = 15000

# Guest time per instruction is 2^3 ns. The live loop paces itself on the
# guest clock and always runs a field, so only its wait for the next field's
# time would add instructions. At this speed a field's time (20 ms) is fewer
# instructions than the emulator needs, so it never waits, and the USB
# keyboard attaches within a few hundred fields.
ICOUNT = "shift=3,sleep=off"
FIELD_MS = 20.0

# Assumed instructions per cycle for the estimate. The emulator is branchy
# integer code with table lookups, close to what a Cortex-A53 (in order,
# dual issue) and a Cortex-A72 (out of order, three wide) run at about this
# rate on code of this kind. These are guesses, not measurements.
BOARDS = [
    ("Pi 3B+ 1.4 GHz", 1400, 0.8),
    ("Pi 4 1.5 GHz", 1500, 1.5),
    ("Pi 4 1.8 GHz", 1800, 1.5),
]

# Distinct screens must differ by at least this many pixels between the two
# screendumps of a scenario that is running a program.
MOVING_PIXELS = 200

BIG_LOAD = 0x1000
LOAD_ADDRESS = 0x3000

MODE2_PROGRAM = """\
MODE 2
10 GCOL 0,RND(15)
20 MOVE RND(1280),RND(1024)
30 MOVE RND(1280),RND(1024)
40 PLOT 85,RND(1280),RND(1024)
50 GOTO 10
RUN
"""

SOUND_PROGRAM = """\
10 ENVELOPE 1,1,2,-2,2,4,4,4,100,-1,-1,-1,126,100
20 ENVELOPE 2,129,0,0,0,0,0,0,126,-1,0,-1,126,60
30 N=N+1:PRINT "SOUND ";N
40 SOUND &101,1,RND(200),8
50 SOUND &102,1,RND(200),8
60 SOUND &103,2,RND(200),8
70 SOUND &100,-10,RND(7),8
80 GOTO 30
RUN
"""

DISC_PROGRAM = """\
10 N=N+1:PRINT "LOAD ";N
20 *LOAD BIG 3000
30 GOTO 10
RUN
"""


class Skipped(Exception):
    """A scenario that needs an asset the card does not have."""


class Scenario:
    def __init__(self, name: str, text: str, program: str | None = None,
                 machine: str | None = None, warm: int = 250,
                 moving: bool = True):
        self.name = name
        self.text = text
        self.program = program
        self.machine = machine
        self.warm = warm
        self.moving = moving


SCENARIOS = [
    Scenario("mode7-idle", "Model B at the MODE 7 BASIC prompt", warm=150,
             moving=False),
    Scenario("mode2-graphics", "Model B, MODE 2 triangle fill loop in BASIC",
             MODE2_PROGRAM),
    Scenario("sound", "Model B, SOUND and ENVELOPE loop on all channels",
             SOUND_PROGRAM),
    Scenario("disc-load", "Model B, repeated *LOAD of a 4 KB file from DFS",
             DISC_PROGRAM),
    Scenario("master-idle", "Master 128 at the MODE 7 BASIC prompt",
             machine="master128", warm=150, moving=False),
]

def boot_disc(program: str) -> bytes:
    """A DFS disc whose !BOOT types the program in, with boot option 3
    (*EXEC !BOOT), and a 4 KB file for the load scenario."""
    text = program.replace("\n", "\r").encode("ascii")
    big = bytes((i * 7 + 3) & 0xFF for i in range(BIG_LOAD))
    disc = bytearray(make_mmb.dfs_disc("PERF", [
        ("$.!BOOT", 0, 0, text),
        ("$.BIG", LOAD_ADDRESS, LOAD_ADDRESS, big)]))
    disc[256 + 6] |= 3 << 4
    return bytes(disc)


def mark_address(elf: pathlib.Path) -> str:
    out = subprocess.run([NM, str(elf)], capture_output=True, text=True,
                         check=True).stdout
    for line in out.splitlines():
        parts = line.split()
        if len(parts) == 3 and parts[2] == "bbc_perf_mark":
            return parts[0]
    raise RuntimeError(f"no bbc_perf_mark in {elf}")


def symbols(elf: pathlib.Path) -> tuple[list[int], list[str]]:
    out = subprocess.run([NM, "-C", "-n", str(elf)], capture_output=True,
                         text=True, check=True).stdout
    addresses, names = [], []
    for line in out.splitlines():
        parts = line.split(" ", 2)
        if len(parts) == 3 and parts[1] in "tTwW":
            addresses.append(int(parts[0], 16))
            names.append(parts[2])
    return addresses, names


def read_ppm(path: pathlib.Path) -> tuple[int, int, bytes]:
    data = path.read_bytes()
    fields = data.split(None, 4)
    width, height = int(fields[1]), int(fields[2])
    return width, height, data[len(data) - width * height * 3:]


def differing_pixels(a: pathlib.Path, b: pathlib.Path) -> int:
    wa, ha, pa = read_ppm(a)
    wb, hb, pb = read_ppm(b)
    if (wa, ha) != (wb, hb):
        return wa * ha
    return sum(1 for i in range(0, len(pa), 3) if pa[i:i + 3] != pb[i:i + 3])


def colours(path: pathlib.Path) -> int:
    _, _, pixels = read_ppm(path)
    return len({pixels[i:i + 3] for i in range(0, len(pixels), 3)})


def make_card(scenario: Scenario, scratch: pathlib.Path) -> pathlib.Path:
    card = scratch / "card.img"
    command = [sys.executable, str(ROOT / "tools" / "make_sd.py"),
               "--output", str(card)]
    if scenario.program is not None:
        disc = scratch / "perf.ssd"
        disc.write_bytes(boot_disc(scenario.program))
        command += ["--drive0", str(disc)]
    if scenario.machine is not None:
        config = scratch / "acorn.ini"
        config.write_text(f"machine = {scenario.machine}\n")
        command += ["--file", f"{config}=config/acorn.ini"]
    subprocess.run(command, check=True, stdout=subprocess.DEVNULL, cwd=ROOT)
    if scenario.machine == "master128":
        volume = fat_image.FatVolume(card)
        try:
            if volume.find("MOS320.ROM") is None:
                raise Skipped("no Master ROM in the asset index")
        finally:
            volume.close()
    return card


