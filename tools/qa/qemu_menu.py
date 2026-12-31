#!/usr/bin/env python3
"""Drive the run-time menu of the Pi image in QEMU with key presses.

Boots the live machine from a card holding the ROMs and a blank DFS disc in
DISCS/, then through the QEMU monitor: opens the menu with F11, puts the
disc in drive 0 from the file browser, saves a BASIC program to it, saves
the settings, mounts a small MMB from the browser and saves a program to it
through MMFS, and switches to the Master 128. The serial log shows each
step; afterwards the card must hold the saved file in the disc image and
the settings in config/acorn.ini. A picture of the open menu goes to
build/qemu-menu.ppm. The frame rate counter is switched on first; the top
right of the screen must be empty before and show the reading after.

Usage: tools/qa/qemu_menu.py [--headless]
"""

from __future__ import annotations

import argparse
import os
import re
import pathlib
import sys
import tempfile
import time

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "qa"))
sys.path.insert(0, str(ROOT / "tools"))

import fat_image  # noqa: E402
import make_mmb  # noqa: E402
import qemu_common  # noqa: E402

BUILD = ROOT / "build"
CARD = BUILD / "menu-sd.img"
SERIAL = BUILD / "menu-serial.log"
# The least idle share the best statistics line must show.
IDLE_FLOOR = 10
# The idle share, percent, each worker core must reach at the idle prompt
# with nothing installed on it.
CORE_IDLE_FLOOR = 95
# The worst field start delay, in ms, a quiet statistics line (no resyncs)
# may show: sleeping between fields must not make a field start late. Lines
# with resyncs are QEMU running slower than real time and say nothing here,
# nor do lines whose busiest field passed LATE_BUSY_MS: at a BASIC prompt a
# field that slow is the host stalling QEMU, and the next field starts late
# by the stall. A line where core 0 slept under LATE_IDLE_MIN percent has
# QEMU at the edge of real time: a field over 20 ms leaves the loop behind, it
# does not sleep until it has caught up, and a backlog under five fields
# (100 ms) is not a resync, so a line can show 99 ms late with none counted.
# That happens when the host is loaded (other builds and emulators on the
# machine); the line is skipped only if the host was busy when the run began
# (1-minute load at least HOST_BUSY_LOAD of its cores), and counted otherwise.
LATE_CEILING_MS = 10.0
LATE_BUSY_MS = 50.0
LATE_IDLE_MIN = 10
HOST_BUSY_LOAD = 0.5
# Rows down the Joysticks page to Key ghosting, after the pad key list;
# test/frontend/menu_test.c checks the row stays there.
JOY_GHOST_ROW = 17
PICTURE = BUILD / "qemu-menu.ppm"
BOX_PICTURE = BUILD / "qemu-menu-box.ppm"
ROM_PICTURE = BUILD / "qemu-menu-roms.ppm"
JOY_PICTURE = BUILD / "qemu-menu-joysticks.ppm"
SLOT_PICTURE = BUILD / "qemu-menu-slots.ppm"
LIST_PICTURE = BUILD / "qemu-menu-insert.ppm"
RAM_PICTURE = BUILD / "qemu-menu-ram.ppm"
OVERLAY_PICTURE = BUILD / "qemu-menu-keys.ppm"
ESC_BEFORE = BUILD / "qemu-esc-before.ppm"
ESC_AFTER = BUILD / "qemu-esc-after.ppm"
MMB_SHOT = BUILD / "qemu-menu-mmb.ppm"
FAIL_PICTURE = BUILD / "qemu-menu-fail.ppm"
BAR_BEFORE = BUILD / "qemu-bar-off.ppm"
BAR_AFTER = BUILD / "qemu-bar-on.ppm"
FPS_BEFORE = BUILD / "qemu-fps-off.ppm"
FPS_AFTER = BUILD / "qemu-fps-on.ppm"
DISC = "DISCS/BLANK.SSD"

# Rows of the main menu, counted from Resume, so a path is a number of Down
# presses and then Enter. "drives" is the Storage row; Disc drives is its first.
MAIN = {"keyboard": 1, "machine": 2, "drives": 3, "roms": 4, "upgrades": 5,
        "expansions": 6, "reset": 7, "speed": 8, "display": 9, "joysticks": 10,
        "settings": 11}
MMB = "TEST.MMB"

# The Model B ROM set with MMFS in slot 13, below DFS, so that DFS stays the
# boot filing system and *MMFS selects the card. QEMU's board is a Pi 3B at
# 700 MHz, which would hold back the status bar, so the card acts as a Pi 4.
CONFIG = """host = pi4\nstatusbar = off\n[modelb]
system_rom = OS12.ROM
font_rom = SAA5050.ROM
slot15 = BASIC2.ROM
slot14 = DNFS.ROM
slot13 = MMFS.ROM
"""


def blank_dfs(title: bytes = b"BLANK") -> bytes:
    """An empty 80-track single-sided DFS disc."""
    disc = bytearray(80 * 2560)
    disc[0:8] = title.ljust(8)[:8]
    disc[256:260] = title.ljust(12)[8:12]
    disc[256 + 6] = 800 >> 8
    disc[256 + 7] = 800 & 0xFF
    return bytes(disc)


def make_rom(title: bytes = b"QA Test ROM") -> bytes:
    """A 16 KB sideways ROM with a valid header, for the ROM lists."""
    rom = bytearray(16384)
    rom[0:3] = b"\x4c\x00\x80"
    rom[6] = 0x82
    rom[9:9 + len(title)] = title
    at = 9 + len(title) + 1
    rom[at:at + 4] = b"1.00"
    rom[7] = at + 4
    rom[at + 5:at + 10] = b"(C)QA"
    return bytes(rom)


class Machine(qemu_common.Machine):
    def __init__(self, headless: bool, monitor: pathlib.Path):
        super().__init__(CARD, SERIAL, headless, monitor)


def make_card(scratch: pathlib.Path) -> tuple[bool, bool]:
    """Build the card. Returns whether it holds the Master ROM and MMFS."""
    blank = scratch / "blank.ssd"
    blank.write_bytes(blank_dfs())
    mmb = scratch / MMB
    mmb.write_bytes(make_mmb.build_mmb([
        ("MMBDISC0", make_mmb.dfs_disc("MMBDISC0")),
        ("MMBDISC1", make_mmb.dfs_disc("MMBDISC1"))]))
    rom = scratch / "QAROM.ROM"
    rom.write_bytes(make_rom())
    elk = scratch / "QAELK.ROM"
    elk.write_bytes(make_rom(b"QA Electron ROM"))
    unknown = scratch / "QAUNK.ROM"
    unknown.write_bytes(make_rom(b"QA Unknown ROM"))
    qemu_common.make_card(
        CARD, scratch, config=CONFIG, config_name="config/acorn.ini",
        files=((blank, DISC), (mmb, MMB),
               (rom, "roms/BBC Shared/QAROM.ROM"),
               (elk, "roms/Electron/QAELK.ROM"),
               (unknown, "roms/misc/QAUNK.ROM")))
    volume = fat_image.FatVolume(CARD)
    try:
        return (volume.find("MOS320.ROM") is not None,
                volume.find("MMFS.ROM") is not None)
    finally:
        volume.close()


def corner_pixels(path: pathlib.Path) -> int:
    """Bright pixels (white or red) in the top right corner of the picture
    in a P6 dump, where the Model B start-up screen is black. The picture
    is 640 x 512 at the largest whole scale, centred."""
    data = path.read_bytes()
    fields = data.split(None, 4)
    width, height = int(fields[1]), int(fields[2])
    pixels = data[len(data) - width * height * 3:]
    scale = max(1, min(width // 640, height // 512))
    right = (width + 640 * scale) // 2
    top = (height - 512 * scale) // 2
    count = 0
    for y in range(top, top + 40 * scale):
        for x in range(right - 160 * scale, right):
            r, g, b = pixels[(y * width + x) * 3:(y * width + x) * 3 + 3]
            if r > 200 and (g > 200 or g < 60) and (b > 200 or b < 60):
                count += 1
    return count


def margin_pixels(path: pathlib.Path) -> int:
    """Bright pixels in the top right 80 x 40 of the screen, outside the
    picture on a 1280 x 720 screen, where the counter is drawn."""
    data = path.read_bytes()
    fields = data.split(None, 4)
    width, height = int(fields[1]), int(fields[2])
    pixels = data[len(data) - width * height * 3:]
    count = 0
    for y in range(0, 40):
        for x in range(width - 80, width):
            if max(pixels[(y * width + x) * 3:(y * width + x) * 3 + 3]) > 160:
                count += 1
    return count


def check_log_column(machine: Machine, before: int, what: str) -> int:
    """Screen dump and check that the log column is drawn and has not
    collapsed since the first count. Returns the new count."""
    picture = BUILD / "qemu-menu-log.ppm"
    # The first count has nothing to compare with: on a loaded host the column
    # can still be undrawn a few seconds after the keyboard is found.
    for _ in range(10 if before == 0 else 1):
        machine.command(f'screendump "{picture}"')
        time.sleep(1)
        found = qemu_common.log_column_pixels(picture.read_bytes())
        if found > 0:
            break
        time.sleep(2)
    if not qemu_common.log_column_intact(before, found):
        raise RuntimeError(f"the log column is not intact {what}: "
                           f"{found} px, {before} px at the start")
    print(f"ok: log column drawn {what} ({found} px)")
    return found


def title_bar_pixels(path: pathlib.Path) -> int:
    """Light pixels in the band where the overlay's title bar sits, 640
    pixels wide and centred, 56 rows down on a 720 line screen. The BASIC
    prompt leaves that band black."""
    data = path.read_bytes()
    fields = data.split(None, 4)
    width, height = int(fields[1]), int(fields[2])
    pixels = data[len(data) - width * height * 3:]
    left = (width - 640) // 2
    top = (height - 720) // 2 + 56
    count = 0
    for y in range(top, top + 18):
        for x in range(left, left + 640):
            at = (y * width + x) * 3
            if min(pixels[at:at + 3]) > 200:
                count += 1
    return count


def close_menu(machine: Machine, discard: bool = False) -> None:
    """Close the menu from any page with F11. With a change waiting for a
    reset the close asks first; F11 on the question keeps the change and
    discard drops it."""
    machine.key("f11")
    try:
        machine.wait_for("menu: close", timeout=3)
    except RuntimeError:
        if discard:
            machine.key("down")
            machine.key("ret")
        else:
            machine.key("f11")
        machine.wait_for("menu: close")


def open_page(machine: Machine, page: str) -> None:
    """From the top of the main menu, open one of its pages."""
    machine.key("down", MAIN[page])
    machine.key("ret")
    if page == "drives":
        machine.key("ret")  # Storage opens with Disc drives first
    if page == "roms":
        # The card is scanned on the way in, and keys sent meanwhile are
        # dropped.
        machine.wait_for("menu: card scanned:")


def check_rom_list(machine: Machine) -> None:
    """The Model B's list holds the shared QA ROM, not the Electron's or the
    one in no known folder, which is counted as unknown."""
    log = SERIAL.read_bytes().decode("latin-1")
    line = log[log.rindex("menu: rom list for Model B:"):].splitlines()[0]
    if "[QAROM.ROM]" not in line:
        raise RuntimeError(f"the shared ROM is not offered: {line}")
    if "QAELK" in line or "QAUNK" in line:
        raise RuntimeError(f"a ROM for another machine is offered: {line}")
    if ", 0 unknown" in line:
        raise RuntimeError(f"the unknown ROM is not counted: {line}")
    print(f"ok: {line[6:]}")
    time.sleep(1)
    machine.command(f'screendump "{LIST_PICTURE}"')


def insert_test_rom(machine: Machine) -> None:
    """Insert the card's QA ROM into slot 4 by choosing the ROM first, then
    come back to the main menu so the settings can be saved with it."""
    open_page(machine, "roms")
    machine.key("down", 2)  # Sideways ROMs/RAM
    machine.key("ret")
    machine.key("ret")      # Insert a ROM
    machine.wait_for("menu: rom list for Model B:")
    check_rom_list(machine)
    machine.key("q")
    machine.key("ret")
    machine.key("down", 11)  # slots are listed 15 down to 0
    machine.key("ret")
    time.sleep(1)
    machine.command(f'screendump "{SLOT_PICTURE}"')
    machine.key("backspace", 2)
    machine.key("down", MAIN["settings"] - MAIN["roms"])


def switch_on_fps(machine: Machine) -> None:
    """Turn the frame rate counter on from the menu and look for it."""
    machine.command(f'screendump "{FPS_BEFORE}"')
    time.sleep(1)
    if corner_pixels(FPS_BEFORE) > 4 or margin_pixels(FPS_BEFORE) > 4:
        raise RuntimeError("the top right is not empty before the counter")
    machine.key("f11")
    machine.wait_for("menu: open")
    open_page(machine, "display")
    machine.key("ret")
    machine.wait_for("live: frame rate counter on")
    close_menu(machine)
    # The first reading comes a second after the machine runs again.
    time.sleep(3)
    machine.command(f'screendump "{FPS_AFTER}"')
    time.sleep(1)
    found = margin_pixels(FPS_AFTER)
    if found < 30:
        raise RuntimeError(f"no frame rate counter top right ({found} px)")
    if corner_pixels(FPS_AFTER) > 4:
        raise RuntimeError("the frame rate counter is over the picture")
    print(f"ok: frame rate counter in the top right margin ({found} px)")


def change_notices(machine: Machine) -> None:
    """The Notices page opens from the Display page and a row cycles."""
    machine.key("f11")
    machine.wait_for("menu: open")
    open_page(machine, "display")
    machine.key("down", 7)
    machine.key("ret")
    machine.key("ret")
    machine.wait_for("live: notice levels changed")
    close_menu(machine)
    print("ok: a notice level changed from the menu")


def check_joysticks(machine: Machine) -> None:
    """The Joysticks page steps a source on Enter and applies it at once."""
    machine.key("f11")
    machine.wait_for("menu: open")
    open_page(machine, "joysticks")
    machine.seen = len(SERIAL.read_bytes().decode("latin-1"))
    machine.key("ret")  # Joystick 1: auto to off
    machine.wait_for("live: joystick settings changed")
    time.sleep(1)
    machine.command(f'screendump "{JOY_PICTURE}"')
    machine.key("ret", 5)  # round the six sources to auto again
    machine.key("down", JOY_GHOST_ROW)
    machine.key("ret")
    machine.wait_for("live: key ghosting on")
    machine.key("ret")
    machine.wait_for("live: key ghosting off")
    close_menu(machine)
    print("ok: the Joysticks page opened, a source changed and key ghosting "
          "switched")


def check_keyboard_overlay(machine: Machine) -> None:
    """The main menu shows the overlay and any key closes it; Scroll Lock
    shows it too."""
    machine.key("f11")
    machine.wait_for("menu: open")
    machine.key("down", MAIN["keyboard"])
    machine.key("ret")
    machine.wait_for("live: keyboard overlay open")
    machine.key("spc")
    machine.wait_for("live: keyboard overlay closed")
    machine.key("scroll_lock")
    machine.wait_for("live: keyboard overlay open")
    time.sleep(1)
    machine.command(f'screendump "{OVERLAY_PICTURE}"')
    time.sleep(1)
    lit = title_bar_pixels(OVERLAY_PICTURE)
    if lit < 8000:
        raise RuntimeError(f"the keyboard overlay is not on the screen "
                           f"({lit} title bar pixels)")
    machine.key("spc")
    machine.wait_for("live: keyboard overlay closed")
    print("ok: Scroll Lock shows the keyboard and a key closes it")
    machine.key("alt-k")
    machine.wait_for("live: keyboard overlay open")
    machine.key("alt-k")
    machine.wait_for("live: keyboard overlay closed")
    print("ok: Alt+K shows and hides the keyboard")


def lit_pixels(path: pathlib.Path, rows: tuple, columns: tuple = None) -> int:
    """Light pixels of a P6 dump in the rows from rows[0] up to rows[1]
    (negative counts from the bottom, 0 as the end is the bottom) and, if
    given, a span of columns as fractions of the width."""
    data = path.read_bytes()
    fields = data.split(None, 4)
    width, height = int(fields[1]), int(fields[2])
    pixels = data[len(data) - width * height * 3:]
    x0, x1 = 0, width
    if columns is not None:
        x0, x1 = int(width * columns[0]), int(width * columns[1])
    count = 0
    y0, y1 = rows[0] % height, rows[1] % height or height
    for y in range(y0, y1):
        row = pixels[(y * width + x0) * 3:(y * width + x1) * 3]
        count += sum(1 for at in range(0, len(row), 3)
                     if max(row[at:at + 3]) > 128)
    return count


# The status bar is a cell and four rows high, doubled on a wide screen; the
# BASIC prompt does not reach it. Its lamps are one row in the middle, each
# half holding some, and its ends are empty. The picture is everything above.
BAR_ROWS = (-48, 0)
PICTURE_ROWS = (0, -48)
BAR_LEFT = (0.25, 0.5)
BAR_RIGHT = (0.5, 0.75)
BAR_ENDS = ((0.0, 0.1), (0.9, 1.0))
# The Display page's Status bar row, counted down from the first row.
DISPLAY_STATUS_ROW = 9


def bar_ends(path: pathlib.Path) -> int:
    """Light pixels in the two halves of the bar's row of lamps."""
    return (lit_pixels(path, BAR_ROWS, BAR_LEFT) +
            lit_pixels(path, BAR_ROWS, BAR_RIGHT))


def snap(machine: Machine, path: pathlib.Path) -> None:
    machine.command(f'screendump "{path}"')
    time.sleep(1)


def cycle_status_bar(machine: Machine, expect: str) -> None:
    machine.key("f11")
    machine.wait_for("menu: open")
    time.sleep(1)  # keys sent while the menu is busy are dropped
    open_page(machine, "display")
    machine.key("down", DISPLAY_STATUS_ROW)
    machine.key("ret")
    machine.wait_for(f"live: status bar {expect}")
    close_menu(machine)


def check_status_bar(machine: Machine) -> None:
    """The Display page steps the status bar through On, On activity and
    Off. On shows the row centred, with empty ends, and keeps the picture;
    an idle machine hides the activity bar; Off clears it."""
    snap(machine, BAR_BEFORE)
    if bar_ends(BAR_BEFORE) > 0:
        raise RuntimeError("the bottom rows are not empty before the bar")
    picture = lit_pixels(BAR_BEFORE, PICTURE_ROWS)
    if picture == 0:
        raise RuntimeError("no picture to compare the bar against")
    cycle_status_bar(machine, "on")
    time.sleep(3)
    snap(machine, BAR_AFTER)
    left = lit_pixels(BAR_AFTER, BAR_ROWS, BAR_LEFT)
    right = lit_pixels(BAR_AFTER, BAR_ROWS, BAR_RIGHT)
    if left < 50 or right < 50:
        raise RuntimeError(f"the status bar is not drawn along the bottom "
                           f"(left {left} px, right {right} px)")
    ends = sum(lit_pixels(BAR_AFTER, BAR_ROWS, end) for end in BAR_ENDS)
    if ends > 0:
        raise RuntimeError(f"the status bar is not centred ({ends} px at "
                           f"its ends)")
    kept = lit_pixels(BAR_AFTER, PICTURE_ROWS)
    if kept < picture * 8 // 10:
        raise RuntimeError(f"the bar hid the picture ({kept} of {picture} px)")
    print(f"ok: status bar at the bottom (left {left} px, right {right} px)")

    cycle_status_bar(machine, "on activity")
    time.sleep(6)
    snap(machine, BAR_AFTER)
    if bar_ends(BAR_AFTER) > 0:
        raise RuntimeError("the activity bar stays up on an idle machine")
    print("ok: the activity bar hides when idle")

    cycle_status_bar(machine, "off")
    time.sleep(2)
    snap(machine, BAR_AFTER)
    if bar_ends(BAR_AFTER) > 0:
        raise RuntimeError("the status bar stays up when off")
    print("ok: status bar off")


def check_escape(machine: Machine, have_master: bool) -> None:
    """Escape goes back one level and closes only from the main page; the
    key that closes the menu does not reach the machine; a change waiting
    for a reset makes the close ask."""
    machine.key("f11")
    machine.wait_for("menu: open")
    open_page(machine, "display")
    machine.key("esc")
    time.sleep(1.5)
    if "menu: close" in SERIAL.read_bytes().decode("latin-1")[machine.seen:]:
        raise RuntimeError("Escape on a page closed the whole menu")
    close_menu(machine)
    print("ok: Escape on a page goes back, it does not close the menu")

    if have_master:
        machine.key("f11")
        machine.wait_for("menu: open")
        open_page(machine, "machine")
        machine.key("down", 2)
        machine.key("ret")
        machine.key("esc")
        machine.key("esc")  # main page: the close asks
        time.sleep(1.5)
        if "menu: close" in SERIAL.read_bytes().decode("latin-1")[machine.seen:]:
            raise RuntimeError("closing dropped a waiting machine change")
        machine.key("down")  # the cursor starts on Keep; Discard is next
        machine.key("ret")
        machine.wait_for("menu: close")
        print("ok: a waiting machine change makes the close ask first")

    machine.type("10 GOTO 10\n")
    machine.type("RUN\n")
    time.sleep(2)
    snap(machine, ESC_BEFORE)
    machine.key("f11")
    machine.wait_for("menu: open")
    machine.key("esc")
    machine.wait_for("menu: close")
    time.sleep(2)
    snap(machine, ESC_AFTER)
    before = lit_pixels(ESC_BEFORE, PICTURE_ROWS)
    after = lit_pixels(ESC_AFTER, PICTURE_ROWS)
    machine.key("esc")  # ends the program
    time.sleep(1)
    if after > before + 100:
        raise RuntimeError(f"Escape that closed the menu reached the "
                           f"machine ({before} -> {after} px)")
    print("ok: the key that closes the menu does not reach the machine")


def count_breaks() -> int:
    return SERIAL.read_bytes().decode("latin-1").count("live: BREAK")


def check_menu_keys(machine: Machine) -> None:
    """The menu opens and closes with Alt+M and with a held BREAK, neither
    of which resets the machine, and a short F12 resets it."""
    breaks = count_breaks()
    machine.key("alt-m")
    machine.wait_for("menu: open")
    machine.key("alt-m")
    machine.wait_for("menu: close")
    # Held past two seconds, however slowly the emulation keeps its clock.
    machine.hold("f12", 6000)
    machine.wait_for("menu: open")
    machine.hold("f12", 6000)
    machine.wait_for("menu: close")
    machine.hold("pause", 6000)
    machine.wait_for("menu: open")
    machine.key("f11")
    machine.wait_for("menu: close")
    if count_breaks() != breaks:
        raise RuntimeError("the menu keys reset the machine")
    print("ok: Alt+M and held BREAK open and close the menu, no reset")
    machine.hold("f12", 150)
    machine.wait_for("live: BREAK")
    print("ok: a short F12 resets the machine")


def mount_mmb(machine: Machine) -> None:
    """Pick TEST.MMB in the browser, apply, and save a program through
    MMFS on the Model B."""
    machine.key("f11")
    machine.wait_for("menu: open")
    # The MMC card is the second row on Storage and its Attach row comes
    # first on its page; the browser opens in DISCS, so go up to the root.
    open_page(machine, "drives")
    machine.key("backspace")  # back to Storage
    machine.key("down")
    machine.key("ret")  # the MMC card page
    machine.key("ret")  # Attach MMB container: the browser, in DISCS
    machine.key("ret")  # ".." up to the root
    machine.key("t")
    machine.key("ret")
    machine.key("backspace")
    machine.key("backspace")  # out of the MMC card page, then out of Storage
    machine.key("down", MAIN["reset"] - MAIN["drives"])
    machine.key("ret")
    machine.key("ret")
    machine.wait_for(f"live: {MMB} on the MMC card")
    machine.wait_for("menu: apply, BBC Model B running")
    machine.wait_for("menu: close")
    # The apply restarts the machine; a loaded host can take a minute to
    # reach the banner, so wait for text before typing.
    for _ in range(60):
        time.sleep(5)
        snap(machine, MMB_SHOT)
        if lit_pixels(MMB_SHOT, PICTURE_ROWS, (0.1, 0.9)) > 100:
            break
    time.sleep(5)
    machine.type('OSCLI"MMFS"\n')
    time.sleep(10)
    machine.type('OSCLI"DIN 0"\n')
    time.sleep(8)
    machine.type('SAVE "Y"\n')
    machine.wait_for(f"live: {MMB} saved", timeout=240)


def drive(machine: Machine, have_master: bool, have_mmfs: bool) -> None:
    machine.wait_for("live: BBC Model B running", timeout=600)
    machine.connect(timeout=30)
    machine.wait_for("live: keyboard attached")
    time.sleep(3)
    log_first = check_log_column(machine, 0, "at start-up")
    switch_on_fps(machine)
    change_notices(machine)
    check_joysticks(machine)
    check_keyboard_overlay(machine)
    check_status_bar(machine)
    check_menu_keys(machine)
    check_escape(machine, have_master)
    check_log_column(machine, log_first, "after the menu has opened and closed")

    machine.key("f11")
    machine.wait_for("menu: open")
    time.sleep(1)
    machine.command(f'screendump "{PICTURE}"')
    # The ROM list: the card is scanned for ROM images on the way in.
    machine.seen = len(SERIAL.read_bytes().decode("latin-1"))
    open_page(machine, "roms")
    machine.wait_for("menu: ready", 60)  # keys are dropped during the scan
    machine.key("ret")
    machine.wait_for("menu: rom list for Model B:")
    time.sleep(1)
    machine.command(f'screendump "{ROM_PICTURE}"')
    machine.key("backspace")
    machine.key("down", 3)  # Main RAM
    machine.key("ret")
    time.sleep(1)
    machine.command(f'screendump "{RAM_PICTURE}"')
    close_menu(machine)
    machine.key("f11")
    machine.wait_for("menu: open")
    # Drive 0's Attach row, then the DISCS folder, past "..", to the disc.
    open_page(machine, "drives")
    machine.key("ret")
    machine.key("d")
    machine.key("ret")
    machine.key("down")
    machine.key("ret")
    machine.wait_for(f"live: {DISC} in drive 0")
    close_menu(machine)

    machine.type('SAVE "X"\n')
    machine.wait_for(f"live: {DISC} saved", timeout=60)

    machine.key("f11")
    machine.wait_for("menu: open")
    insert_test_rom(machine)
    machine.key("ret")  # the Settings page
    machine.key("ret")  # Save settings
    machine.wait_for("menu: Saved to config/acorn.ini")
    time.sleep(1)
    machine.command(f'screendump "{BOX_PICTURE}"')
    machine.key("ret")  # dismisses the message box

    if have_mmfs:
        # The test ROM is saved; it has no service entry and would stop the
        # machine at the apply that follows, so the waiting slot is dropped.
        close_menu(machine, discard=True)
        mount_mmb(machine)
        machine.key("f11")
        machine.wait_for("menu: open")
    else:
        print("note: no MMFS.ROM on the card; MMB not tried")
    if not have_master:
        print("note: no MOS320.ROM on the card; Master switch not tried")
        return
    # Machine page: Master 128 is the third radio; Reset follows Machine by
    # four rows once back on the main page, as the Master has no upgrades row.
    open_page(machine, "machine")
    machine.key("down", 2)
    machine.key("ret")
    machine.key("backspace")
    # The Master has no Internal upgrades row, so Reset is one row closer.
    machine.key("down", MAIN["reset"] - MAIN["machine"] - 1)
    machine.key("ret")
    machine.key("ret")
    machine.wait_for(f"live: {DISC} in drive 0")
    machine.wait_for("menu: apply, BBC Master 128 running")
    machine.wait_for("menu: close")


def check_card(have_mmfs: bool) -> list[str]:
    problems = []
    volume = fat_image.FatVolume(CARD)
    try:
        disc = volume.read_file(DISC)
        mmb = volume.read_file(MMB)
        config = volume.read_file("CONFIG/ACORN.INI").decode("ascii")
    except FileNotFoundError as error:
        return [f"missing from the card: {error}"]
    finally:
        volume.close()
    if disc[256 + 5] != 8 or disc[8:15] != b"X      ":
        problems.append(f"{DISC} does not list the saved file X")
    if have_mmfs:
        start = make_mmb.HEADER_SIZE
        if mmb[start + 256 + 5] != 8 or mmb[start + 8:start + 15] != b"Y      ":
            problems.append(f"{MMB} disc 0 does not list the saved file Y")
        if len(mmb) != make_mmb.HEADER_SIZE + 2 * make_mmb.DISC_SIZE:
            problems.append(f"{MMB} changed size")
    for line in ("machine = modelb", "fps = on", f"drive0 = {DISC}",
                 "slot4 = roms/BBC Shared/QAROM.ROM"):
        if line not in config.splitlines():
            problems.append(f"config/acorn.ini lacks '{line}'")
    return problems


def host_busy() -> bool:
    """Whether other work already had half the host's cores busy."""
    return os.getloadavg()[0] >= HOST_BUSY_LOAD * (os.cpu_count() or 1)


def quiet_late(log: str, skip_saturated: bool = True) -> list[float]:
    """The worst start delay of each statistics line that QEMU ran in time.
    Saturated lines (core 0 under LATE_IDLE_MIN percent idle) are left out
    when skip_saturated is set."""
    floor = LATE_IDLE_MIN if skip_saturated else 0
    return [float(late) for busy, late, idle in re.findall(
        r"busiest (\d+\.\d+) ms, started up to (\d+\.\d+) ms late, "
        r"0 resyncs.*?, idle (\d+)%", log)
        if float(busy) < LATE_BUSY_MS and int(idle) >= floor]


def check_idle(loaded: bool = False) -> list[str]:
    """The 5-second line reports how much of the time core 0 slept. QEMU runs
    slower than a Pi, so the share is far below a real board's; it must
    still be there and above zero, or the sleep never happens."""
    log = SERIAL.read_text(errors="replace") if SERIAL.exists() else ""
    shares = [int(n) for n in re.findall(r"fields in .*?, idle (\d+)%", log)]
    if not shares:
        return ["the serial log has no 'idle N%' statistics line"]
    if max(shares) < IDLE_FLOOR:
        return [f"core 0 slept at most {max(shares)}% of the time "
                f"(floor {IDLE_FLOOR}%)"]
    late = quiet_late(log, loaded)
    if loaded:
        print(f"menu: host was busy at the start, "
              f"{len(quiet_late(log, False)) - len(late)} saturated "
              f"lines left out")
    print(f"menu: core 0 idle up to {max(shares)}%, "
          f"worst field start {max(late, default=0.0):.2f} ms late")
    if late and max(late) >= LATE_CEILING_MS:
        return [f"a field started {max(late):.2f} ms late "
                f"(ceiling {LATE_CEILING_MS} ms)"]
    return check_core_idle(log)


def check_display(log: str) -> list[str]:
    """The loop draws into two pages and swaps them. QEMU has no vertical
    sync, so it cannot show that a swap lands in blanking or that nothing
    tears: it shows that the second page was given, that fields were
    swapped, and that no field was reported dropped for a sync (the loop
    is paced by its timer there)."""
    if "live: display has two pages" not in log:
        return ["the display did not get two pages"]
    swaps = [int(n) for n in re.findall(
        r"display (\d+) swaps, \d+ shown twice, \d+ dropped", log)]
    if not swaps or max(swaps) == 0:
        return ["the statistics lines report no page swaps"]
    print(f"menu: {max(swaps)} page swaps")
    return []


def check_core_idle(log: str) -> list[str]:
    """Cores 1 to 3 have no worker at the idle prompt: each must sleep nearly
    all the time in some window, and be woken by nothing in its quietest."""
    rows = re.findall(
        r"cores idle (\d+)/(\d+)/(\d+)%, wakes (\d+)/(\d+)/(\d+)", log)
    if not rows:
        return ["the serial log has no 'cores idle' statistics line"]
    problems = []
    for core in range(3):
        best = max(int(r[core]) for r in rows)
        wakes = min(int(r[3 + core]) for r in rows)
        print(f"menu: core {core + 1} idle up to {best}%, "
              f"fewest wakes in a window {wakes}")
        if best < CORE_IDLE_FLOOR:
            problems.append(f"core {core + 1} slept at most {best}% "
                            f"(floor {CORE_IDLE_FLOOR}%)")
        elif wakes != 0:
            problems.append(f"core {core + 1} woke {wakes} times in its "
                            f"quietest window")
    return problems


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--headless", action="store_true",
                        help="run QEMU without a window")
    args = parser.parse_args(argv)

    loaded = host_busy()
    with tempfile.TemporaryDirectory() as scratch:
        have_master, have_mmfs = make_card(pathlib.Path(scratch))
        machine = Machine(args.headless, pathlib.Path(scratch) / "monitor")
        try:
            drive(machine, have_master, have_mmfs)
        except RuntimeError as error:
            print(f"FAIL: {error}")
            if machine.monitor is not None:
                machine.command(f'screendump "{FAIL_PICTURE}"')
                time.sleep(1)
                print(f"the screen at the failure is in {FAIL_PICTURE}")
            return 1
        finally:
            machine.stop()
    log = SERIAL.read_text(errors="replace") if SERIAL.exists() else ""
    problems = (check_card(have_mmfs) + check_idle(loaded) +
                check_display(log))
    for problem in problems:
        print(f"FAIL: {problem}")
    if problems:
        return 1
    print("menu: PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
