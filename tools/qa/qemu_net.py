#!/usr/bin/env python3
"""Check the network watchdog and the wait for the network at boot in QEMU.

QEMU's user network answers DHCP at once, so the test takes the link down
with the monitor's set_link while the guest boots. Frames are dropped in
both directions while it is down, so the guest sees a link and gets no
address, the same as a switch that is not forwarding yet.

  1. net_wait on, 15 s, link down at start: the boot screen waits, gives up
     with the notice and starts the machine; when the link returns the
     address arrives, the up notice is logged and a VNC viewer connects.
  2. net_wait on, 40 s, link back after 6 s: the wait ends with the network
     up, before the machine starts, with no timeout notice.
  3. net_wait off, link up: no wait and the network comes up.

The restarts are logged whether or not the Circle tree carries
tools/circle-patches/net-watch.patch; with it they also cut the wait.

Usage: tools/qa/qemu_net.py [--headless] [--only N]
"""

from __future__ import annotations

import argparse
import pathlib
import socket
import subprocess
import sys
import tempfile
import time

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "qa"))

import qemu_vnc  # noqa: E402
import rfb_client  # noqa: E402

BUILD = ROOT / "build"
PASSWORD = "acorn"

# Logged once the wait is over, just before the machine's loop starts.
RUNNING = "live: QEMU has no HDMI sound"
WAITING = "net: waiting for the network before starting"
STARTING = "net: network up, starting"
TIMED_OUT = "net: Network not up after 15 s, starting anyway"
UP_LINE = "net: network up: "
UP_NOTICE = "net: Network up: "


def make_card(scratch: pathlib.Path, wait: bool, timeout: int) -> None:
    config = scratch / "acorn.ini"
    text = ("machine = modelb\nremote = on\nstatusbar = off\n"
            f"remote_password = {PASSWORD}\n")
    if wait:
        text += f"net_wait = on\nnet_wait_timeout = {timeout}\n"
    config.write_text(text)
    subprocess.run([sys.executable, str(ROOT / "tools" / "make_sd.py"),
                    "--output", str(qemu_vnc.CARD),
                    "--file", f"{config}=CONFIG/ACORN.INI"], check=True)


def set_link(monitor: pathlib.Path, up: bool) -> None:
    deadline = time.monotonic() + 1500
    while not monitor.exists():
        if time.monotonic() > deadline:
            raise RuntimeError("QEMU monitor never appeared")
        time.sleep(0.05)
    with socket.socket(socket.AF_UNIX) as sock:
        sock.settimeout(5)
        sock.connect(str(monitor))
        sock.sendall(f"set_link net0 {'on' if up else 'off'}\n".encode())
        time.sleep(0.5)
    print(f"link {'up' if up else 'down'}")


def log_text() -> str:
    return qemu_vnc.SERIAL.read_bytes().decode("latin-1") \
        if qemu_vnc.SERIAL.exists() else ""


def order(first: str, second: str) -> None:
    log = log_text()
    a, b = log.find(first), log.find(second)
    if a < 0 or b < 0 or a > b:
        raise RuntimeError(f"expected '{first}' before '{second}'")
    print(f"ok: '{first}' comes before '{second}'")


def absent(text: str) -> None:
    if text in log_text():
        raise RuntimeError(f"unexpected in the log: {text}")
    print(f"ok: no '{text}'")


def connect(port: int) -> None:
    client = qemu_vnc.login(port, PASSWORD)
    client.close()
    print("ok: a viewer logged in")


def case_timeout(machine: qemu_vnc.Machine, port: int,
                 monitor: pathlib.Path) -> None:
    set_link(monitor, False)
    machine.wait_for(WAITING, timeout=900)
    machine.wait_for(TIMED_OUT, timeout=120)
    machine.wait_for(RUNNING, timeout=120)
    absent(UP_LINE)
    set_link(monitor, True)
    machine.wait_for(UP_LINE, timeout=240)
    machine.wait_for(UP_NOTICE, timeout=30)
    order("net: restarting DHCP", UP_LINE)
    connect(port)


def case_in_time(machine: qemu_vnc.Machine, port: int,
                 monitor: pathlib.Path) -> None:
    set_link(monitor, False)
    machine.wait_for(WAITING, timeout=900)
    time.sleep(6)
    set_link(monitor, True)
    machine.wait_for(STARTING, timeout=120)
    machine.wait_for(RUNNING, timeout=120)
    absent("starting anyway")
    order(STARTING, RUNNING)
    connect(port)


def case_no_wait(machine: qemu_vnc.Machine, port: int,
                 monitor: pathlib.Path) -> None:
    machine.wait_for(UP_LINE, timeout=900)
    if RUNNING not in log_text():
        raise RuntimeError("the machine did not start")
    absent(WAITING)
    connect(port)


CASES = (
    ("wait times out, then the link returns", True, 15, case_timeout),
    ("link returns inside the wait", True, 40, case_in_time),
    ("no wait", False, 0, case_no_wait),
)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--headless", action="store_true",
                        help="run QEMU without a window")
    parser.add_argument("--only", type=int, metavar="N",
                        help="run only case N (1 to 3)")
    args = parser.parse_args(argv)

    qemu_vnc.CARD = BUILD / "net-sd.img"
    qemu_vnc.SERIAL = BUILD / "net-serial.log"
    for number, (name, wait, timeout, case) in enumerate(CASES, 1):
        if args.only not in (None, number):
            continue
        print(f"== {name}")
        port = qemu_vnc.free_port()
        with tempfile.TemporaryDirectory() as scratch:
            monitor = pathlib.Path(scratch) / "monitor"
            make_card(pathlib.Path(scratch), wait, timeout)
            machine = qemu_vnc.Machine(args.headless, port, monitor)
            try:
                case(machine, port, monitor)
            except (RuntimeError, OSError, rfb_client.RFBError) as error:
                print(f"FAIL: {name}: {error}")
                return 1
            finally:
                machine.stop()
    print("net: PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
