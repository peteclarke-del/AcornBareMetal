#!/usr/bin/env python3
"""Use the Pi image in QEMU as a remote machine through its VNC display.

Boots the live Model B with the remote display switched on and a password,
on QEMU's user network with the Pi's port 5900 forwarded to the host. A VNC
client then checks that a wrong password is refused, logs in, reads the
screen, types MODE 1 and a red CLS and sees the screen turn red, pastes a
yellow CLS through the clipboard, opens and closes the run-time menu with
F11 and Escape, shows and closes the keyboard overlay with Scroll Lock, and
disconnects. Pictures of each step go to
build/qemu-vnc-*.ppm.

Usage: tools/qa/qemu_vnc.py [--headless]
"""

from __future__ import annotations

import argparse
import os
import signal
import pathlib
import socket
import subprocess
import sys
import tempfile
import time

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "qa"))

import rfb_client  # noqa: E402

BUILD = ROOT / "build"
CARD = BUILD / "vnc-sd.img"
SERIAL = BUILD / "vnc-serial.log"
PASSWORD = "acorn"

RED = 0xFF0000
YELLOW = 0xFFFF00
MENU_PAPER = 0x000000
F11 = 0xFFC8
ESCAPE = 0xFF1B
SCROLL_LOCK = 0xFF14
ALT_L = 0xFFE9


def descendants(root: int) -> list[int]:
    """Process ids under root, parents before children."""
    table = subprocess.run(["ps", "-eo", "pid=,ppid="], capture_output=True,
                           text=True, check=False).stdout.split()
    children: dict[int, list[int]] = {}
    for pid, ppid in zip(table[0::2], table[1::2]):
        children.setdefault(int(ppid), []).append(int(pid))
    found, todo = [], [root]
    while todo:
        for child in children.get(todo.pop(), []):
            found.append(child)
            todo.append(child)
    return found


def free_port() -> int:
    with socket.socket() as sock:
        sock.bind(("127.0.0.1", 0))
        return sock.getsockname()[1]


class Machine:
    def __init__(self, headless: bool, port: int, monitor: pathlib.Path):
        self.seen = 0
        self.monitor = monitor
        env = dict(os.environ, QEMU_SD=str(CARD), QEMU_SERIAL=str(SERIAL),
                   QEMU_VNC_PORT=str(port), QEMU_MONITOR=str(monitor),
                   QEMU_TIMEOUT=os.environ.get("QEMU_TIMEOUT", "300"))
        command = [str(ROOT / "tools" / "run_qemu.sh")]
        if headless:
            command.append("--headless")
        command.append(str(BUILD / "pi-phase0-qemu" / "kernel8.img"))
        # run_qemu.sh clears the log only once it holds the emulator lock;
        # until then the last run's log would match.
        SERIAL.unlink(missing_ok=True)
        self.process = subprocess.Popen(command, env=env)
        # QEMU creates the log when it starts, which is when the run gets
        # the lock. Time spent queueing for it is not counted by wait_for.
        while not SERIAL.exists() and self.process.poll() is None:
            time.sleep(0.25)

    def wait_for(self, text: str, timeout: float = 30.0) -> None:
        """Wait for text in the serial log after the last line matched."""
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            log = SERIAL.read_bytes().decode("latin-1") \
                if SERIAL.exists() else ""
            at = log.find(text, self.seen)
            if at >= 0:
                self.seen = at + len(text)
                print(f"ok: {text}")
                return
            if self.process.poll() is not None:
                break
            time.sleep(0.25)
        raise RuntimeError(f"not seen in {SERIAL}: {text}")

    def screendump(self, path: pathlib.Path) -> None:
        with socket.socket(socket.AF_UNIX) as sock:
            sock.settimeout(5)
            sock.connect(str(self.monitor))
            sock.sendall(f'screendump "{path}"\n'.encode())
            time.sleep(2)

    def stop(self) -> None:
        """Quit QEMU through its monitor, then end anything left of the
        run_qemu.sh tree (flock and timeout start their own groups)."""
        if self.process.poll() is None:
            try:
                with socket.socket(socket.AF_UNIX) as sock:
                    sock.settimeout(5)
                    sock.connect(str(self.monitor))
                    sock.sendall(b"quit\n")
                    time.sleep(1)
            except OSError:
                pass
        try:
            self.process.wait(timeout=30)
        except subprocess.TimeoutExpired:
            pass
        for pid in reversed(descendants(self.process.pid)):
            try:
                os.kill(pid, signal.SIGKILL)
            except ProcessLookupError:
                pass
        if self.process.poll() is None:
            self.process.kill()
        self.process.wait()


def make_card(scratch: pathlib.Path) -> None:
    config = scratch / "acorn.ini"
    config.write_text("host = pi4\nmachine = modelb\nremote = on\n"
                      "keyboard = on\nstatusbar = on\n"
                      f"remote_password = {PASSWORD}\n")
    subprocess.run([sys.executable, str(ROOT / "tools" / "make_sd.py"),
                    "--output", str(CARD),
                    "--file", f"{config}=CONFIG/ACORN.INI"], check=True)


def share(client: rfb_client.RFBClient, colour: int) -> float:
    """Fraction of the screen in one colour; pixels are B, G, R, 0."""
    want = colour.to_bytes(3, "little") + b"\0"
    pixels = client.framebuffer
    count = sum(1 for at in range(0, len(pixels), 4)
                if pixels[at:at + 4] == want)
    return count / max(1, len(pixels) // 4)


def save(client: rfb_client.RFBClient, name: str) -> None:
    path = BUILD / f"qemu-vnc-{name}.ppm"
    pixels = client.framebuffer
    data = bytearray()
    for at in range(0, len(pixels), 4):
        data += bytes((pixels[at + 2], pixels[at + 1], pixels[at]))
    header = f"P6 {client.width} {client.height} 255\n".encode()
    path.write_bytes(header + bytes(data))


def bar_pixels(client: rfb_client.RFBClient, x0: float = 0.0,
               x1: float = 1.0) -> int:
    """Light pixels in rows 512 to 531, the status bar under the picture on
    the canvas, between two fractions of the width; the MODE 7 prompt
    leaves them black."""
    count = 0
    lo, hi = int(client.width * x0), int(client.width * x1)
    for y in range(512, 532):
        row = client.framebuffer[(y * client.width + lo) * 4:
                                 (y * client.width + hi) * 4]
        count += sum(1 for at in range(0, len(row), 4)
                     if max(row[at:at + 3]) > 128)
    return count


def login(port: int, password: str) -> rfb_client.RFBClient:
    """Connect, retrying while the Pi's TCP stack still refuses."""
    deadline = time.monotonic() + 30
    while True:
        client = rfb_client.RFBClient("127.0.0.1", port, password=password,
                                      timeout=30)
        try:
            client.connect()
            return client
        except ConnectionRefusedError:
            client.close()
            if time.monotonic() > deadline:
                raise
            time.sleep(1)
        except (rfb_client.RFBError, OSError):
            client.close()
            raise


def wait_screen(client: rfb_client.RFBClient, what: str, test,
                timeout: float = 60.0) -> None:
    if not client.wait_for(test, timeout=timeout):
        save(client, "failed")
        raise RuntimeError(f"screen never showed {what}; last frame in "
                           "build/qemu-vnc-failed.ppm")
    print(f"ok: screen shows {what}")


def drive(machine: Machine, port: int) -> None:
    machine.wait_for("live: BBC Model B running", timeout=600)
    machine.wait_for("remote: listening on", timeout=120)

    try:
        login(port, "wrong").close()
        raise RuntimeError("a wrong password was accepted")
    except rfb_client.RFBError as error:
        if "authentication failed" not in str(error):
            raise RuntimeError(f"login failed: {error}") from error
        print("ok: wrong password refused")
    machine.wait_for("gone")

    client = login(port, PASSWORD)
    try:
        machine.wait_for("connected")
        wait_screen(client, "the MOS banner",
                    lambda c: share(c, 0xFFFFFF) > 0.002)
        save(client, "boot")
        wait_screen(client, "the status bar in the last 16 rows",
                    lambda c: bar_pixels(c, 0.0, 0.125) > 20 and
                    bar_pixels(c, 0.875, 1.0) > 20)

        client.type_text("MODE 1\rCOLOUR 129\rCLS\r")
        wait_screen(client, "red", lambda c: share(c, RED) > 0.8)
        save(client, "red")

        client.cut_text("COLOUR 130\rCLS\r")
        wait_screen(client, "yellow", lambda c: share(c, YELLOW) > 0.8)

        client.tap(F11)
        machine.wait_for("menu: open")
        wait_screen(client, "the menu",
                    lambda c: share(c, MENU_PAPER) > 0.05)
        save(client, "menu")
        client.tap(ESCAPE)
        machine.wait_for("menu: close")
        wait_screen(client, "yellow again",
                    lambda c: share(c, YELLOW) > 0.8)
        # Scroll Lock shows the keyboard over the picture; a key closes it.
        client.tap(SCROLL_LOCK)
        machine.wait_for("keyboard overlay open")
        wait_screen(client, "the keyboard",
                    lambda c: share(c, MENU_PAPER) > 0.05)
        save(client, "keyboard")
        client.tap(ord("a"))
        machine.wait_for("keyboard overlay closed")
        wait_screen(client, "yellow after the keyboard",
                    lambda c: share(c, YELLOW) > 0.8)
        # Alt+K shows it on keyboards with no Scroll Lock; a key closes it.
        client.key(ALT_L, True)
        client.tap(ord("k"))
        client.key(ALT_L, False)
        machine.wait_for("keyboard overlay open")
        wait_screen(client, "the keyboard from Alt+K",
                    lambda c: share(c, MENU_PAPER) > 0.05)
        client.tap(ord("a"))
        machine.wait_for("keyboard overlay closed")
        wait_screen(client, "yellow after Alt+K",
                    lambda c: share(c, YELLOW) > 0.8)
        # A stranger with the wrong password, or none, does not drop the
        # connected viewer.
        stranger = rfb_client.RFBClient("127.0.0.1", port,
                                        password="wrong", timeout=30)
        try:
            stranger.connect()
            raise RuntimeError("a wrong password was accepted")
        except rfb_client.RFBError:
            pass
        finally:
            stranger.close()
        idle = socket.create_connection(("127.0.0.1", port), timeout=30)
        try:
            client.cut_text("COLOUR 129\rCLS\r")
            wait_screen(client, "red after a stranger",
                        lambda c: share(c, RED) > 0.8)
            client.cut_text("COLOUR 130\rCLS\r")
            wait_screen(client, "yellow after a stranger",
                        lambda c: share(c, YELLOW) > 0.8)
        finally:
            idle.close()
        # A second viewer takes over from the first instead of waiting.
        second = login(port, PASSWORD)
        try:
            machine.wait_for("viewer replaced")
            wait_screen(second, "yellow for the new viewer",
                        lambda c: share(c, YELLOW) > 0.8)
        finally:
            second.close()
    finally:
        client.close()
    machine.wait_for("gone")


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--headless", action="store_true",
                        help="run QEMU without a window")
    args = parser.parse_args(argv)

    port = free_port()
    with tempfile.TemporaryDirectory() as scratch:
        make_card(pathlib.Path(scratch))
        machine = Machine(args.headless, port,
                          pathlib.Path(scratch) / "monitor")
        try:
            drive(machine, port)
        except (RuntimeError, OSError) as error:
            print(f"FAIL: {error}")
            try:
                machine.screendump(BUILD / "qemu-vnc-failed-hdmi.ppm")
            except OSError:
                pass
            return 1
        finally:
            machine.stop()
    print("vnc: PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
