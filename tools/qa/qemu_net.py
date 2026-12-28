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
  4. A Master 128 with ntp_server pointing at a canned SNTP server on the
     host (reached through QEMU's user network at 10.0.2.2, on a port above
     1023 so the test needs no privileges) and a time zone of +120 minutes:
     the control port's rtc reports the server's date, the zone's local time
     and source=network, and machine info says the same.
  5. The same with nothing listening: the clock stays at its default and
     rtc reports source=default, with the failure in the log.

The restarts are logged whether or not the Circle tree carries
tools/circle-patches/net-watch.patch; with it they also cut the wait.

Usage: tools/qa/qemu_net.py [--headless] [--only N]
"""

from __future__ import annotations

import argparse
import pathlib
import os
import socket
import struct
import sys
import tempfile
import threading
import time

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "qa"))

sys.path.insert(0, str(ROOT / "tools"))

import acorn_ctl  # noqa: E402
import qemu_common  # noqa: E402
import qemu_ctl  # noqa: E402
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
    text = ("machine = modelb\nremote = on\nstatusbar = off\n"
            f"remote_password = {PASSWORD}\n")
    if wait:
        text += f"net_wait = on\nnet_wait_timeout = {timeout}\n"
    qemu_common.make_card(qemu_vnc.CARD, scratch, config=text)


# 2031-06-15 12:00:00 UTC, and the time zone the card sets.
SERVER_TIME = 1939291200
ZONE_MINUTES = 120
NTP_TO_UNIX = 2208988800
CONTROL_PASSWORD = "clock-test-pw"


class SntpServer:
    """Answers every SNTP query with SERVER_TIME, echoing the transmit field
    of the query in the originate field, as a server must."""

    def __init__(self) -> None:
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.sock.bind(("127.0.0.1", 0))
        self.sock.settimeout(0.5)
        self.port = self.sock.getsockname()[1]
        self.queries = 0
        self.running = True
        self.thread = threading.Thread(target=self.serve, daemon=True)
        self.thread.start()

    def serve(self) -> None:
        while self.running:
            try:
                data, peer = self.sock.recvfrom(256)
            except socket.timeout:
                continue
            if len(data) < 48 or data[0] & 7 != 3:
                continue
            self.queries += 1
            seconds = SERVER_TIME + NTP_TO_UNIX
            reply = bytearray(48)
            reply[0] = (0 << 6) | (4 << 3) | 4
            reply[1] = 2
            reply[24:32] = data[40:48]
            for at in (16, 32, 40):
                reply[at:at + 8] = struct.pack(">II", seconds, 0x40000000)
            self.sock.sendto(bytes(reply), peer)

    def stop(self) -> None:
        self.running = False
        self.thread.join()
        self.sock.close()


def clock_card(scratch: pathlib.Path, port: int) -> None:
    text = ("machine = master128\nremote = off\nstatusbar = off\n"
            f"control = on\ncontrol_password = {CONTROL_PASSWORD}\n"
            f"ntp = on\nntp_server = 10.0.2.2:{port}\n"
            f"timezone = {ZONE_MINUTES}\n")
    qemu_common.make_card(qemu_vnc.CARD, scratch, config=text)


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


def rtc(ctl: acorn_ctl.Client) -> dict[str, str]:
    reply = ctl.ask("rtc")
    if not reply.startswith("ok "):
        raise RuntimeError(f"rtc: {reply}")
    return dict(item.split("=", 1) for item in reply.split()[1:])


def case_clock_set(machine: qemu_vnc.Machine, port: int,
                   monitor: pathlib.Path) -> None:
    # Either line may come first, so read the log for each from its start.
    machine.wait_for("ntp: clock set", timeout=900)
    machine.seen = 0
    machine.wait_for("control: listening", timeout=900)
    ctl = qemu_ctl.connect(int(os.environ["QEMU_CTL_PORT"]))
    try:
        qemu_ctl.expect("login", qemu_ctl.login(ctl, CONTROL_PASSWORD) == "ok")
        # The machine's clock is corrected between fields after the reply.
        deadline = time.monotonic() + 120
        while True:
            fields = rtc(ctl)
            if fields["source"] == "network" and fields["date"] != "2000-01-01":
                break
            if time.monotonic() > deadline:
                raise RuntimeError(f"the clock was not corrected: {fields}")
            time.sleep(1)
        qemu_ctl.expect("rtc has the server's date", fields["date"] == "2031-06-15", str(fields))
        hour, minute, _ = fields["time"].split(":")
        qemu_ctl.expect("rtc is in the time zone, a little after 14:00",
                        hour == "14" and int(minute) < 30, str(fields))
        info = qemu_ctl.data(ctl, "machine info")[1]
        qemu_ctl.expect("machine info names the source",
                        "clock_source=network" in info, info)
        answer = ctl.ask("rtc set 2040-01-02 03:04:05")
        fields = rtc(ctl)
        qemu_ctl.expect("rtc set marks the clock as set by hand",
                        answer.startswith("ok") and fields["source"] == "hand",
                        f"{answer!r} {fields}")
    finally:
        ctl.close()


def case_clock_default(machine: qemu_vnc.Machine, port: int,
                       monitor: pathlib.Path) -> None:
    machine.wait_for("ntp: clock not set", timeout=900)
    machine.seen = 0
    machine.wait_for("control: listening", timeout=900)
    ctl = qemu_ctl.connect(int(os.environ["QEMU_CTL_PORT"]))
    try:
        qemu_ctl.expect("login", qemu_ctl.login(ctl, CONTROL_PASSWORD) == "ok")
        fields = rtc(ctl)
        qemu_ctl.expect("the clock keeps its default",
                        fields["source"] == "default"
                        and fields["date"] == "2000-01-01", str(fields))
    finally:
        ctl.close()


def plain_card(wait: bool, timeout: int):
    return lambda scratch, server: make_card(scratch, wait, timeout)


CASES = (
    ("wait times out, then the link returns", plain_card(True, 15), case_timeout),
    ("link returns inside the wait", plain_card(True, 40), case_in_time),
    ("no wait", plain_card(False, 0), case_no_wait),
    ("the clock is set from a server", lambda scratch, server:
        clock_card(scratch, server.port), case_clock_set),
    ("no server answers", lambda scratch, server:
        clock_card(scratch, server.port), case_clock_default),
)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--headless", action="store_true",
                        help="run QEMU without a window")
    parser.add_argument("--only", type=int, metavar="N",
                        help="run only case N (1 to 5)")
    args = parser.parse_args(argv)

    qemu_vnc.CARD = BUILD / "net-sd.img"
    qemu_vnc.SERIAL = BUILD / "net-serial.log"
    for number, (name, maker, case) in enumerate(CASES, 1):
        if args.only not in (None, number):
            continue
        print(f"== {name}")
        port = qemu_vnc.free_port()
        os.environ["QEMU_CTL_PORT"] = str(qemu_vnc.free_port())
        # Case 5 never answers: the server is stopped before the guest asks.
        server = SntpServer()
        if number == 5:
            server.stop()
        with tempfile.TemporaryDirectory() as scratch:
            monitor = pathlib.Path(scratch) / "monitor"
            maker(pathlib.Path(scratch), server)
            machine = qemu_vnc.Machine(args.headless, port, monitor)
            try:
                case(machine, port, monitor)
            except (RuntimeError, OSError, EOFError, KeyError,
                    rfb_client.RFBError) as error:
                print(f"FAIL: {name}: {error}")
                return 1
            finally:
                machine.stop()
                if number != 5:
                    server.stop()
    print("net: PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
