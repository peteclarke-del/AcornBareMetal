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


STATUS_BAR_NAMES = {
    "off": "Off",
    "on": "On",
    "activity": "Only on activity",
}


@dataclasses.dataclass
class Settings:
    machine: str | None = None
    status_bar: str = "off"
    fan_pin: str = ""
    remote: bool = True
    password: str = ""
    hostname: str = "acorn"
    wifi: bool = False
    ssid: str = ""
    passphrase: str = ""
    country: str = ""
    wifi_driver: bool = False
    parts: tuple[str, ...] = ()  # downloaded parts other than the Wi-Fi kernel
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


def to_argv(s: Settings, passphrase_file: pathlib.Path | None = None,
            password_file: pathlib.Path | None = None) -> list[str]:
    """The make_card command line that builds the image for these settings.
    The Wi-Fi passphrase and the remote password are passed in files, never
    as arguments, which ps would show."""
    argv = ["--no-prompt", "--image", str(s.image)]
    if s.machine:
        argv += ["--machine", s.machine]
    if s.status_bar != "off":
        argv += ["--status-bar", s.status_bar]
    if s.fan_pin.strip():
        argv += ["--fan-pin", s.fan_pin.strip()]
    argv += ["--remote", "on" if s.remote else "off"]
    if s.remote:
        if s.password and password_file is not None:
            argv += ["--remote-password-file", str(password_file)]
        if s.hostname:
            argv += ["--hostname", s.hostname]
    if not s.wifi_driver:
        argv.append("--no-wifi-driver")
    else:
        argv += ["--with", "wifi"]
        if s.wifi_wanted:
            argv += ["--wifi-ssid", s.ssid, "--wifi-country", s.country]
            if passphrase_file is not None:
                argv += ["--wifi-pass-file", str(passphrase_file)]
    for part in s.parts:
        argv += ["--with", part]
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
def _secret_file(prefix: str, text: str | None) -> Iterator[pathlib.Path | None]:
    if not text:
        yield None
        return
    folder = os.environ.get("XDG_RUNTIME_DIR") or tempfile.gettempdir()
    fd, name = tempfile.mkstemp(prefix=prefix, dir=folder)
    path = pathlib.Path(name)
    try:
        with os.fdopen(fd, "w", encoding="utf-8") as handle:
            handle.write(text)
        yield path
    finally:
        path.unlink(missing_ok=True)


def passphrase_file(s: Settings) -> contextlib.AbstractContextManager:
    """A private file holding the Wi-Fi passphrase for the length of a run."""
    return _secret_file("acorn-wifi-", s.passphrase if s.wifi_wanted else None)


def password_file(s: Settings) -> contextlib.AbstractContextManager:
    """A private file holding the remote display password for a run."""
    return _secret_file("acorn-remote-", s.password if s.remote else None)


def _refusal(args) -> str | None:
    try:
        make_card.check_settings(args)
    except make_card.CardError as exc:
        return str(exc)
    return None


def _plain(message: str) -> str:
    """make_card's wording without the names of its options."""
    for flag, words in (("--wifi-country", "the country"),
                        ("--wifi-ssid", "the network name")):
        message = message.replace(flag, words)
    return message[:1].upper() + message[1:]


def problems(s: Settings, machines: list[str]) -> dict[str, str]:
    """Field name -> what is wrong with it. Empty when the settings can be
    built. The keys are machine, fan, password, hostname, wifi, rom_tree, mmb,
    target."""
    found: dict[str, str] = {}
    if s.machine not in machines:
        found["machine"] = ("no machine has its ROMs" if not machines
                            else "choose a machine whose ROMs are present")
    pin = s.fan_pin.strip()
    if pin and not (pin.isdigit() and int(pin) in make_card.FAN_PINS):
        found["fan"] = ("the fan pin is a GPIO number: "
                        + ", ".join(str(p) for p in make_card.FAN_PINS))
    if s.remote:
        probe = make_card.parse_args([])
        probe.remote_password = s.password or None
        if _refusal(probe):
            found["password"] = ("the password must be 1 to 8 letters, "
                                 "digits or symbols, with no spaces")
        probe = make_card.parse_args([])
        probe.hostname = s.hostname or None
        if _refusal(probe):
            found["hostname"] = ("the name must be letters, digits and "
                                 "hyphens, at most 31")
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
                found["wifi"] = _plain(message)
    if s.rom_tree is not None and not s.rom_tree.is_dir():
        found["rom_tree"] = f"{s.rom_tree}: not a folder"
    if s.use_mmb and s.mmb is not None and not s.mmb.is_file():
        found["mmb"] = f"{s.mmb}: no such file"
    if s.use_built:
        built = (make_card.KERNEL_BUILT if s.wifi_driver
                 else make_card.KERNEL_BUILT_NOWIFI)
        if not all(k.is_file() for k in built.values()):
            found["built"] = "the kernels have not been built yet"
        elif s.wifi_wanted and not all(
                make_card.kernel_has_driver(k) for k in built.values()):
            found["built"] = "the kernels already built have no Wi-Fi driver"
    if s.to_image:
        if not str(s.image).strip() or s.image.is_dir():
            found["target"] = "choose a file to save the image as"
    elif not s.device:
        found["target"] = "choose a card to write"
    return found
