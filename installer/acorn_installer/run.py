"""One run of the installer: build the image as the user, then write it to
the card through the privileged helper, or keep it as a file.

Free of any toolkit: execute() blocks, so a window calls it from a thread,
and cancel() may be called from another."""

from __future__ import annotations

import dataclasses
import os
import pathlib
import threading
from collections.abc import Callable

from . import devices, job, privileged, settings


@dataclasses.dataclass
class Outcome:
    ok: bool
    message: str
    detail: str = ""
    cancelled: bool = False
    image: pathlib.Path | None = None  # the saved image, when one was asked for


def cache_image() -> pathlib.Path:
    """Where the image is built before it is written to a card."""
    base = os.environ.get("XDG_CACHE_HOME") or os.path.expanduser("~/.cache")
    return pathlib.Path(base) / "acorn-pi-installer" / "acorn-card.img"


def _refused_text(code: int) -> str:
    """Why pkexec gave up before the helper ran, when it said nothing."""
    if code == 126:
        return "The password was not given, so nothing was written."
    if code == 127:
        return ("Permission to write to the card was refused, or pkexec "
                "is not available. Nothing was written.")
    return ""


class Run:
    def __init__(
        self,
        chosen: settings.Settings,
        disk: devices.Disk | None,
        *,
        image: pathlib.Path | None = None,
        make_build: Callable[[list[str]], job.Job] | None = None,
        make_write: Callable[[pathlib.Path, str], job.Job] | None = None,
        recheck: Callable[[str], devices.Disk | None] = devices.recheck,
    ) -> None:
        self.settings = (chosen if chosen.to_image else
                         dataclasses.replace(chosen, image=image or cache_image()))
        self.disk = disk
        self._make_build = make_build or (
            lambda argv: job.Job(job.build_command(argv)))
        self._make_write = make_write or self._privileged_write
        self._recheck = recheck
        self._lock = threading.Lock()
        self._current: job.Job | None = None
        self._cancelled = False
        self._writing = False

    def _privileged_write(self, image: pathlib.Path, device: str) -> job.Job:
        disk = self.disk
        return job.Job(privileged.write_command(
            image, device, disk.size if disk else None,
            disk.model if disk else None))

    @property
    def writing(self) -> bool:
        """True once the card is being written: it can no longer be cancelled.
        The permission prompt before that can be."""
        return self._writing

    def cancel(self) -> bool:
        """Stop the run. False when the card is being written."""
        with self._lock:
            if self._writing:
                return False
            self._cancelled = True
            current = self._current
        if current is not None:
            current.cancel()
        return True

    def discard(self) -> None:
        """Remove the image built for a card, as when the window closes
        while the build is still running and its own clean-up may not run."""
        if not self.settings.to_image:
            self.settings.image.unlink(missing_ok=True)

    def execute(self, on_event: Callable[[job.Event], None]) -> Outcome:
        s = self.settings
        s.image.parent.mkdir(mode=0o700, parents=True, exist_ok=True)
        if s.image == cache_image():
            s.image.parent.chmod(0o700)
        with settings.passphrase_file(s) as secret, \
                settings.password_file(s) as password, \
                settings.control_password_file(s) as control:
            build = self._make_build(
                settings.to_argv(s, secret, password, control))
            with self._lock:
                if self._cancelled:
                    return Outcome(False, "Cancelled", cancelled=True)
                self._current = build
            result = build.run(on_event)
        if result.cancelled:
            s.image.unlink(missing_ok=True)
            return Outcome(False, "Cancelled", cancelled=True)
        if not result.ok:
            s.image.unlink(missing_ok=True)
            return Outcome(False, "The card could not be built",
                           result.last_error)
        if s.to_image:
            return Outcome(True, "Image saved", str(s.image), image=s.image)
        return self._write(on_event)

    def _write(self, on_event: Callable[[job.Event], None]) -> Outcome:
        s = self.settings
        try:
            target = self.disk.path if self.disk else s.device
            now = self._recheck(target)
            if now is None:
                return Outcome(False, "The card is no longer available",
                               f"{target} has gone or can no longer be written.")
            if self.disk is not None and (now.size, now.model) != (
                    self.disk.size, self.disk.model):
                return Outcome(False, "The card has been changed",
                               f"{target} is not the disk you confirmed "
                               f"({self.disk.size_text}, {self.disk.model}).")
            with self._lock:
                if self._cancelled:
                    return Outcome(False, "Cancelled", cancelled=True)
                write = self._make_write(s.image, target)
                self._current = write
            on_event(job.Event("step", "authorise"))

            def watch(event: job.Event) -> None:
                # The helper reports the write only once it has root and has
                # opened the card; from then on there is no cancelling.
                if event.kind == "step" and event.value == "write":
                    with self._lock:
                        self._writing = True
                on_event(event)

            result = write.run(watch)
        finally:
            s.image.unlink(missing_ok=True)
        if result.ok and result.verified:
            return Outcome(True, "Card written and verified", target)
        if result.cancelled:
            return Outcome(False, "Cancelled", cancelled=True)
        return Outcome(False, "The card was not written",
                       result.last_error or _refused_text(result.code))
