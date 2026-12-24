"""The last answers, kept between runs. Passwords, the Wi-Fi passphrase and
the chosen card are never saved: the card has to be chosen again each time.
Nor is the choice to skip the kernel build, which would hide a source change."""

from __future__ import annotations

import dataclasses
import json
import os
import pathlib

from .settings import Settings

REMEMBERED = ("machine", "remote", "hostname", "wifi", "ssid", "country",
              "wifi_driver", "rom_tree", "mmb", "use_mmb",
              "to_image", "image")
PATHS = ("rom_tree", "mmb", "image")


def location() -> pathlib.Path:
    base = os.environ.get("XDG_CONFIG_HOME") or os.path.expanduser("~/.config")
    return pathlib.Path(base) / "acorn-pi-installer" / "settings.json"


def load(path: pathlib.Path | None = None) -> Settings:
    """The remembered settings; the defaults when there are none or the file
    is unreadable. Values of the wrong type are ignored one by one."""
    settings = Settings()
    try:
        data = json.loads((path or location()).read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return settings
    if not isinstance(data, dict):
        return settings
    for field in dataclasses.fields(settings):
        if field.name not in REMEMBERED or field.name not in data:
            continue
        value = data[field.name]
        current = getattr(settings, field.name)
        if field.name in PATHS:
            if isinstance(value, str) and value:
                setattr(settings, field.name, pathlib.Path(value))
        elif type(value) is type(current) or (
                current is None and isinstance(value, str)):
            setattr(settings, field.name, value)
    return settings


def save(settings: Settings, path: pathlib.Path | None = None) -> None:
    data = {}
    for name in REMEMBERED:
        value = getattr(settings, name)
        data[name] = str(value) if isinstance(value, pathlib.Path) else value
    target = path or location()
    try:
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8")
    except OSError:
        pass  # a settings file that cannot be written is not worth a dialog
