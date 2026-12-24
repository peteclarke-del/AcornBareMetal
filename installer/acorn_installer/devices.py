"""Disks the card may be written to, and the ones that are refused.

The rules are make_card's own (check_device), the ones --list shows, so the
window never offers a disk the command line would refuse.
"""

from __future__ import annotations

import dataclasses

from .card import make_card


@dataclasses.dataclass(frozen=True)
class Disk:
    path: str
    size: int
    model: str
    reasons: tuple[str, ...] = ()

    @property
    def offered(self) -> bool:
        return not self.reasons

    @property
    def size_text(self) -> str:
        return f"{self.size / 1e9:.1f} GB"

    @property
    def label(self) -> str:
        return f"{self.path}  {self.size_text}  {self.model}"


def scan(devices: list[dict] | None = None) -> list[Disk]:
    """Every whole disk. Pass lsblk's nodes to test without lsblk."""
    found = []
    for node, reasons in make_card.disks(devices):
        model = (node.get("model") or "").strip() or "unknown model"
        found.append(Disk(str(node.get("path")), int(node.get("size") or 0),
                          model, tuple(reasons)))
    return found


def offered(disks: list[Disk]) -> list[Disk]:
    return [d for d in disks if d.offered]


def refused(disks: list[Disk]) -> list[Disk]:
    return [d for d in disks if not d.offered]


def recheck(path: str, devices: list[dict] | None = None) -> Disk | None:
    """The disk as it is now, or None when it has gone or is refused."""
    for disk in scan(devices):
        if disk.path == path:
            return disk if disk.offered else None
    return None
