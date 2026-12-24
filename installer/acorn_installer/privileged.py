"""How the installer asks for root: pkexec, and only for the write."""

from __future__ import annotations

import pathlib
import sys

WRITE_HELPER = pathlib.Path(__file__).resolve().parent / "write_helper.py"


def write_command(image: pathlib.Path, device: str, size: int | None = None,
                  model: str | None = None) -> list[str]:
    """The command that writes an image to a card as root. pkexec asks for
    the password; nothing else of the installer runs privileged. The size and
    model are those the person confirmed: the helper refuses a different
    disk that has since taken the same name."""
    argv = ["pkexec", sys.executable, "-I", "-B", str(WRITE_HELPER),
            "--image", str(image), "--device", device, "--progress-json"]
    if size is not None:
        argv += ["--size", str(size)]
    if model is not None:
        argv += ["--model", model]
    return argv
