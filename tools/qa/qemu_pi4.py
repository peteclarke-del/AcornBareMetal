#!/usr/bin/env python3
"""Boot the Pi 4 image in QEMU's raspi4b machine and check that it starts.

QEMU's Pi 4 has no USB or xHCI controller, so the image skips the USB host
and the run goes no further than the startup. The check waits for the
kernel's board line and that the board it names is the Pi 4B with the
BCM2711, then ends QEMU. It does not start the machine: QEMU's Pi 4 has no
SD controller the kernel can use.

Usage: tools/qa/qemu_pi4.py
"""

from __future__ import annotations

import os
import pathlib
import re
import signal
import socket
import subprocess
import sys
import tempfile
import time

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "qa"))

from qemu_vnc import descendants  # noqa: E402

BUILD = ROOT / "build"
KERNEL = BUILD / "pi-phase0-qemu-pi4" / "kernel8-rpi4.img"
BOARD = re.compile(r"^board: Raspberry Pi 4 Model B, BCM2711, revision "
                   r"[0-9a-f]{8}, \d+ MB, ARM \d+ to \d+ MHz, USB xHCI, "
                   r"network BCM54213 GENET", re.M)
STARTED = "phase0 Pi runner starting"


def stop(process: subprocess.Popen, monitor: pathlib.Path) -> None:
    if process.poll() is None:
        try:
            with socket.socket(socket.AF_UNIX) as sock:
                sock.settimeout(5)
                sock.connect(str(monitor))
                sock.sendall(b"quit\n")
                time.sleep(1)
        except OSError:
            pass
    try:
        process.wait(timeout=30)
    except subprocess.TimeoutExpired:
        pass
    for pid in reversed(descendants(process.pid)):
        try:
            os.kill(pid, signal.SIGKILL)
        except ProcessLookupError:
            pass
    if process.poll() is None:
        process.kill()
    process.wait()


def main() -> int:
    if not KERNEL.is_file():
        print(f"error: {KERNEL} not found; build it with tools/build_circle.sh "
              "qemu-pi4 and tools/build_pi_phase0.sh build/circle-qemu-pi4",
              file=sys.stderr)
        return 2
    with tempfile.TemporaryDirectory() as scratch:
        scratch = pathlib.Path(scratch)
        serial = scratch / "serial.log"
        monitor = scratch / "monitor.sock"
        env = dict(os.environ, QEMU_MACHINE="raspi4b",
                   QEMU_SD=str(scratch / "sd.img"), QEMU_SERIAL=str(serial),
                   QEMU_MONITOR=str(monitor),
                   QEMU_TIMEOUT=os.environ.get("QEMU_TIMEOUT", "300"))
        process = subprocess.Popen(
            [str(ROOT / "tools" / "run_qemu.sh"), "--headless", str(KERNEL)],
            env=env)
        log = ""
        try:
            end = time.monotonic() + 240
            while time.monotonic() < end:
                log = serial.read_bytes().decode("latin-1") \
                    if serial.exists() else ""
                if STARTED in log or process.poll() is not None:
                    break
                time.sleep(0.25)
        finally:
            stop(process, monitor)
    if not BOARD.search(log):
        print("error: no Pi 4B board line in the serial log:\n" + log[-800:],
              file=sys.stderr)
        return 1
    print("ok: " + BOARD.search(log).group(0))
    return 0


if __name__ == "__main__":
    sys.exit(main())
