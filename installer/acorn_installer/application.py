"""GTK application lifecycle."""

from __future__ import annotations

from importlib.resources import files

from . import gtk_environment

gtk_environment.scrub_snap_environment()

import gi  # noqa: E402

gi.require_version("Gtk", "4.0")
gi.require_version("Adw", "1")
from gi.repository import Adw, Gdk, Gio, GLib, Gtk  # noqa: E402

from .branding import APPLICATION_ICON, APPLICATION_ID, APPLICATION_NAME  # noqa: E402
from .window import MainWindow  # noqa: E402


class InstallerApplication(Adw.Application):
    """Acorn Pi Installer desktop application."""

    def __init__(
        self, application_id: str = APPLICATION_ID, *, unique: bool = True
    ) -> None:
        # The interface tests pass their own id and unique=False, so that a
        # copy already running does not take their window.
        flags = Gio.ApplicationFlags.DEFAULT_FLAGS
        if not unique:
            flags |= Gio.ApplicationFlags.NON_UNIQUE
        GLib.set_application_name(APPLICATION_NAME)
        super().__init__(application_id=application_id, flags=flags)
        self.set_accels_for_action("win.quit", ["<Control>q"])
        self.set_accels_for_action("win.help", ["F1"])

    def do_startup(self) -> None:
        Adw.Application.do_startup(self)
        display = Gdk.Display.get_default()
        if display is not None:
            icons = files("acorn_installer").joinpath("data", "icons")
            Gtk.IconTheme.get_for_display(display).add_search_path(str(icons))
        Gtk.Window.set_default_icon_name(APPLICATION_ICON)

    def do_activate(self) -> None:
        window = self.get_active_window()
        if window is None:
            window = MainWindow(application=self)
        window.present()
