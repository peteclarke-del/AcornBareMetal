"""Render the README's screenshots from the real window.

Not a test. It builds the window with sample machines and disks, walks it
through the pages and draws each one through GTK's own renderer to
docs/images/installer-*.png, and copies them into the package for the
guide. Needs a display:

    xvfb-run -a python3 installer/tests/shots.py

Nothing private is shown: the disks are made up and the folders are relative.
"""

from __future__ import annotations

import os
import pathlib
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent.parent
sys.path.insert(0, str(ROOT / "installer"))
os.environ["XDG_CONFIG_HOME"] = tempfile.mkdtemp(prefix="installer-shots-")

from acorn_installer import flow, job  # noqa: E402
from acorn_installer.application import InstallerApplication  # noqa: E402
from acorn_installer.devices import Disk  # noqa: E402
from acorn_installer.run import Outcome  # noqa: E402
from acorn_installer.window import MainWindow  # noqa: E402

import gi  # noqa: E402

gi.require_version("Gtk", "4.0")
from gi.repository import GLib, Gtk  # noqa: E402

OUT = ROOT / "docs" / "images"
HELP = ROOT / "installer" / "acorn_installer" / "help_images"
HELP_SHOTS = {"machine", "parts", "network", "contents", "summary", "done"}
WIDTH, HEIGHT = 720, 640
DISKS = [
    Disk("/dev/sdb", 31_900_000_000, "SD Reader"),
    Disk("/dev/sda", 500_000_000_000, "System disk",
         ("it is not removable, USB or an MMC card",)),
]


def settle(milliseconds: int = 700) -> None:
    """Let real time pass so the frame clock ticks; a widget just shown
    draws nothing until it has had a frame."""
    context = GLib.MainContext.default()
    done = []
    GLib.timeout_add(milliseconds, lambda: (done.append(True), False)[1])
    while not done:
        context.iteration(True)


def shot(widget, name: str, width: int = WIDTH, height: int = HEIGHT) -> None:
    node = None
    for _ in range(5):
        widget.queue_draw()
        settle()
        snapshot = Gtk.Snapshot()
        Gtk.WidgetPaintable.new(widget).snapshot(snapshot, width, height)
        node = snapshot.to_node()
        if node is not None:
            break
    if node is None:
        raise RuntimeError(f"{name}: nothing rendered")
    texture = widget.get_native().get_renderer().render_texture(node, None)
    texture.save_to_png(str(OUT / f"installer-{name}.png"))
    if name in HELP_SHOTS:
        texture.save_to_png(str(HELP / f"installer-{name}.png"))
    print(f"wrote docs/images/installer-{name}.png")


def run(app: InstallerApplication) -> None:
    try:
        walk(app)
    finally:
        app.quit()


def walk(app: InstallerApplication) -> None:
    Gtk.Settings.get_default().set_property("gtk-enable-animations", False)
    win = MainWindow(application=app, machines=["modelb", "bplus", "master128"],
                     scan=lambda: list(DISKS), recheck=lambda p: DISKS[0])
    win.set_default_size(WIDTH, HEIGHT)
    s = win.settings
    s.rom_tree = pathlib.Path("roms")
    s.mmb = pathlib.Path("mmc/BEEB.MMB")
    s.machine, s.password = "master128", "beeb"
    win.pages["machine"].sync_from_settings()
    win.pages["remote"].sync_from_settings()
    win.pages["contents"].refresh()
    win.present()
    settle(900)
    shot(win, "machine")
    win.next()
    shot(win, "remote")
    win.next()
    win.pages["parts"].switches["wifi"].set_active(True)
    win.pages["parts"].switches["mastersd-rom"].set_active(True)
    shot(win, "parts")
    win.next()
    win.pages["network"].connect_row.set_selected(1)
    win.pages["network"].ssid_row.set_text("Home network")
    win.pages["network"].country_row.set_text("GB")
    win.pages["network"].passphrase_row.set_text("example passphrase")
    shot(win, "network")
    win.next()
    shot(win, "contents")
    win.next()
    shot(win, "card")
    win.pages["network"].connect_row.set_selected(0)
    win.next()
    shot(win, "summary")
    win.next()
    dialog = win.confirm
    settle(600)
    shot(dialog, "confirm", 440, 220) if dialog is not None else None
    if dialog is not None:
        dialog.response("cancel")
    working = win.pages[flow.WORKING]
    working.start()
    working.set_step("write")
    working.set_fraction(0.42)
    working.add_log("writing 42%")
    win._show(flow.WORKING)
    shot(win, "working")
    working.stop()
    win.pages[flow.DONE].show(s, Outcome(True, "Card written and verified"), "")
    win._show(flow.DONE)
    shot(win, "done")
    win.destroy()


def main() -> int:
    app = InstallerApplication("com.github.pclarke.AcornPiInstaller.Shots",
                               unique=False)
    app.connect("activate", lambda a: GLib.idle_add(run, a))
    OUT.mkdir(parents=True, exist_ok=True)
    HELP.mkdir(parents=True, exist_ok=True)
    return app.run([])


if __name__ == "__main__":
    sys.exit(main())
