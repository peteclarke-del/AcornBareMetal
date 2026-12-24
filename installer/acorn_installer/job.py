"""Run a make_card build or the write helper and report what it prints.

Free of any toolkit: run() blocks, so a window calls it from a thread, and
cancel() may be called from another.
"""

from __future__ import annotations

import codecs
import dataclasses
import json
import os
import re
import signal
import subprocess
import sys
import threading
from collections.abc import Callable

from .card import MAKE_CARD

VERIFIED = "written and verified"
KILL_AFTER = 5.0
_BREAK = re.compile(r"[\r\n]+")


@dataclasses.dataclass(frozen=True)
class Event:
    kind: str  # "step", "fraction" or "log"
    value: str | float


@dataclasses.dataclass
class Result:
    code: int
    cancelled: bool = False
    verified: bool = False
    last_error: str = ""

    @property
    def ok(self) -> bool:
        return self.code == 0 and not self.cancelled


def parse_line(line: str) -> Event | None:
    """An event for one output line, or None for a blank line. Lines that
    are not events are log text."""
    line = line.strip()
    if not line:
        return None
    if line.startswith("{"):
        try:
            data = json.loads(line)
        except ValueError:
            return Event("log", line)
        kind = data.get("type") if isinstance(data, dict) else None
        value = data.get("value")
        if kind == "step" and isinstance(value, str):
            return Event("step", value)
        if kind == "fraction" and isinstance(value, (int, float)):
            return Event("fraction", min(1.0, max(0.0, float(value))))
    return Event("log", line)


def build_command(argv: list[str]) -> list[str]:
    """The command that builds a card image with the given make_card
    arguments."""
    return [sys.executable, "-B", str(MAKE_CARD), *argv, "--progress-json"]


class Job:
    def __init__(self, command: list[str], env: dict[str, str] | None = None):
        self.command = command
        self.env = env
        self._process: subprocess.Popen | None = None
        self._cancelled = False
        self._lock = threading.Lock()

    def run(self, on_event: Callable[[Event], None]) -> Result:
        with self._lock:
            if self._cancelled:
                return Result(130, cancelled=True)
            try:
                # Its own session, so cancel reaches the build tools too.
                self._process = subprocess.Popen(
                    self.command, stdout=subprocess.PIPE,
                    stderr=subprocess.STDOUT, env=self.env,
                    start_new_session=True)
            except OSError as exc:
                on_event(Event("log", f"error: {exc}"))
                return Result(127, last_error=f"error: {exc}")
            process = self._process
        result = Result(0)
        decoder = codecs.getincrementaldecoder("utf-8")("replace")
        pending = ""
        fd = process.stdout.fileno()

        last = ["", ""]  # last log line, last error line

        def handle(text: str) -> None:
            event = parse_line(text)
            if event is None:
                return
            if event.kind == "log":
                if VERIFIED in event.value:
                    result.verified = True
                last[0] = str(event.value)
                if last[0].startswith("error:"):
                    last[1] = last[0]
            on_event(event)

        while True:
            chunk = os.read(fd, 65536)
            if not chunk:
                break
            parts = _BREAK.split(pending + decoder.decode(chunk))
            pending = parts.pop()
            for part in parts:
                handle(part)
        handle(pending + decoder.decode(b"", final=True))
        process.stdout.close()
        result.last_error = last[1] or last[0]
        result.code = process.wait()
        result.cancelled = self._cancelled
        return result

    def cancel(self) -> None:
        """Stop the process: SIGTERM to its group, SIGKILL after a delay."""
        with self._lock:
            self._cancelled = True
            process = self._process
        if process is None or process.poll() is not None:
            return
        self._signal(process, signal.SIGTERM)
        timer = threading.Timer(KILL_AFTER, self._signal,
                                (process, signal.SIGKILL))
        timer.daemon = True
        timer.start()

    @staticmethod
    def _signal(process: subprocess.Popen, number: int) -> None:
        if process.poll() is None:
            try:
                os.killpg(process.pid, number)
            except ProcessLookupError:
                pass
