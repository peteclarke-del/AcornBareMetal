"""What the QEMU end-to-end scripts share: starting the Pi image under
run_qemu.sh, driving it through the monitor socket, watching its serial log,
and building the SD card it boots."""

from __future__ import annotations

import os
import pathlib
import signal
import socket
import subprocess
import sys
import time

ROOT = pathlib.Path(__file__).resolve().parents[2]
BUILD = ROOT / "build"
KERNEL = BUILD / "pi-phase0-qemu" / "kernel8.img"

# BBC characters as QEMU key names: the keyboard maps by position, and
# CAPS LOCK is on after power-on, so letters type in capitals.
KEYS = {" ": "spc", '"': "shift-2", "\n": "ret"}


# The log column is the left margin of the 1280 x 720 screen, outside the
# picture. The strip counted here is narrower than the column and stops short
# of the status bar at the foot.
LOG_STRIP_WIDTH = 100
LOG_STRIP_FOOT = 40
LOG_MIN_PIXELS = 30


def log_column_pixels(ppm: bytes) -> int:
    """Bright pixels in the log column's strip of a P6 screen dump."""
    fields = ppm.split(None, 4)
    width, height = int(fields[1]), int(fields[2])
    pixels = ppm[len(ppm) - width * height * 3:]
    count = 0
    for y in range(0, height - LOG_STRIP_FOOT):
        row = (y * width) * 3
        for x in range(0, min(LOG_STRIP_WIDTH, width)):
            if max(pixels[row + x * 3:row + x * 3 + 3]) > 160:
                count += 1
    return count


def log_column_intact(before: int, after: int) -> bool:
    """Whether a later count still shows a drawn column: text is there and
    the count has stayed within a factor of three of a first count that had
    text, up or down (new
    log lines move it a little; a wiped or garbled column moves it a lot)."""
    return (after >= LOG_MIN_PIXELS and 2 * after >= before and
            (before == 0 or after <= 3 * before))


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


def make_card(output: pathlib.Path, scratch: pathlib.Path, *,
              config: str | None = None, config_name: str = "CONFIG/ACORN.INI",
              files: tuple[tuple[pathlib.Path, str], ...] = (),
              args: tuple[str, ...] = (), quiet: bool = False) -> None:
    """Build the card image with make_sd.py. `config` is the text of the
    configuration file, put on the card as `config_name`; `files` are
    (local path, card name) pairs; `args` go to make_sd.py as they are."""
    command = [sys.executable, str(ROOT / "tools" / "make_sd.py"),
               "--output", str(output), *args]
    for path, name in files:
        command += ["--file", f"{path}={name}"]
    if config is not None:
        path = scratch / "acorn.ini"
        path.write_text(config)
        command += ["--file", f"{path}={config_name}"]
    subprocess.run(command, check=True, cwd=ROOT,
                   stdout=subprocess.DEVNULL if quiet else None)


class Machine:
    """The Pi image in QEMU, started through run_qemu.sh.

    `port` forwards the Pi's VNC port to the host. The monitor socket
    appears once QEMU holds the emulator lock; connect() opens a persistent
    connection for the key commands, screendump() uses its own."""

    def __init__(self, card: pathlib.Path, serial: pathlib.Path,
                 headless: bool, monitor: pathlib.Path,
                 port: int | None = None):
        self.card = card
        self.serial = serial
        self.monitor_path = monitor
        self.monitor: socket.socket | None = None
        self.seen = 0
        env = dict(os.environ, QEMU_SD=str(card), QEMU_SERIAL=str(serial),
                   QEMU_MONITOR=str(monitor),
                   QEMU_TIMEOUT=os.environ.get("QEMU_TIMEOUT", "1800"))
        if port is not None:
            env["QEMU_VNC_PORT"] = str(port)
        command = [str(ROOT / "tools" / "run_qemu.sh")]
        if headless:
            command.append("--headless")
        command.append(str(KERNEL))
        # run_qemu.sh clears the log only once it holds the emulator lock;
        # until then the last run's log would match.
        serial.unlink(missing_ok=True)
        self.process = subprocess.Popen(command, env=env)
        # QEMU creates the log when it starts, which is when the run gets
        # the lock. Time spent queueing for it is not counted by wait_for.
        while not serial.exists() and self.process.poll() is None:
            time.sleep(0.25)

    def connect(self, timeout: float) -> None:
        """Open the monitor once QEMU has the emulator lock."""
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            if self.process.poll() is not None:
                raise RuntimeError("QEMU stopped before its monitor opened")
            try:
                sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
                sock.connect(str(self.monitor_path))
                sock.settimeout(1.0)
                self.monitor = sock
                return
            except OSError:
                time.sleep(0.5)
        raise RuntimeError("no QEMU monitor")

    def command(self, text: str) -> None:
        self.monitor.sendall(text.encode() + b"\n")
        time.sleep(0.05)
        try:
            while self.monitor.recv(4096):
                pass
        except (socket.timeout, BlockingIOError):
            pass

    def key(self, name: str, times: int = 1) -> None:
        for _ in range(times):
            self.command(f"sendkey {name}")
            time.sleep(0.3)

    def hold(self, name: str, ms: int) -> None:
        """Hold a key down for ms milliseconds, and wait for it to be up."""
        self.command(f"sendkey {name} {ms}")
        time.sleep(ms / 1000 + 0.5)

    def type(self, text: str) -> None:
        for char in text:
            self.key(KEYS.get(char, char.lower()))

    def wait_for(self, text: str, timeout: float = 30.0) -> None:
        """Wait for text in the serial log after the last line matched."""
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            log = self.serial.read_bytes().decode("latin-1") \
                if self.serial.exists() else ""
            at = log.find(text, self.seen)
            if at >= 0:
                self.seen = at + len(text)
                print(f"ok: {text}")
                return
            if self.process.poll() is not None:
                break
            time.sleep(0.25)
        raise RuntimeError(f"not seen in {self.serial}: {text}")

    def send_once(self, text: str, wait: float) -> None:
        """One monitor command, through the open connection or a short one."""
        if self.monitor is not None:
            self.command(text)
            return
        with socket.socket(socket.AF_UNIX) as sock:
            sock.settimeout(5)
            sock.connect(str(self.monitor_path))
            sock.sendall(text.encode() + b"\n")
            time.sleep(wait)

    def screendump(self, path: pathlib.Path) -> None:
        self.send_once(f'screendump "{path}"', 2)

    def stop(self) -> None:
        """Quit QEMU through its monitor, then end anything left of the
        run_qemu.sh tree (flock and timeout start their own groups)."""
        if self.process.poll() is None:
            try:
                self.send_once("quit", 1)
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
