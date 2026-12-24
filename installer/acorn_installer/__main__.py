"""Command-line entry point for the desktop application."""

from __future__ import annotations

import sys


def main() -> int:
    # Imported here so the package can be used without GTK.
    from .application import InstallerApplication

    return InstallerApplication().run(sys.argv)


if __name__ == "__main__":
    raise SystemExit(main())
