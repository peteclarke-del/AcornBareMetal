"""The optional parts the installer offers, read from tools/parts.py so the
window and the command line say the same things. Free of any toolkit."""

from __future__ import annotations

import dataclasses

from .card import make_card


@dataclasses.dataclass(frozen=True)
class PartRow:
    name: str
    title: str
    enables: str
    licence: str
    source: str
    missing: tuple[str, ...]


def source_text(part) -> str:
    """Where the part comes from, in words."""
    return (f"Fetched from {part.url} (version {part.version}, SHA-256 "
            f"{part.sha256[:12]}...), checked against the pinned sum, kept "
            "in your cache folder and built here.")


def rows() -> list[PartRow]:
    """Every part, with the programs it needs that this computer lacks."""
    found = []
    for part in make_card.parts.PARTS.values():
        found.append(PartRow(part.name, part.title, part.enables,
                             part.licence, source_text(part),
                             tuple(make_card.parts.missing_tools(part))))
    return found
