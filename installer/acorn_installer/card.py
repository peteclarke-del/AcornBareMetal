"""The card tool the installer drives: tools/make_card.py of this checkout."""

from __future__ import annotations

import pathlib
import sys

TOOLS = pathlib.Path(__file__).resolve().parent.parent.parent / "tools"
MAKE_CARD = TOOLS / "make_card.py"

if str(TOOLS) not in sys.path:
    sys.path.insert(0, str(TOOLS))

import make_card  # noqa: E402

__all__ = ["MAKE_CARD", "TOOLS", "make_card"]
