"""Command-line entry point for the desktop application."""

from __future__ import annotations

import os
import sys


def main() -> int:
    # Imported here so the package can be used without GTK.
    from .application import InstallerApplication
    from .card import make_card

    # The card tool finds its ROM and asset lists relative to the repository,
    # and a desktop entry starts the program in the home folder.
    os.chdir(make_card.ROOT)

    return InstallerApplication().run(sys.argv)


if __name__ == "__main__":
    raise SystemExit(main())
