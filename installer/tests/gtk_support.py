"""What the window tests share: GTK loaded safely, one application, waiting.

The tests need PyGObject and a display. Without them importing this module
raises unittest.SkipTest, which skips the module, unless
ACORN_INSTALLER_REQUIRE_GTK is set: then a broken GTK install fails the run.
"""

from __future__ import annotations

import os
import tempfile
import time
import unittest
from collections.abc import Callable

REQUIRE_GTK = bool(os.environ.get("ACORN_INSTALLER_REQUIRE_GTK"))

# The window remembers its choices under XDG_CONFIG_HOME: keep the tests out
# of the real one.
_CONFIG = tempfile.TemporaryDirectory()
os.environ["XDG_CONFIG_HOME"] = _CONFIG.name

try:
    from acorn_installer.application import InstallerApplication  # isort: skip
    import gi

    gi.require_version("Gtk", "4.0")
    gi.require_version("Adw", "1")
    from gi.repository import Gdk, GLib, Gtk
except (ImportError, ValueError) as error:
    if REQUIRE_GTK:
        raise
    raise unittest.SkipTest(f"PyGObject is not installed: {error}") from error

HAVE_DISPLAY = bool(Gtk.init_check()) and Gdk.Display.get_default() is not None
if not HAVE_DISPLAY:
    if REQUIRE_GTK:
        raise RuntimeError("The window tests need a display.")
    raise unittest.SkipTest("no display")

TIMEOUT = 15.0

_application: InstallerApplication | None = None


def shared_application() -> InstallerApplication:
    """One application for the whole run."""
    global _application
    if _application is None:
        _application = InstallerApplication(
            f"com.github.pclarke.AcornPiInstaller.Test{os.getpid()}", unique=False
        )
        _application.register(None)
    return _application


def pump(condition: Callable[[], bool] | None = None,
         timeout: float = TIMEOUT) -> bool:
    """Run the main loop until condition() holds, and say whether it did."""
    context = GLib.MainContext.default()
    deadline = time.monotonic() + timeout
    while True:
        while context.pending():
            context.iteration(False)
        if condition is None or condition():
            return True
        if time.monotonic() > deadline:
            return False
        time.sleep(0.005)


def wait_until(condition: Callable[[], bool], what: str,
               timeout: float = TIMEOUT) -> None:
    if not pump(condition, timeout):
        raise AssertionError(f"Timed out waiting: {what}")


def walk(widget):
    """The widget and all its descendants."""
    yield widget
    child = widget.get_first_child()
    while child is not None:
        yield from walk(child)
        child = child.get_next_sibling()
