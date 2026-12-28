#!/usr/bin/env python3
"""Check the start-up problem report in QEMU.

Boots two cards with the control port on. The first has no ROMs: the report
must hold for good, the log must say the system ROM is missing, the control
port's `problems` command must list it and the remote display must show a
page of text. The second has a bad line in
acorn.ini and a disc image that is not on the card: the machine starts, the
report closes by itself, and `problems` lists the line and the disc. The
second card needs the ROMs in the asset index and is skipped without them.

Usage: tools/qa/qemu_firstrun.py [--headless]
"""

from __future__ import annotations

import argparse
import os
import pathlib
import subprocess
import sys
import tempfile
import time

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "qa"))

import fat_image  # noqa: E402
import qemu_ctl  # noqa: E402
import rfb_client  # noqa: E402
import qemu_vnc  # noqa: E402

BUILD = ROOT / "build"
CARD = BUILD / "firstrun-sd.img"
PASSWORD = qemu_ctl.PASSWORD
CONFIG = ("machine = modelb\nremote = on\nremote_password = firstrun\n"
          f"control = on\ncontrol_password = {PASSWORD}\n")
# No remote password, so the warning for it is listed too.
BAD_CONFIG = ("machine = modelb\nremote = on\ncontrol = on\n"
              f"control_password = {PASSWORD}\nbogus = 1\n"
              "drive0 = missing.ssd\n")


def light_pixels(client: rfb_client.RFBClient) -> int:
    """Light pixels in the top half of the frame, where the page's text is."""
    half = client.framebuffer[:len(client.framebuffer) // 2]
    return sum(1 for at in range(0, len(half), 4) if max(half[at:at + 3]) > 128)


def problems(port: int) -> list[list[str]]:
    """The control port's problem list, split into fields."""
    ctl = qemu_ctl.connect(port)
    try:
        qemu_ctl.expect("login", qemu_ctl.login(ctl, PASSWORD) == "ok")
        head = ctl.ask("problems")
        if head == "ok":
            return []
        qemu_ctl.expect("problems reply", head.startswith("data "), head)
        body = ctl.exact(int(head.split()[1]) + 1).decode("latin-1")
        return [line.split("\t") for line in body.splitlines()]
    finally:
        ctl.close()


def run(headless: bool, config: str, with_roms: bool, check) -> None:
    port = qemu_vnc.free_port()
    vnc_port = qemu_vnc.free_port()
    os.environ["QEMU_CTL_PORT"] = str(port)
    qemu_vnc.CARD = CARD
    qemu_vnc.SERIAL = BUILD / "firstrun-serial.log"
    with tempfile.TemporaryDirectory() as scratch:
        if with_roms:
            ini = pathlib.Path(scratch) / "acorn.ini"
            ini.write_text(config)
            subprocess.run([sys.executable, str(ROOT / "tools" / "make_sd.py"),
                            "--output", str(CARD),
                            "--file", f"{ini}=CONFIG/ACORN.INI"], check=True)
        else:
            fat_image.create_image(CARD, 64)
            volume = fat_image.FatVolume(CARD)
            try:
                volume.add_file("config/acorn.ini", config.encode())
            finally:
                volume.close()
        machine = qemu_vnc.Machine(headless, vnc_port,
                                   pathlib.Path(scratch) / "monitor")
        try:
            check(machine, port, vnc_port)
        finally:
            machine.stop()


def no_roms(machine: qemu_vnc.Machine, port: int, vnc_port: int) -> None:
    machine.wait_for("live: error: System ROM not found", timeout=600)
    machine.wait_for("live: start-up report open", timeout=120)
    machine.wait_for("control: listening", timeout=120)
    rows = problems(port)
    client = qemu_vnc.login(vnc_port, "firstrun")
    try:
        def text_page(frame: rfb_client.RFBClient) -> bool:
            return light_pixels(frame) > 1500
        qemu_vnc.wait_screen(client, "the first-run page", text_page, 60)
    finally:
        client.close()
    qemu_ctl.expect("the missing system ROM is listed",
                    any(r[0] == "error" and r[1] == "build" and
                        r[2] == "rom_system_missing" and "OS12.ROM" in r[3]
                        for r in rows), str(rows))


def bad_card(machine: qemu_vnc.Machine, port: int, vnc_port: int) -> None:
    machine.wait_for("live: warning: Setting not known: bogus = 1 "
                     "(config/acorn.ini, line 5)", timeout=600)
    machine.wait_for("live: BBC Model B running", timeout=120)
    machine.wait_for("control: listening", timeout=120)
    rows = problems(port)
    qemu_ctl.expect("the bad line is listed",
                    any(r[2] == "ini_key_unknown" and r[4] == "5"
                        for r in rows), str(rows))
    qemu_ctl.expect("the missing disc is listed",
                    any(r[2] == "disc_fail" and r[3] == "missing.ssd"
                        for r in rows), str(rows))
    for _ in range(60):
        rows = problems(port)
        if any(r[2] == "remote_no_password" for r in rows):
            break
        time.sleep(1)
    qemu_ctl.expect("the missing remote password is listed",
                    any(r[2] == "remote_no_password" for r in rows),
                    str(rows))
    machine.wait_for("live: start-up report closed", timeout=120)


def have_roms() -> bool:
    done = subprocess.run([sys.executable, str(ROOT / "tools" / "make_sd.py"),
                           "--output", str(BUILD / "firstrun-probe.img")],
                          capture_output=True, text=True)
    (BUILD / "firstrun-probe.img").unlink(missing_ok=True)
    return done.returncode == 0


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--headless", action="store_true",
                        help="run QEMU without a window")
    args = parser.parse_args(argv)
    try:
        run(args.headless, CONFIG, False, no_roms)
        if have_roms():
            run(args.headless, BAD_CONFIG, True, bad_card)
        else:
            print("skip: no ROMs in the asset index; bad-card run left out")
    except (RuntimeError, OSError, EOFError) as error:
        print(f"FAIL: {error}")
        return 1
    print("firstrun: PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
