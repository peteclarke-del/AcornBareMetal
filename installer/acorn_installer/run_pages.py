"""The pages after the questions: the summary, the progress of the run and
its result."""

from __future__ import annotations

from collections.abc import Callable

import gi

gi.require_version("Gtk", "4.0")
gi.require_version("Adw", "1")
from gi.repository import Adw, GLib, Gtk  # noqa: E402

from . import devices, flow  # noqa: E402
from .run import Outcome  # noqa: E402
from .settings import Settings  # noqa: E402

STEP_TEXT = {
    "firmware": "Fetching the Pi firmware",
    "kernel pi3": "Building the Pi 3 kernel",
    "kernel pi4": "Building the Pi 4 kernel",
    "kernel pi5": "Building the Pi 5 kernel",
    "image": "Laying out the card image",
    "authorise": "Waiting for your password",
    "write": "Writing the card",
    "verify": "Checking what was written",
}


def next_steps(s: Settings, outcome: Outcome) -> str:
    """What to do with the result."""
    if not outcome.ok:
        return outcome.detail
    if s.to_image:
        return (f"Saved as {outcome.image}. Write it to a card with another "
                "program, such as Raspberry Pi Imager.")
    text = ("Eject the card from your desktop, put it in the Pi and connect "
            "a display to HDMI0, the socket beside the power input. Then "
            "switch the Pi on.")
    if s.remote:
        host = s.hostname or "acorn"
        text += (f" Nothing is drawn at boot. Point a VNC viewer at "
                 f"{host}.local:5900, or at the address your router lists "
                 f"for {host}.")
    return text


class SummaryPage(Adw.PreferencesPage):
    """Everything chosen, to be read before writing."""

    def __init__(self) -> None:
        super().__init__()
        self._rows: list[Gtk.Widget] = []
        self.warning = Adw.PreferencesGroup()
        self.warning_label = Gtk.Label(wrap=True, xalign=0, visible=False)
        self.warning.add(self.warning_label)
        self.group = Adw.PreferencesGroup(
            title="Summary", description="Use Back to change anything.")
        self.add(self.group)
        self.add(self.warning)

    def show(self, s: Settings, disk: devices.Disk | None) -> None:
        for row in self._rows:
            self.group.remove(row)
        self._rows = []
        for label, value in flow.summary(s, disk):
            row = Adw.ActionRow(title=label, subtitle=value, subtitle_lines=0,
                                subtitle_selectable=True)
            self.group.add(row)
            self._rows.append(row)
        if s.to_image:
            note = "The image is built as you. No password is needed."
        else:
            note = (f"{disk.path if disk else 'The card'} will be erased. "
                    "You will be asked for your password to write it.")
        self.warning_label.set_label(note)
        self.warning_label.set_visible(True)

    def set_problem(self, text: str) -> None:
        if text:
            self.warning_label.set_label(text)
            self.warning_label.add_css_class("error")
        else:
            self.warning_label.remove_css_class("error")


class WorkingPage(Adw.Bin):
    """Progress and log of the run, with Cancel."""

    def __init__(self, on_cancel: Callable[[], None]) -> None:
        super().__init__()
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=12,
                      margin_start=24, margin_end=24, margin_bottom=24)
        self.status = Adw.StatusPage(icon_name="media-flash-symbolic",
                                     title="Starting", vexpand=True)
        self.progress = Gtk.ProgressBar(show_text=True)
        self.log = Gtk.TextView(editable=False, cursor_visible=False,
                                monospace=True, wrap_mode=Gtk.WrapMode.CHAR)
        scroll = Gtk.ScrolledWindow(min_content_height=200, child=self.log)
        self.expander = Gtk.Expander(label="Show log", child=scroll)
        self.cancel_button = Gtk.Button(label="_Cancel", use_underline=True,
                                       halign=Gtk.Align.CENTER)
        self.cancel_button.connect("clicked", lambda _b: on_cancel())
        for widget in (self.status, self.progress, self.expander,
                       self.cancel_button):
            box.append(widget)
        self.set_child(box)
        self._timer = 0
        self._fraction = False

    def start(self) -> None:
        self.log.get_buffer().set_text("")
        self.status.set_title("Starting")
        self.status.set_description("")
        self.cancel_button.set_visible(True)
        self.cancel_button.set_sensitive(True)
        self._fraction = False
        self.progress.set_fraction(0)
        self.progress.set_text("")
        if not self._timer:
            self._timer = GLib.timeout_add(150, self._pulse)

    def _pulse(self) -> bool:
        if not self._fraction:
            self.progress.pulse()
        return True

    def stop(self) -> None:
        if self._timer:
            GLib.source_remove(self._timer)
            self._timer = 0

    def set_step(self, step: str) -> None:
        self.status.set_title(STEP_TEXT.get(step, step))
        self._fraction = False
        if step == "write":
            self.cancel_button.set_sensitive(False)
            self.status.set_description(
                "Do not remove the card until this finishes.")

    def set_fraction(self, value: float) -> None:
        self._fraction = True
        self.progress.set_fraction(value)
        self.progress.set_text(f"{value * 100:.0f}%")

    def add_log(self, line: str) -> None:
        buffer = self.log.get_buffer()
        buffer.insert(buffer.get_end_iter(), line + "\n")
        mark = buffer.create_mark(None, buffer.get_end_iter(), False)
        self.log.scroll_to_mark(mark, 0, False, 0, 0)
        buffer.delete_mark(mark)

    def log_text(self) -> str:
        buffer = self.log.get_buffer()
        return buffer.get_text(buffer.get_start_iter(), buffer.get_end_iter(), False)


class DonePage(Adw.Bin):
    """The result in plain words and what to do next."""

    def __init__(self) -> None:
        super().__init__()
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=12,
                      margin_start=24, margin_end=24, margin_bottom=24)
        self.status = Adw.StatusPage(vexpand=True)
        self.log = Gtk.TextView(editable=False, cursor_visible=False,
                                monospace=True, wrap_mode=Gtk.WrapMode.CHAR)
        self.expander = Gtk.Expander(
            label="Show log",
            child=Gtk.ScrolledWindow(min_content_height=160, child=self.log))
        box.append(self.status)
        box.append(self.expander)
        self.set_child(box)

    def show(self, s: Settings, outcome: Outcome, log: str) -> None:
        if outcome.ok:
            self.status.set_icon_name("emblem-ok-symbolic")
        else:
            self.status.set_icon_name("dialog-error-symbolic")
        self.status.set_title(outcome.message)
        self.status.set_description(next_steps(s, outcome))
        self.log.get_buffer().set_text(log)
        self.expander.set_expanded(not outcome.ok)
        self.expander.set_visible(bool(log))
