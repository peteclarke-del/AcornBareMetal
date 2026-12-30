"""What the user chose, as arguments for make_card, and whether it is valid.

Values are checked by make_card itself, so the window and the command line
refuse the same things with the same words.
"""

from __future__ import annotations

import contextlib
import dataclasses
import os
import pathlib
import re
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


PI_CLOCK_NAMES = {
    "standard": "Standard",
    "mild": "Mild",
    "medium": "Medium",
    "high": "High",
}
PI_CLOCK_NEEDS = {
    "standard": "The board's own speed. Nothing is changed.",
    "mild": "A heatsink and some airflow.",
    "medium": "A fan.",
    "high": "A fan with real airflow and a 5 V 3 A supply (the official 27 W "
            "supply on a Pi 5).",
}


def pi_clock_text(step: str) -> str:
    """What a step asks of the board, for the page and the summary."""
    return PI_CLOCK_NEEDS.get(step, "")


CONTROL_EVICT_DEFAULT = 30
CONTROL_EVICT_RANGE = (5, 3600)
CONTROL_PASSWORD = re.compile(r"[!-~]{8,32}")

CASE_NAMES = {
    "none": "No case",
    "retroflag": "RetroFlag NESPi+, NESPi 4, SUPERPi, MEGAPi",
    "retroflag-gpi": "RetroFlag GPi Case",
    "geekworm-xc1": "Geekworm X-C1, NASPi",
    "argon-one": "Argon ONE (button only)",
    "pi5": "Raspberry Pi 5 fan header",
    "fan": "Plain fan on a header pin",
}


@dataclasses.dataclass
class Settings:
    machine: str | None = None
    status_bar: str = "on"
    fan_pin: str = ""
    pi_clock: str = "standard"
    pi_clock_risk: bool = False


    case: str = "none"
    remote: bool = True
    password: str = ""
    hostname: str = "acorn"
    ntp: str = ""  # "", "on" or "off"; empty leaves it to the firmware
    ntp_server: str = ""
    timezone: str = ""  # minutes east of UTC, or "uk"
    control: bool = False
    control_password: str = ""
    control_firmware: bool = False
    control_evict: int = CONTROL_EVICT_DEFAULT
    wifi: bool = False
    ssid: str = ""
    passphrase: str = ""
    country: str = ""
    parts: tuple[str, ...] = ()  # optional parts, by name
    rom_tree: pathlib.Path | None = None
    mmb: pathlib.Path | None = None
    use_mmb: bool = True
    boot_disc: pathlib.Path | None = None
    use_built: bool = False
    to_image: bool = False
    image: pathlib.Path = make_card.ROOT / "build" / "acorn-card.img"
    device: str = ""

    @property
    def wifi_wanted(self) -> bool:
        """Wi-Fi is set up only for the remote display."""
        return self.wifi and self.remote


def to_argv(s: Settings, passphrase_file: pathlib.Path | None = None,
            password_file: pathlib.Path | None = None,
            control_file: pathlib.Path | None = None) -> list[str]:
    """The make_card command line that builds the image for these settings.
    The Wi-Fi passphrase and the remote and control passwords are passed in files, never
    as arguments, which ps would show."""
    argv = ["--no-prompt", "--image", str(s.image)]
    if s.machine:
        argv += ["--machine", s.machine]
    if s.status_bar != "on":
        argv += ["--status-bar", s.status_bar]
    if s.fan_pin.strip():
        argv += ["--fan-pin", s.fan_pin.strip()]
    if s.pi_clock != "standard":
        argv += ["--pi-clock", s.pi_clock]
        if s.pi_clock_risk:
            argv += ["--pi-clock-risk-accepted"]


    if s.case != "none":
        argv += ["--case", s.case]
    argv += ["--remote", "on" if s.remote else "off"]
    if s.remote:
        if s.password and password_file is not None:
            argv += ["--remote-password-file", str(password_file)]
        if s.hostname:
            argv += ["--hostname", s.hostname]
    if s.ntp:
        argv += ["--ntp", s.ntp]
    if s.ntp_server.strip():
        argv += ["--ntp-server=" + s.ntp_server.strip()]
    if s.timezone.strip():
        argv += ["--timezone=" + s.timezone.strip()]
    if s.control and control_file is not None:
        argv += ["--control-password-file", str(control_file)]
        if s.control_firmware:
            argv.append("--control-firmware")
        if s.control_evict != CONTROL_EVICT_DEFAULT:
            argv += ["--control-evict-seconds", str(s.control_evict)]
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
    if s.boot_disc is not None:
        argv += ["--boot-disc", str(s.boot_disc)]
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


def control_password_file(s: Settings) -> contextlib.AbstractContextManager:
    """A private file holding the control port password for a run."""
    return _secret_file("acorn-control-",
                        s.control_password if s.control else None)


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
    built. The keys are machine, fan, pi_clock, password, hostname, ntp_server, timezone, control_password, control_evict, wifi, rom_tree, mmb,
    target."""
    found: dict[str, str] = {}
    if s.machine not in machines:
        found["machine"] = ("no machine has its ROMs" if not machines
                            else "choose a machine whose ROMs are present")
    pin = s.fan_pin.strip()
    if pin and not (pin.isdigit() and int(pin) in make_card.FAN_PINS):
        found["fan"] = ("the fan pin is a GPIO number: "
                        + ", ".join(str(p) for p in make_card.FAN_PINS))
    if s.pi_clock not in make_card.PI_CLOCK_STEPS:
        found["pi_clock"] = "choose one of the Pi clock steps"
    elif s.pi_clock != "standard" and not s.pi_clock_risk:
        found["pi_clock"] = ("tick the box to accept the risk of a raised "
                             "Pi clock")


    if s.case == "fan" and not pin:
        found["fan"] = "a plain fan needs its GPIO pin"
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
    probe = make_card.parse_args([])
    probe.ntp_server = s.ntp_server.strip() or None
    if _refusal(probe):
        found["ntp_server"] = "the time server is a name or address, such as pool.ntp.org"
    probe = make_card.parse_args([])
    probe.timezone = s.timezone.strip() or None
    if _refusal(probe):
        found["timezone"] = "the time zone is minutes from -720 to 840, or uk"
    if s.control:
        if not CONTROL_PASSWORD.fullmatch(s.control_password):
            found["control_password"] = (
                "the control password must be 8 to 32 letters, digits or "
                "symbols, with no spaces")
        low, high = CONTROL_EVICT_RANGE
        if not low <= s.control_evict <= high:
            found["control_evict"] = (
                f"the time must be {low} to {high} seconds")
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
    if s.boot_disc is not None:
        if not s.boot_disc.is_file():
            found["boot_disc"] = f"{s.boot_disc}: no such file"
        elif s.boot_disc.suffix.upper() not in make_card.BOOT_DISC_SUFFIXES:
            found["boot_disc"] = (f"{s.boot_disc.name}: not a disc image "
                                  "(.ssd, .dsd, .adf, .adl, .adm, .hfe or .fsd)")
    if s.use_built:
        if not all(k.is_file() for k in make_card.KERNEL_BUILT.values()):
            found["built"] = "the kernels have not been built yet"
    if s.to_image:
        if not str(s.image).strip() or s.image.is_dir():
            found["target"] = "choose a file to save the image as"
    elif not s.device:
        found["target"] = "choose a card to write"
    return found
