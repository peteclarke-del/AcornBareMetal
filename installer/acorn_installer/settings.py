"""What the user chose, as arguments for make_card, and whether it is valid.

Values are checked by make_card itself, so the window and the command line
refuse the same things with the same words.
"""

from __future__ import annotations

import contextlib
import dataclasses
import os
import pathlib
import tempfile
from collections.abc import Iterator

from .card import make_card

MACHINE_NAMES = {
    "modelb": "BBC Model B",
    "bplus": "BBC Model B+",
    "master128": "BBC Master 128",
    "electron": "Acorn Electron",
}


@dataclasses.dataclass
class Settings:
    machine: str | None = None
    remote: bool = True
    password: str = ""
    hostname: str = "acorn"
    wifi: bool = False
    ssid: str = ""
    passphrase: str = ""
    country: str = ""
    wifi_driver: bool = True
    rom_tree: pathlib.Path | None = None
    mmb: pathlib.Path | None = None
    use_mmb: bool = True
    use_built: bool = False
    to_image: bool = False
    image: pathlib.Path = make_card.ROOT / "build" / "acorn-card.img"
    device: str = ""

    @property
    def wifi_wanted(self) -> bool:
        """Wi-Fi is set up only for the remote display, and only on a card
        whose kernels have the driver."""
        return self.wifi and self.remote and self.wifi_driver


def to_argv(s: Settings, passphrase_file: pathlib.Path | None = None) -> list[str]:
    """The make_card command line that builds the image for these settings.
    The Wi-Fi passphrase is passed in a file, never as an argument, which
    ps would show."""
    argv = ["--no-prompt", "--image", str(s.image)]
    if s.machine:
        argv += ["--machine", s.machine]
    argv += ["--remote", "on" if s.remote else "off"]
    if s.remote:
        if s.password:
            argv += ["--remote-password", s.password]
        if s.hostname:
            argv += ["--hostname", s.hostname]
    if not s.wifi_driver:
        argv.append("--no-wifi-driver")
    elif s.wifi_wanted:
        argv += ["--wifi-ssid", s.ssid, "--wifi-country", s.country]
        if passphrase_file is not None:
            argv += ["--wifi-pass-file", str(passphrase_file)]
    if s.rom_tree is not None:
        argv += ["--rom-tree", str(s.rom_tree)]
    if not s.use_mmb:
        argv.append("--no-mmb")
    elif s.mmb is not None:
        argv += ["--mmb", str(s.mmb)]
    if s.use_built:
        argv.append("--no-build")
    return argv


@contextlib.contextmanager
def passphrase_file(s: Settings) -> Iterator[pathlib.Path | None]:
    """A private file holding the Wi-Fi passphrase for the length of a run."""
    if not s.wifi_wanted:
        yield None
        return
    folder = os.environ.get("XDG_RUNTIME_DIR") or tempfile.gettempdir()
    fd, name = tempfile.mkstemp(prefix="acorn-wifi-", dir=folder)
    path = pathlib.Path(name)
    try:
        with os.fdopen(fd, "w", encoding="utf-8") as handle:
            handle.write(s.passphrase)
        yield path
    finally:
        path.unlink(missing_ok=True)


def _refusal(args) -> str | None:
    try:
        make_card.check_settings(args)
    except make_card.CardError as exc:
        return str(exc)
    return None


def problems(s: Settings, machines: list[str]) -> dict[str, str]:
    """Field name -> what is wrong with it. Empty when the settings can be
    built. The keys are machine, password, hostname, wifi, rom_tree, mmb,
    target."""
    found: dict[str, str] = {}
    if s.machine not in machines:
        found["machine"] = ("no machine has its ROMs" if not machines
                            else "choose a machine whose ROMs are present")
    if s.remote:
        probe = make_card.parse_args([])
        probe.remote_password = s.password or None
        message = _refusal(probe)
        if message:
            found["password"] = message
        probe = make_card.parse_args([])
        probe.hostname = s.hostname or None
        message = _refusal(probe)
        if message:
            found["hostname"] = message
    if s.wifi_wanted:
        probe = make_card.parse_args([])
        probe.wifi_ssid = s.ssid or None
        probe.wifi_pass = s.passphrase or None
        probe.wifi_country = s.country or None
        if not (s.ssid and s.passphrase and s.country):
            found["wifi"] = ("Wi-Fi needs a network name, a passphrase and "
                             "a country")
        else:
            message = _refusal(probe)
            if message:
                found["wifi"] = message
    if s.rom_tree is not None and not s.rom_tree.is_dir():
        found["rom_tree"] = f"{s.rom_tree}: not a folder"
    if s.use_mmb and s.mmb is not None and not s.mmb.is_file():
        found["mmb"] = f"{s.mmb}: no such file"
    if s.to_image:
        if not str(s.image).strip() or s.image.is_dir():
            found["target"] = "choose a file to save the image as"
    elif not s.device:
        found["target"] = "choose a card to write"
    return found
