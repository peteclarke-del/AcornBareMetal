#!/usr/bin/env python3
"""Count the AArch64 instructions the Pi image spends on each emulated field.

QEMU's wall-clock speed says nothing about the Pi, but under -icount the
guest's instruction count is exact, so instructions per field is a stable
measure of how heavy the emulator is. Each scenario boots the live image
from a generated card in its own QEMU run, lets the machine reach a steady
state, and counts the instructions between the field markers over a fixed
window. The plugin is tools/qemu-plugins/perfprof.c.

The summary goes to stdout and a JSON report to build/qemu-perf.json. The
per-scenario averages are compared with test/perf/baseline.json; the run
fails when one has grown by more than the margin, or when a run costs more
than its allowance (PAIR_ALLOWANCE) over its reference run. --update rewrites
the baseline.

Usage: tools/qa/qemu_perf.py [--scenario NAME ...] [--margin PERCENT]
                             [--update] [--window FIELDS] [--lines N] [--list]
"""

from __future__ import annotations

import argparse
import bisect
import collections
import json
import os
import pathlib
import re
import shutil
import signal
import socket
import statistics
import subprocess
import sys
import tempfile
import threading
import time

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(ROOT / "tools" / "qa"))

import acorn_ctl  # noqa: E402
import fat_image  # noqa: E402
import make_mmb  # noqa: E402
import qemu_common  # noqa: E402
import qemu_ctl  # noqa: E402
import qemu_vnc  # noqa: E402
import rfb_client  # noqa: E402

BUILD = ROOT / "build"
KERNEL = BUILD / "pi-phase0-qemu" / "kernel8.img"
PLUGIN = BUILD / "qemu-plugins" / "libperfprof.so"
REPORT = BUILD / "qemu-perf.json"
BASELINE = ROOT / "test" / "perf" / "baseline.json"
SHOTS = ROOT / "build" / "qemu-perf-shots"
NM = os.environ.get("PREFIX64", "aarch64-none-elf-") + "nm"

# Fields from the keyboard attaching to the machine being at its prompt.
SETTLE_FIELDS = 200

# A program is booted by SHIFT+BREAK. BREAK is held for a few fields, well
# short of the two seconds that open the menu, and the machine resets when
# it is released; SHIFT stays down through the boot.
BREAK_FIELDS = 5
SHIFT_FIELDS = 750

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
# A program that only prints a counter at one place changes about 150.
COUNTER_PIXELS = 100
MCODE_PIXELS = 8
# The most an idle screen may change between two screendumps: the cursor
# blink (one text cell) is a few thousand pixels at most.
IDLE_PIXELS = 4000

BIG_LOAD = 0x1000
ADFS_BIG_LOAD = 0x2000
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

# A CPU-bound machine-code loop: indexed loads and stores, a shift, an
# exclusive or and a subroutine call. Once a pass it counts up eight bytes
# of screen memory at &7C80, which is in MODE 7 and MODE 6, so the picture
# changes and shows the program is running, without a screen cost that
# grows with the speed.
MCODE_PROGRAM = """\
10 DIM C% 120
20 FOR I%=0 TO 2 STEP 2
30 P%=C%
40 [OPT I%
50 .L LDX #0
60 .M LDA &3000,X
70 ASL A
80 EOR #&5A
90 STA &3100,X
100 JSR S
110 INX
120 BNE M
130 INC &7C80
140 INC &7C81
150 INC &7C82
160 INC &7C83
170 INC &7C84
180 INC &7C85
190 INC &7C86
200 INC &7C87
210 JMP L
220 .S INC &70
230 RTS
240 ]
250 NEXT
260 CALL C%
RUN
"""

# BASIC IV spends its time in the statement loop a line breakpoint hooks.
BASIC_LOOP_PROGRAM = """\
10 REPEAT
20 A%=A%+1:PRINT TAB(0,0);A%
30 UNTIL FALSE
RUN
"""

# Prints a line each pass, so the whole text screen scrolls and the renderer
# has the full picture to redraw, as the display options act on it.
SCROLL_PROGRAM = """\
10 REPEAT
20 A%=A%+1:PRINT "LINE ";A%;" OF A SCROLLING TEXT SCREEN"
30 UNTIL FALSE
RUN
"""

# No PRINT, so nearly every instruction is the statement loop.
BASIC_DENSE_PROGRAM = """\
10 REPEAT
20 A%=A%+1:B%=B%+A%:C%=C%+B%:D%=D%+1
30 UNTIL FALSE
RUN
"""

# A step over a line that calls a PROC, as the extension builds it, and that
# never holds here: the line is outside the program and no stack test passes.
STEP_CONDITION = ("(@0C<0x01||@0C>0x01||(@0C==0x01&&@0B<0x00)||"
                  "(@0C==0x01&&@0B>0x00))&&(@25<0x00||(@25==0x00&&"
                  "((S==0xF0&&@1fc==0x01&&@1fd==0x02&&@1fe==0x03)||"
                  "(@05>0xFF||(@05==0xFF&&@04>0xFF)))))")
LINE_CONDITION = "@0A==4&&@0B==0x20&&@0C==0x0F"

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


MUSIC5000_PROGRAM = """\
10 ?&FCFE=0:?&FCFF=&30
20 FOR I=0 TO 127:?(&FD00+I)=&40-&80*(I>63):NEXT
30 ?&FCFF=&3E:?&FD20=&10:?&FD50=0:?&FD70=8:?&FD60=&7F
40 N=N+1:PRINT "TICK ";N:GOTO 40
RUN
"""

BEEBSID_PROGRAM = """\
10 ?&FC38=15:?&FC25=0:?&FC26=&F0:?&FC21=&20:?&FC24=&11
20 N=N+1:PRINT "TICK ";N:GOTO 20
RUN
"""

# The 65C02 client ROM, from the asset index, as the card's TUBE.ROM.
TUBE_ASSETS = [("roms_all_tube_6502_64k_v1_1_19xx_acorn_rom", "TUBE.ROM")]
# The other parasites' client ROMs, each as TUBE.ROM.
TUBE_Z80_ASSETS = [("roms_all_mame_bbc_tube_z80_z80_120_rom", "TUBE.ROM")]
TUBE_6809_ASSETS = [("pitubedirect_jgh_6809_1_0_rom", "TUBE.ROM")]
TUBE_80186_ASSETS = [("pitubedirect_acorn_80186_1_01_rom", "TUBE.ROM")]
TUBE_ARM2_ASSETS = [("pitubedirect_acorn_arm_1_00_rom", "TUBE.ROM")]


class Skipped(Exception):
    """A scenario that needs an asset the card does not have."""


class Scenario:
    def __init__(self, name: str, text: str, program: str | None = None,
                 machine: str | None = None, warm: int = 250,
                 moving: bool = True, settings: str = "", client: str = "",
                 assets: list | None = None,
                 min_change: int = MOVING_PIXELS, counts: bool = False,
                 window_scale: int = 1, adfs: bool = False,
                 needs: str = ""):
        self.name = name
        self.text = text
        self.program = program
        self.machine = machine
        self.warm = warm
        self.moving = moving
        self.min_change = min_change
        # The program prints nothing: it is alive if A% keeps rising.
        self.counts = counts
        # A transfer arrives in bursts timed by the host, so its window must
        # span many of them to give a steady average.
        self.window_scale = window_scale
        # The disc is an ADFS one, with the 8 KB file the program loads.
        self.adfs = adfs
        # An asset the card gets from make_sd.py, without which it skips.
        self.needs = needs
        self.settings = settings
        self.client = client
        self.assets = assets or []


# QEMU's raspi3b reports a Pi 3B; the display scenarios act as a Pi 4 so the
# options under test are not held back.
HOST_PI4 = "host = pi4\n"
CONTROL_PASSWORD = "perf-password"
CONTROL_SETTINGS = f"control = on\ncontrol_password = {CONTROL_PASSWORD}\n"
VNC_SETTINGS = f"remote = on\nremote_password = {qemu_vnc.PASSWORD}\n"
CHURN_INTERVAL = 0.2
# Runs with the control port off: the hooks must cost nothing, so they are held
# to a tighter margin over the baseline than the rest.
CONTROL_OFF_ROWS = ("mode7-idle", "mode7-scroll", "mode2-graphics",
                    "master-idle", "electron-idle")
OFF_MARGIN = 0.2
# A second processor on its own core is paced by a thread the emulator's
# instruction count also sees, so these rows move from run to run by a few
# percent with nothing changed.
PARASITE_MARGIN = 8.0
BLOB_SIZE = 256 * 1024
BASIC_IV_LOOP = "A40AE60AB10BC920F0F6C9CF900C0AAA"
# What a run may cost over its reference run, in instructions per field. The
# figures are absolute, so they do not move when the picture gets cheaper:
# each is the measured growth times under two, so a doubled cost fails. A
# growth under 3k is below the run-to-run spread of 0.03%, so those get 6k.
PAIR_ALLOWANCE = {
    # The control port open, and a client logged in and idle.
    "control-idle": ("mode7-idle", 6_000),
    "control-client": ("mode7-idle", 20_000),
    # A client connecting, pinging and leaving five times a second; a VNC
    # viewer attached and receiving the picture.
    "control-churn": ("mode7-idle", 120_000),
    "vnc-attached": ("mode7-idle", 3_400_000),
    # A breakpoint and a watchpoint armed: the checked run loop.
    "control-armed": ("mode7-idle", 4_800_000),
    # An Electron with a client logged in and idle.
    "electron-control-client": ("electron-idle", 14_000),
    # The device event trace recording every source, on top of a client.
    "control-devtrace": ("control-client", 6_000),
    # The profile counting, and the trace recording, on top of a client.
    "control-profile": ("control-client", 5_300_000),
    "control-trace": ("control-client", 5_600_000),
    # A card file being read over the network.
    "control-transfer": ("mode7-idle", 500_000),
    # A line breakpoint or a step over armed in the BASIC statement loop.
    "basic4-bp": ("basic4-loop", 4_400_000),
    "basic4-step": ("basic4-loop", 4_400_000),
    "basic4-dense-bp": ("basic4-dense", 4_700_000),
    "basic4-dense-step": ("basic4-dense", 4_700_000),
    # The picture options on a screen that scrolls, so every row is drawn.
    "mode7-stretch": ("mode7-scroll", 6_500_000),
    "mode7-scan-light": ("mode7-scroll", 7_000_000),
    "mode7-scan-strong": ("mode7-scroll", 7_000_000),
    "mode7-whole": ("mode7-scroll", 300_000),
    "mode7-scan-light-43": ("mode7-scroll", 200_000),
    # The mouse fitted: the field runs in 500 cycle slices.
    "amx-idle": ("mode7-idle", 530_000),
    # The status bar, idle and while a disc loads.
    "mode7-bar-on": ("mode7-idle", 6_000),
    "disc-bar-on": ("disc-load", 300_000),
    "disc-bar-activity": ("disc-load", 300_000),
}

SCENARIOS = [
    Scenario("mode7-idle", "Model B at the MODE 7 BASIC prompt", warm=150,
             moving=False),
    Scenario("mode7-scroll", "Model B, MODE 7 scrolling text loop in BASIC",
             SCROLL_PROGRAM),
    Scenario("mode2-graphics", "Model B, MODE 2 triangle fill loop in BASIC",
             MODE2_PROGRAM),
    Scenario("sound", "Model B, SOUND and ENVELOPE loop on all channels",
             SOUND_PROGRAM),
    Scenario("disc-load", "Model B, repeated *LOAD of a 4 KB file from DFS",
             DISC_PROGRAM),
    Scenario("control-idle", "Model B at the MODE 7 BASIC prompt with the "
             "control port on and no client", warm=150, moving=False,
             settings=CONTROL_SETTINGS),
    Scenario("control-client", "Model B at the MODE 7 BASIC prompt with a "
             "client logged in and idle", warm=150, moving=False,
             settings=CONTROL_SETTINGS, client="idle"),
    Scenario("control-churn", "Model B at the MODE 7 BASIC prompt with a "
             "client connecting, pinging and leaving five times a second",
             warm=150, moving=False, settings=CONTROL_SETTINGS,
             client="churn"),
    Scenario("vnc-attached", "Model B at the MODE 7 BASIC prompt with a VNC "
             "viewer attached and receiving the picture", warm=150,
             moving=False, settings=VNC_SETTINGS, client="vnc"),
    Scenario("control-devtrace", "Model B at the MODE 7 BASIC prompt with a "
             "client logged in and the device event trace recording every "
             "source", warm=150, moving=False, settings=CONTROL_SETTINGS,
             client="devtrace"),
    Scenario("control-armed", "Model B at the MODE 7 BASIC prompt with a "
             "client logged in, a breakpoint and a watchpoint armed",
             warm=150, moving=False, settings=CONTROL_SETTINGS,
             client="armed"),
    Scenario("control-profile", "Model B at the MODE 7 BASIC prompt with a "
             "client logged in and the execution profile counting",
             warm=150, moving=False, settings=CONTROL_SETTINGS,
             client="profile"),
    Scenario("control-trace", "Model B at the MODE 7 BASIC prompt with a "
             "client logged in and the instruction trace recording",
             warm=150, moving=False, settings=CONTROL_SETTINGS,
             client="trace"),
    Scenario("basic4-loop", "Master 128 running a BASIC loop with a client "
             "logged in and idle", BASIC_LOOP_PROGRAM, machine="master128",
             settings=CONTROL_SETTINGS, client="idle",
             min_change=COUNTER_PIXELS),
    Scenario("basic4-bp", "Master 128 running a BASIC loop with a client "
             "logged in and a line breakpoint on a line that never runs",
             BASIC_LOOP_PROGRAM, machine="master128",
             settings=CONTROL_SETTINGS, client="basicbp",
             min_change=COUNTER_PIXELS),
    Scenario("basic4-step", "Master 128 running a BASIC loop with a client "
             "logged in and a step over armed that never ends",
             BASIC_LOOP_PROGRAM, machine="master128",
             settings=CONTROL_SETTINGS, client="basicstep",
             min_change=COUNTER_PIXELS),
    Scenario("basic4-dense", "Master 128 running a BASIC loop of arithmetic "
             "statements with a client logged in and idle",
             BASIC_DENSE_PROGRAM, machine="master128",
             settings=CONTROL_SETTINGS, client="idle", moving=False,
             counts=True),
    Scenario("basic4-dense-bp", "the arithmetic loop with a line breakpoint "
             "on a line that never runs", BASIC_DENSE_PROGRAM,
             machine="master128", settings=CONTROL_SETTINGS,
             client="basicbp", moving=False, counts=True),
    Scenario("basic4-dense-step", "the arithmetic loop with a step over "
             "armed that never ends", BASIC_DENSE_PROGRAM,
             machine="master128", settings=CONTROL_SETTINGS,
             client="basicstep", moving=False, counts=True),
    Scenario("control-transfer", "Model B at the MODE 7 BASIC prompt while a "
             "client reads a 256 KB card file over and over", warm=150,
             moving=False, settings=CONTROL_SETTINGS, client="get",
             window_scale=6),
    Scenario("mode7-stretch", "Model B, MODE 7 scrolling text loop in BASIC, picture "
             "stretched to fill the screen",
             program=SCROLL_PROGRAM,
             settings=HOST_PI4 + "picture = stretch\n"),
    Scenario("mode7-scan-light", "Model B, MODE 7 scrolling text loop in BASIC, light "
             "scanlines",
             program=SCROLL_PROGRAM,
             settings=HOST_PI4 + "picture = stretch\ndisplay_type = rgb_light\n"),
    Scenario("mode7-scan-strong", "Model B, MODE 7 scrolling text loop in BASIC, strong "
             "scanlines",
             program=SCROLL_PROGRAM,
             settings=HOST_PI4 + "picture = stretch\ndisplay_type = rgb_strong\n"),
    Scenario("mode2-stretch", "Model B, MODE 2 triangle fill loop in BASIC, "
             "picture stretched to fill the screen", MODE2_PROGRAM,
             settings=HOST_PI4 + "picture = stretch\n"),
    Scenario("mode2-scan-light", "Model B, MODE 2 triangle fill loop in BASIC, "
             "light scanlines at the default picture (two rows to a line "
             "at 720p)", MODE2_PROGRAM, settings=HOST_PI4 + "display_type = rgb_light\n"),
    Scenario("mode2-scan-strong", "Model B, MODE 2 triangle fill loop in "
             "BASIC, strong scanlines at the default picture", MODE2_PROGRAM,
             settings=HOST_PI4 + "display_type = rgb_strong\n"),
    Scenario("mode7-whole", "Model B, MODE 7 scrolling text loop in BASIC, picture at "
             "a whole-number scale",
             program=SCROLL_PROGRAM,
             settings=HOST_PI4 + "picture = whole\n"),
    Scenario("mode7-scan-light-43", "Model B, MODE 7 scrolling text loop in BASIC, "
             "light scanlines at the default picture",
             program=SCROLL_PROGRAM,
             settings=HOST_PI4 + "display_type = rgb_light\n"),
    Scenario("master-stretch", "Master 128, MODE 7 scrolling text loop in BASIC, "
             "picture stretched to fill the screen", machine="master128",
             program=SCROLL_PROGRAM,
             settings=HOST_PI4 + "picture = stretch\n"),
    Scenario("fps-on", "Model B at the MODE 7 BASIC prompt with the frame "
             "rate counter on", warm=150, moving=False,
             settings="fps = on\n"),
    Scenario("mode7-bar-on", "Model B at the MODE 7 BASIC prompt with the "
             "status bar on", warm=150, moving=False,
             settings=HOST_PI4 + "statusbar = on\n"),
    Scenario("disc-bar-on", "Model B, repeated *LOAD of a 4 KB file with the "
             "status bar on", DISC_PROGRAM,
             settings=HOST_PI4 + "statusbar = on\n"),
    Scenario("disc-bar-activity", "Model B, repeated *LOAD of a 4 KB file "
             "with the status bar on activity", DISC_PROGRAM,
             settings=HOST_PI4 + "statusbar = activity\n"),
    Scenario("master-idle", "Master 128 at the MODE 7 BASIC prompt",
             machine="master128", warm=150, moving=False),
    Scenario("electron-idle", "Electron at the MODE 6 BASIC prompt",
             machine="electron", warm=150, moving=False),
    Scenario("electron-adfs-load", "Electron with the Plus 3, repeated *LOAD "
             "of an 8 KB file from ADFS", DISC_PROGRAM, machine="electron",
             settings="[electron]\nplus3 = on\n", adfs=True,
             window_scale=2),
    Scenario("electron-dfs-load", "Electron with the Plus 3 and its DFS, "
             "repeated *LOAD of a 4 KB file from DFS", DISC_PROGRAM,
             machine="electron",
             settings="[electron]\nplus3 = on\nplus3_dfs = on\n",
             window_scale=2, needs="electron_dfs_rom"),
    Scenario("electron-control-client", "Electron at the MODE 6 BASIC prompt "
             "with a client logged in and idle", machine="electron",
             warm=150, moving=False, settings=CONTROL_SETTINGS,
             client="idle"),
    Scenario("bbc_b_overclock_2x", "Model B at the MODE 7 BASIC prompt with "
             "the CPU at 2x", warm=150, moving=False,
             settings=HOST_PI4 + "[modelb]\noverclock = 2x\n"),
    Scenario("bbc_b_overclock_8x", "Model B at the MODE 7 BASIC prompt with "
             "the CPU at 8x", warm=150, moving=False,
             settings="host = pi5\n[modelb]\noverclock = 8x\n"),
    Scenario("bbc_b_mcode_off",
             "Model B running a machine-code loop, CPU unclocked",
             MCODE_PROGRAM, min_change=MCODE_PIXELS,
             settings="host = pi5\n"),
    Scenario("bbc_b_mcode_2x",
             "Model B running a machine-code loop, CPU at 2x",
             MCODE_PROGRAM, min_change=MCODE_PIXELS,
             settings="host = pi5\n[modelb]\noverclock = 2x\n"),
    Scenario("bbc_b_mcode_16x",
             "Model B running a machine-code loop, CPU at 16x",
             MCODE_PROGRAM, min_change=MCODE_PIXELS,
             settings="host = pi5\n[modelb]\noverclock = 16x\n"),
    Scenario("bbc_b_mode2_off",
             "Model B, MODE 2 triangle fill loop in BASIC, CPU unclocked",
             MODE2_PROGRAM,
             settings="host = pi5\n"),
    Scenario("bbc_b_mode2_16x",
             "Model B, MODE 2 triangle fill loop in BASIC, CPU "
             "at 16x",
             MODE2_PROGRAM,
             settings="host = pi5\n[modelb]\noverclock = 16x\n"),
    Scenario("electron_mcode_off",
             "Electron running a machine-code loop, CPU unclocked",
             MCODE_PROGRAM, machine="electron", adfs=True,
             min_change=MCODE_PIXELS,
             settings="host = pi5\n[electron]\nplus3 = on\n"),
    Scenario("electron_mcode_2x",
             "Electron running a machine-code loop, CPU at 2x",
             MCODE_PROGRAM, machine="electron", adfs=True,
             min_change=MCODE_PIXELS,
             settings="host = pi5\n[electron]\nplus3 = on\noverclock = 2x\n"),
    Scenario("electron_mcode_16x",
             "Electron running a machine-code loop, CPU at 16x",
             MCODE_PROGRAM, machine="electron", adfs=True,
             min_change=MCODE_PIXELS,
             settings="host = pi5\n[electron]\nplus3 = on\noverclock = 16x\n"),
    Scenario("electron_mode2_off",
             "Electron, MODE 2 triangle fill loop in BASIC, CPU unclocked",
             MODE2_PROGRAM, machine="electron", adfs=True,
             settings="host = pi5\n[electron]\nplus3 = on\n"),
    Scenario("electron_mode2_16x",
             "Electron, MODE 2 triangle fill loop in BASIC, CPU at 16x",
             MODE2_PROGRAM, machine="electron", adfs=True,
             settings="host = pi5\n[electron]\nplus3 = on\noverclock = 16x\n"),
    Scenario("master_overclock_4x", "Master 128 at the MODE 7 BASIC prompt "
             "with the CPU at 4x", machine="master128", warm=150,
             moving=False,
             settings=HOST_PI4 + "[master128]\noverclock = 4x\n"),
    Scenario("electron-turbo", "Electron with the Slogger board in turbo mode, "
             "at the BASIC prompt", machine="electron", warm=150, moving=False,
             settings="[electron]\nboard = mrb\nmrb_mode = turbo\n"),
    Scenario("amx-idle", "Model B at the MODE 7 BASIC prompt with the AMX "
             "mouse on the user port", warm=150, moving=False,
             settings=HOST_PI4 + "[modelb]\nuser_port = amx_mouse\n"),
    Scenario("music5000-play", "Model B with the Music 5000 playing a note "
             "while BASIC counts", MUSIC5000_PROGRAM,
             settings=HOST_PI4 + "[modelb]\nslot15 = BASIC2.ROM\nslot14 = DNFS.ROM\nbus_music5000 = on\n"),
    Scenario("beebsid-play", "Model B with BeebSID playing a note while "
             "BASIC counts", BEEBSID_PROGRAM,
             settings=HOST_PI4 + "[modelb]\nslot15 = BASIC2.ROM\nslot14 = DNFS.ROM\nbus_beebsid = on\n"),
    Scenario("parasite-65c02", "Master 128 with a 65C02 second processor at "
             "the BASIC prompt", machine="master128", warm=150, moving=False,
             settings=HOST_PI4 + "[master128]\ntube = 65c02\ntube_rom = TUBE.ROM\n",
             assets=TUBE_ASSETS),
    Scenario("bbc-6502-tube", "Model B with a 6502 second processor at the "
             "BASIC prompt", warm=150, moving=False,
             settings=HOST_PI4 + "[modelb]\nslot15 = BASIC2.ROM\nslot14 = DNFS.ROM\ntube = 65c02\ntube_rom = TUBE.ROM\n",
             assets=TUBE_ASSETS),
    Scenario("electron-plus1-ap5-plus3", "Electron with the Plus 1, AP5 and "
             "Plus 3 at the BASIC prompt", machine="electron", warm=150,
             moving=False,
             settings="[electron]\nplus1 = on\nplus3 = on\nap5 = on\n"),
    Scenario("parasite-z80", "Master 128 with a Z80 second processor at "
             "the client's prompt", machine="master128", warm=150, moving=False,
             settings=HOST_PI4 + "[master128]\ntube = z80\ntube_rom = TUBE.ROM\n",
             assets=TUBE_Z80_ASSETS),
    Scenario("parasite-6809", "Master 128 with a 6809 second processor at "
             "the client's prompt", machine="master128", warm=150, moving=False,
             settings=HOST_PI4 + "[master128]\ntube = 6809\ntube_rom = TUBE.ROM\n",
             assets=TUBE_6809_ASSETS),
    Scenario("parasite-80186", "Master 128 with an 80186 second processor at "
             "the client's prompt", machine="master128", warm=150, moving=False,
             settings=HOST_PI4 + "[master128]\ntube = 80186\ntube_rom = TUBE.ROM\n",
             assets=TUBE_80186_ASSETS),
    Scenario("parasite-arm2", "Master 128 with an ARM2 second processor at "
             "the client's prompt", machine="master128", warm=150, moving=False,
             settings=HOST_PI4 + "[master128]\ntube = arm2\ntube_rom = TUBE.ROM\n",
             assets=TUBE_ARM2_ASSETS),
]

# The system ROM each machine needs on the card.
SYSTEM_ROMS = {"master128": "MOS320.ROM", "electron": "ELECTRON.ROM"}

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


def adfs_disc(program: str) -> bytes:
    """An ADFS disc whose !BOOT types the program in, with boot option 3
    (*EXEC !BOOT), and an 8 KB file for the load scenario."""
    import build_synthetic_fixtures as fixtures
    text = program.replace("\n", "\r").encode("ascii")
    big = bytes((i * 7 + 3) & 0xFF for i in range(ADFS_BIG_LOAD))
    return fixtures.build_blank_adfs_disc(
        "PERF", files=[("!BOOT", text), ("BIG", big)], boot=3)


def mark_address(elf: pathlib.Path) -> str:
    out = subprocess.run([NM, str(elf)], capture_output=True, text=True,
                         check=True).stdout
    for line in out.splitlines():
        parts = line.split()
        if len(parts) == 3 and parts[2] == "bbc_perf_mark":
            return parts[0]
    raise RuntimeError(f"no bbc_perf_mark in {elf}")


def source_lines(elf: pathlib.Path, blocks: list, count: int) -> list[dict]:
    """The `count` source lines that run the most instructions. Each block is
    (address, instructions, runs); the hottest blocks are expanded to their
    instructions and looked up in batches. Percentages are of every
    instruction run, not of the blocks looked up; unresolved addresses are
    left out."""
    if count <= 0:
        return []
    everything = sum(size * runs for _, size, runs in blocks)
    blocks = sorted(blocks, key=lambda b: b[1] * b[2], reverse=True)[:4000]
    addresses = [(pc + 4 * i, runs) for pc, size, runs in blocks
                 for i in range(size)]
    tool = os.environ.get("PREFIX64", "aarch64-none-elf-") + "addr2line"
    where: list[str] = []
    for start in range(0, len(addresses), 1000):
        chunk = addresses[start:start + 1000]
        out = subprocess.run([tool, "-e", str(elf)] + [f"{a:x}"
                                                        for a, _ in chunk],
                             capture_output=True, text=True,
                             check=True).stdout
        where += out.splitlines()
    share: collections.Counter = collections.Counter()
    for (_, runs), line in zip(addresses, where):
        if line.startswith("??"):
            continue
        share[line.rsplit("/", 1)[-1].split(" ")[0]] += runs
    return [{"line": line, "percent": round(100 * v / everything, 1)}
            for line, v in share.most_common(count)]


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
    args: tuple[str, ...] = ()
    files: list[tuple[pathlib.Path, str]] = []
    if scenario.program is not None:
        disc = scratch / ("perf.adl" if scenario.adfs else "perf.ssd")
        if scenario.adfs:
            # make_sd.py takes only DFS images, so the disc goes on as a file.
            disc.write_bytes(adfs_disc(scenario.program))
            files.append((disc, "DRIVE0.ADL"))
        else:
            disc.write_bytes(boot_disc(scenario.program))
            args = ("--drive0", str(disc))
    machine = f"machine = {scenario.machine}\n" if scenario.machine else ""
    # The file replaces the configuration make_sd would write for the disc.
    drive = ("drive0 = " + ("DRIVE0.ADL" if scenario.adfs else "DRIVE0.SSD")
             + "\n" if scenario.program is not None else "")
    # QEMU has no network: its notice must not land in a measured window.
    # The bar is on by default; a scenario that measures it turns it on.
    config = (machine + drive + "notice.network = log\nstatusbar = off\n"
              + scenario.settings)
    index = json.loads((ROOT / "build" / "asset-index.json").read_text())
    if scenario.needs and scenario.needs not in index["assets"]:
        raise Skipped(f"no {scenario.needs} in the asset index")
    for asset, card_name in scenario.assets:
        entry = index["assets"].get(asset)
        if entry is None or not (ROOT / entry["path"]).is_file():
            raise Skipped(f"no {asset} in the asset index")
        files.append((ROOT / entry["path"], card_name))
    if scenario.client == "get":
        blob = scratch / "blob.bin"
        blob.write_bytes(bytes((i * 7 + 1) & 0xFF for i in range(BLOB_SIZE)))
        files.append((blob, "BLOB.BIN"))
    qemu_common.make_card(card, scratch, config=config,
                          config_name="config/acorn.ini", files=tuple(files),
                          args=args, quiet=True)
    rom = SYSTEM_ROMS.get(scenario.machine or "")
    if rom is not None:
        volume = fat_image.FatVolume(card)
        try:
            if volume.find(rom) is None:
                raise Skipped(f"no {rom} in the asset index")
        finally:
            volume.close()
    return card


def read_progress(path: pathlib.Path) -> tuple[int, int]:
    """Fields seen, and fields since the trigger or -1."""
    try:
        seen, since = path.read_text().split()
        return int(seen), int(since)
    except (OSError, ValueError):
        return 0, -1


class Monitor:
    def __init__(self, path: pathlib.Path, process: subprocess.Popen):
        end = time.monotonic() + 600
        while True:
            if process.poll() is not None:
                raise RuntimeError("QEMU stopped before its monitor opened")
            if time.monotonic() > end:
                raise RuntimeError("no QEMU monitor")
            try:
                self.sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
                self.sock.connect(str(path))
                self.sock.settimeout(1.0)
                break
            except OSError:
                time.sleep(0.5)

    def command(self, text: str) -> None:
        self.sock.sendall(text.encode() + b"\n")
        time.sleep(0.1)
        try:
            while self.sock.recv(4096):
                pass
        except (socket.timeout, BlockingIOError):
            pass


class Qmp(Monitor):
    """QMP, for keys pressed and released one at a time; the monitor's
    sendkey releases every key it pressed at once."""

    def __init__(self, path: pathlib.Path, process: subprocess.Popen):
        super().__init__(path, process)
        self.command(json.dumps({"execute": "qmp_capabilities"}))

    def keys(self, names: list, down: bool) -> None:
        events = [{"type": "key", "data": {
            "down": down, "key": {"type": "qcode", "data": name}}}
            for name in names]
        self.reply(json.dumps({"execute": "input-send-event",
                               "arguments": {"events": events}}))

    def reply(self, text: str) -> None:
        """Send a command and return at its reply. BREAK is held for a count
        of fields, so a press must not wait out the socket's timeout."""
        self.sock.sendall(text.encode() + b"\n")
        got = b""
        try:
            while b'"return"' not in got and b'"error"' not in got:
                data = self.sock.recv(4096)
                if not data:
                    break
                got += data
        except (socket.timeout, BlockingIOError):
            pass


class Client:
    """A logged-in control port client for the scenarios that need one. The
    measuring window opens once it is in, or for a program when BREAK starts
    it (the client is in by then), so neither setup is counted."""

    def __init__(self, port: int, mode: str):
        self.port = port
        self.mode = mode
        self.ctl = None
        self.stop = threading.Event()
        self.thread = None
        self.error = ""
        self.vnc_port = 0
        self.marker = b"remote: listening on" if mode == "vnc" \
            else b"control: listening"

    def try_connect(self) -> bool:
        if self.mode == "vnc":
            return self.attach_viewer()
        try:
            ctl = acorn_ctl.Client("127.0.0.1", self.port, timeout=5.0)
            if qemu_ctl.login(ctl, CONTROL_PASSWORD) != "ok":
                ctl.close()
                return False
        except (OSError, EOFError):
            return False
        ctl.sock.settimeout(60.0)
        if self.mode == "armed":
            for line in ("bp add 0120", "watch add 0900 4 rw"):
                if not ctl.ask(line).startswith("ok"):
                    self.error = f"{line} refused"
        if self.mode in ("profile", "trace"):
            if ctl.ask(f"{self.mode} on") != "ok":
                self.error = f"{self.mode} on refused"
        if self.mode == "devtrace" and ctl.ask("trace dev all on") != "ok":
            self.error = "trace dev all on refused"
        if self.mode == "basicbp":
            self.arm_basic_line(ctl, LINE_CONDITION)
        if self.mode == "basicstep":
            self.arm_basic_line(ctl, STEP_CONDITION)
        self.ctl = ctl
        if self.mode in ("get", "churn"):
            loop = self.read_loop if self.mode == "get" else self.churn_loop
            self.thread = threading.Thread(target=loop, daemon=True)
            self.thread.start()
        return True

    def attach_viewer(self) -> bool:
        """A VNC viewer that asks for every update and reads it."""
        viewer = rfb_client.RFBClient("127.0.0.1", self.vnc_port,
                                      password=qemu_vnc.PASSWORD, timeout=30)
        try:
            viewer.connect()
        except (rfb_client.RFBError, OSError):
            viewer.close()
            return False
        self.ctl = viewer
        self.thread = threading.Thread(target=self.view_loop, daemon=True)
        self.thread.start()
        return True

    def view_loop(self) -> None:
        try:
            first = True
            while not self.stop.is_set():
                self.ctl.request(incremental=not first)
                first = False
                self.ctl.read_update()
        except (rfb_client.RFBError, OSError, EOFError):
            pass  # the run ended and QEMU went away

    def churn_loop(self) -> None:
        """Log in, ping and leave, over and over, as a script that opens a
        connection per command does."""
        self.ctl.close()
        try:
            while not self.stop.wait(CHURN_INTERVAL):
                ctl = acorn_ctl.Client("127.0.0.1", self.port, timeout=30.0)
                try:
                    if qemu_ctl.login(ctl, CONTROL_PASSWORD) == "ok":
                        ctl.ask("ping")
                finally:
                    ctl.close()
        except (OSError, EOFError):
            pass  # the run ended and QEMU went away

    def counter(self) -> int:
        """A% of the running program: the resident integer variable at &0404."""
        reply = self.ctl.ask("peek 0404 4").replace(" ", "")
        return int.from_bytes(bytes.fromhex(reply), "little")

    def arm_basic_line(self, ctl, condition: str) -> None:
        """A line breakpoint or step as the VS Code extension sets it: a
        conditional breakpoint in the BASIC IV statement loop whose condition
        is never true, so it is tested at every statement."""
        for bank in range(15, -1, -1):
            reply = ctl.ask(f"find @{bank}:8000 16384 {BASIC_IV_LOOP}")
            hit = re.match(r"ok \d+\s+(\S+)", reply)
            if hit:
                offset = int(hit.group(1), 16) + 2
                address = 0x8000 + offset if offset < 0x4000 else offset
                line = f"bp add {address:04X} bank={bank} if {condition}"
                if not ctl.ask(line).startswith("ok"):
                    self.error = f"{line} refused"
                return
        self.error = "no BASIC IV statement loop found"

    def read_loop(self) -> None:
        try:
            while not self.stop.is_set():
                head = self.ctl.ask("get BLOB.BIN")
                if head != f"data {BLOB_SIZE}":
                    self.error = f"get: {head}"
                    return
                self.ctl.exact(BLOB_SIZE + 1)
        except (OSError, EOFError):
            pass  # the run ended and QEMU went away

    def close(self) -> None:
        self.stop.set()
        if self.ctl is not None:
            self.ctl.close()
        if self.thread is not None:
            self.thread.join(timeout=5)


def percentile(values: list[int], pct: int) -> float:
    """The pct-th percentile by nearest rank, to show how far apart the cheap
    and dear fields of a run are."""
    ordered = sorted(values)
    return ordered[min(len(ordered) - 1, len(ordered) * pct // 100)]


def run_scenario(scenario: Scenario, window: int, mark: str,
                 scratch: pathlib.Path, lines: int = 0) -> dict:
    window *= scenario.window_scale
    card = make_card(scenario, scratch)
    out = scratch / "perf.txt"
    progress = scratch / "progress.txt"
    trigger = scratch / "trigger"
    serial = scratch / "serial.log"
    monitor_path = scratch / "monitor"
    qmp_path = scratch / "qmp"
    plugin = (f"{PLUGIN},mark={mark},warm={scenario.warm},window={window},"
              f"trigger={trigger},out={out},progress={progress}")
    env = dict(os.environ, QEMU_SD=str(card), QEMU_SERIAL=str(serial),
               QEMU_MONITOR=str(monitor_path), QEMU_QMP=str(qmp_path),
               QEMU_TIMEOUT=os.environ.get("QEMU_TIMEOUT", "1500"),
               QEMU_EXTRA=f"-icount {ICOUNT}", QEMU_PLUGIN=plugin)
    client = None
    if scenario.client:
        port = qemu_vnc.free_port()
        env["QEMU_CTL_PORT"] = str(port)
        client = Client(port, scenario.client)
        if scenario.client == "vnc":
            client.vnc_port = qemu_vnc.free_port()
            env["QEMU_VNC_PORT"] = str(client.vnc_port)
    trigger.unlink(missing_ok=True)
    serial.unlink(missing_ok=True)
    shots = []
    counts = []
    started = time.monotonic()
    process = subprocess.Popen(
        [str(ROOT / "tools" / "run_qemu.sh"), "--headless", str(KERNEL)],
        env=env, stdout=subprocess.DEVNULL, start_new_session=True)
    try:
        # QEMU creates the log when it starts, which is when the run gets
        # the lock; the waits below are not for time spent queueing.
        while not serial.exists() and process.poll() is None:
            time.sleep(0.25)
        monitor = Monitor(monitor_path, process)
        qmp = Qmp(qmp_path, process)
        # A program is started by BREAK with SHIFT held, which boots the
        # disc; the warm-up is counted from there. A scenario without a
        # program starts counting at once and needs no key.
        waiting = scenario.program is not None
        attached = None
        break_up = shift_up = None
        if not waiting and client is None:
            trigger.touch()
        shot_at = [scenario.warm + window // 10,
                   scenario.warm + 9 * window // 10]
        count_at = [scenario.warm + window // 10,
                    scenario.warm + window // 2] if scenario.counts else []
        while process.poll() is None:
            seen, reached = read_progress(progress)
            if client is not None and client.ctl is None and \
                    serial.exists() and \
                    client.marker in serial.read_bytes():
                if client.try_connect() and scenario.program is None:
                    trigger.touch()
                else:
                    time.sleep(1)
            if waiting and attached is None and serial.exists() and \
                    b"keyboard attached" in serial.read_bytes():
                attached = seen
            if waiting and attached is not None and \
                    seen >= attached + SETTLE_FIELDS and \
                    (client is None or client.ctl is not None):
                qmp.keys(["shift", "f12"], True)
                break_up = seen + BREAK_FIELDS
                waiting = False
            if break_up is not None and seen >= break_up:
                qmp.keys(["f12"], False)
                trigger.touch()
                break_up = None
                shift_up = seen + SHIFT_FIELDS
            if shift_up is not None and seen >= shift_up:
                qmp.keys(["shift"], False)
                shift_up = None
            if count_at and reached >= count_at[0]:
                # Read before the window ends: QEMU exits once it has.
                counts.append(client.counter())
                count_at.pop(0)
            if shot_at and reached >= shot_at[0]:
                shot = scratch / f"shot{len(shots)}.ppm"
                monitor.command(f'screendump "{shot}"')
                shots.append(shot)
                shot_at.pop(0)
            time.sleep(0.2)
    finally:
        if client is not None:
            client.close()
        if process.poll() is None:
            # The script, flock, timeout and QEMU share one process group.
            os.killpg(process.pid, signal.SIGTERM)
        process.wait()
    wall = time.monotonic() - started
    if client is not None and client.error:
        raise RuntimeError(client.error)
    if not out.exists():
        tail = serial.read_text(errors="replace")[-300:] \
            if serial.exists() else "no serial log"
        raise RuntimeError(f"QEMU ended without a result; serial log "
                           f"ends: {tail}")

    fields, blocks = [], []
    for line in out.read_text().splitlines():
        parts = line.split()
        if parts[0] == "F":
            fields.append(int(parts[2]))
        else:
            blocks.append((int(parts[1], 16), int(parts[2]), int(parts[3])))
    addresses, names = symbols(KERNEL.with_suffix(".elf"))
    share: collections.Counter = collections.Counter()
    for pc, size, runs in blocks:
        i = bisect.bisect_right(addresses, pc) - 1
        share[names[i] if i >= 0 else "?"] += size * runs
    total = sum(share.values())
    result = {
        "description": scenario.text,
        "fields": len(fields),
        "average": round(sum(fields) / len(fields)),
        "median": round(statistics.median(fields)),
        "p10": round(percentile(fields, 10)),
        "p90": round(percentile(fields, 90)),
        "worst": max(fields),
        "best": min(fields),
        "top": [{"function": name[:100], "percent": round(100 * v / total, 1)}
                for name, v in share.most_common(8)],
        "wall_seconds": round(wall),
    }
    if lines > 0:
        result["lines"] = source_lines(KERNEL.with_suffix(".elf"), blocks,
                                       lines)
    result["alive"] = check_alive(scenario, shots, counts, result)
    if result["alive"]:
        # The screens a failed scenario was judged on, for a look afterwards.
        SHOTS.mkdir(parents=True, exist_ok=True)
        for i, shot in enumerate(shots):
            shutil.copy(shot, SHOTS / f"{scenario.name}-{i}.ppm")
    return result


def check_alive(scenario: Scenario, shots: list[pathlib.Path],
                counts: list[int], result: dict) -> str:
    """Empty when the scenario did what it should, else the problem."""
    if len(shots) < 2:
        return "no screendumps"
    moved = differing_pixels(shots[0], shots[1])
    result["screen_change_pixels"] = moved
    if scenario.moving and moved < scenario.min_change:
        return f"the screen did not change ({moved} pixels)"
    if not scenario.moving and moved >= IDLE_PIXELS:
        return f"the screen changed at idle ({moved} pixels)"
    if scenario.counts:
        result["counter"] = counts
        if len(counts) < 2 or counts[1] <= counts[0]:
            return f"the BASIC program is not running (A% {counts})"
    if scenario.name == "mode2-graphics":
        count = colours(shots[1])
        result["screen_colours"] = count
        if count < 6:
            return f"only {count} colours on screen"
    return ""


def estimates(instructions: float) -> dict:
    return {name: round(instructions / (mhz * 1e6 * ipc) * 1000, 1)
            for name, mhz, ipc in BOARDS}


def report_table(results: dict, baseline: dict, margin: float) -> list[str]:
    lines = []
    head = (f"{'scenario':16} {'average':>10} {'p10':>10} {'median':>10} "
            f"{'p90':>10} {'worst':>10} {'baseline':>10} {'change':>7}")
    lines.append(head)
    for name, r in results.items():
        base = baseline.get(name)
        change = f"{(r['average'] / base - 1) * 100:+.1f}%" if base else "-"
        shown = f"{base:,}" if base else "-"
        lines.append(f"{name:16} {r['average']:>10,} {r['p10']:>10,} "
                     f"{r['median']:>10,} {r['p90']:>10,} {r['worst']:>10,} "
                     f"{shown:>10} {change:>7}")
    lines.append("")
    lines.append("Estimated time per field in ms (field budget "
                 f"{FIELD_MS:.0f}), average / worst. An estimate from an "
                 "assumed IPC, not a measurement: "
                 + ", ".join(f"{n} at IPC {i}" for n, _, i in BOARDS) + ".")
    lines.append(f"{'scenario':16} "
                 + " ".join(f"{n:>22}" for n, _, _ in BOARDS))
    for name, r in results.items():
        avg, worst = estimates(r["average"]), estimates(r["worst"])
        lines.append(f"{name:16} " + " ".join(
            f"{avg[n]:>10.1f} /{worst[n]:>9.1f}" for n, _, _ in BOARDS))
    for name, r in results.items():
        lines.append("")
        lines.append(f"{name}: top functions by share of instructions")
        for entry in r["top"][:6]:
            lines.append(f"  {entry['percent']:5.1f}%  {entry['function']}")
        if r.get("lines"):
            lines.append(f"{name}: top source lines")
            for entry in r["lines"]:
                lines.append(f"  {entry['percent']:5.1f}%  {entry['line']}")
    return lines


def stop_on_signal(signum: int, frame: object) -> None:
    raise SystemExit(128 + signum)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--scenario", action="append", default=[],
                        help="run only this scenario (repeatable)")
    parser.add_argument("--list", action="store_true",
                        help="list the scenarios and stop")
    parser.add_argument("--window", type=int, default=100,
                        help="fields measured per scenario (default 100)")
    parser.add_argument("--margin", type=float,
                        default=float(os.environ.get("PERF_MARGIN", 2)),
                        help="allowed growth of an average, percent "
                             "(default 2, or PERF_MARGIN)")
    parser.add_argument("--lines", type=int, default=0, metavar="N",
                        help="also list the N source lines that run the "
                             "most instructions in each scenario")
    parser.add_argument("--update", action="store_true",
                        help="write the results as the new baseline")
    args = parser.parse_args(argv)
    # A stopped run must stop its QEMU: SystemExit runs the cleanup.
    signal.signal(signal.SIGTERM, stop_on_signal)

    if args.list:
        for s in SCENARIOS:
            print(f"{s.name:16} {s.text}")
        return 0
    chosen = [s for s in SCENARIOS if not args.scenario
              or s.name in args.scenario]
    unknown = set(args.scenario) - {s.name for s in SCENARIOS}
    if unknown:
        print(f"error: unknown scenario {', '.join(sorted(unknown))}",
              file=sys.stderr)
        return 2
    for need in (KERNEL, PLUGIN):
        if not need.exists():
            print(f"error: {need} not found; run make qemu-perf",
                  file=sys.stderr)
            return 2

    mark = mark_address(KERNEL.with_suffix(".elf"))
    baseline = {}
    if BASELINE.exists():
        baseline = json.loads(BASELINE.read_text())["average"]
    results: dict = {}
    problems: list[str] = []
    started = time.monotonic()
    for scenario in chosen:
        with tempfile.TemporaryDirectory() as scratch:
            print(f"running {scenario.name} ...", flush=True)
            try:
                result = run_scenario(scenario, args.window, mark,
                                      pathlib.Path(scratch), args.lines)
            except Skipped as why:
                print(f"  skipped: {why}")
                continue
            except (RuntimeError, subprocess.CalledProcessError) as error:
                problems.append(f"{scenario.name}: {error}")
                continue
        results[scenario.name] = result
        if result["alive"]:
            problems.append(f"{scenario.name}: {result['alive']}")
    total = round(time.monotonic() - started)

    print()
    for line in report_table(results, baseline, args.margin):
        print(line)
    print(f"\nwall-clock time {total} s (QEMU speed is not a measure of "
          "the Pi)")

    REPORT.parent.mkdir(exist_ok=True)
    REPORT.write_text(json.dumps({
        "icount": ICOUNT, "window_fields": args.window,
        "assumed_ipc": {n: i for n, _, i in BOARDS},
        "scenarios": results}, indent=2) + "\n")

    # Each run is judged against its reference from the same build, so a
    # stale baseline cannot hide a cost.
    for name, (ref_name, allowance) in PAIR_ALLOWANCE.items():
        r, ref = results.get(name), results.get(ref_name)
        if r and ref and r["average"] > ref["average"] + allowance:
            problems.append(
                f"{name}: average {r['average']:,} is "
                f"{r['average'] - ref['average']:,} over {ref_name} "
                f"{ref['average']:,} (allowance {allowance:,})")
    if not args.update:
        for name, r in results.items():
            base = baseline.get(name)
            margin = args.margin
            if name in CONTROL_OFF_ROWS:
                margin = OFF_MARGIN
            elif name.startswith("parasite-") or name.endswith("-tube"):
                margin = max(margin, PARASITE_MARGIN)
            if base and r["average"] > base * (1 + margin / 100):
                problems.append(
                    f"{name}: average {r['average']:,} is "
                    f"{(r['average'] / base - 1) * 100:.1f}% over the "
                    f"baseline {base:,} (margin {margin:g}%)")
            elif base is None:
                problems.append(f"{name}: no baseline; run with --update")
    elif not problems:
        merged = dict(baseline)
        merged.update({n: r["average"] for n, r in results.items()})
        BASELINE.parent.mkdir(parents=True, exist_ok=True)
        BASELINE.write_text(json.dumps({
            "note": "average AArch64 instructions per field; "
                    "see docs/test-harness.md",
            "icount": ICOUNT, "window_fields": args.window,
            "average": merged}, indent=2) + "\n")
        print(f"baseline written to {BASELINE.relative_to(ROOT)}")
    for problem in problems:
        print(f"FAIL: {problem}")
    if problems:
        return 1
    print("qemu-perf: PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
