"""The installer window."""

from __future__ import annotations

import gi

gi.require_version("Gtk", "4.0")
gi.require_version("Adw", "1")
from gi.repository import Adw, Gio, Gtk  # noqa: E402

from . import __version__  # noqa: E402
from .branding import (  # noqa: E402
    APPLICATION_ICON,
    APPLICATION_NAME,
    APPLICATION_SUBTITLE,
    HOMEPAGE,
)


class MainWindow(Adw.ApplicationWindow):
    """One window: set up the card, build it, then write it."""

    def __init__(self, **kwargs) -> None:
        super().__init__(**kwargs)
        self.set_title(APPLICATION_NAME)
        self.set_default_size(720, 820)
        self._create_actions()

        header = Adw.HeaderBar()
        header.set_title_widget(
            Adw.WindowTitle(title=APPLICATION_NAME, subtitle=APPLICATION_SUBTITLE)
        )
        menu = Gio.Menu()
        menu.append("About", "win.about")
        header.pack_end(Gtk.MenuButton(icon_name="open-menu-symbolic", menu_model=menu))

        self.stack = Gtk.Stack(transition_type=Gtk.StackTransitionType.CROSSFADE)
        self.toasts = Adw.ToastOverlay(child=self.stack)
        view = Adw.ToolbarView()
        view.add_top_bar(header)
        view.set_content(self.toasts)
        self.set_content(view)

    def _create_actions(self) -> None:
        for name, callback in (("about", self._show_about), ("quit", self.close)):
            action = Gio.SimpleAction.new(name, None)
            action.connect("activate", lambda _a, _p, cb=callback: cb())
            self.add_action(action)

    def _show_about(self) -> None:
        about = Adw.AboutWindow(
            transient_for=self,
            modal=True,
            application_name=APPLICATION_NAME,
            application_icon=APPLICATION_ICON,
            developer_name="Pete Clarke",
            version=__version__,
            comments="Builds a bootable SD card for the Acorn emulator on the "
            "Raspberry Pi.",
            website=HOMEPAGE,
            issue_url=f"{HOMEPAGE}/issues",
            developers=["Pete Clarke"],
            copyright="Copyright 2026 Pete Clarke",
            license_type=Gtk.License.GPL_3_0,
        )
        about.present()
