"""The order of the installer's pages, what each one needs before Next is
allowed, and the summary shown before writing. Free of any toolkit."""

from __future__ import annotations

import dataclasses

from . import devices
from .card import make_card
from .settings import MACHINE_NAMES, PI_CLOCK_NAMES, STATUS_BAR_NAMES, Settings, problems


from .settings import CASE_NAMES, MACHINE_NAMES, STATUS_BAR_NAMES, Settings, problems

# Pages the user fills in, in order. The summary, the working page and the
# done page follow them.
SETUP = ("machine", "remote", "control", "pi_clock", "parts", "network", "contents", "card")
SUMMARY = "summary"
WORKING = "working"
DONE = "done"
ORDER = (*SETUP, SUMMARY, WORKING, DONE)

TITLES = {
    "machine": "Machine",
    "remote": "Remote display",
    "control": "Control port",
    "pi_clock": "Pi clock",
    "parts": "Optional parts",
    "network": "Network",
    "contents": "ROMs and discs",
    "card": "Card",
    SUMMARY: "Summary",
    WORKING: "Working",
    DONE: "Done",
}

# Which problems (the keys of settings.problems) belong to which page.
OWNS = {
    "machine": ("machine", "fan"),
    "remote": ("password", "hostname"),
    "control": ("control_password", "control_evict"),
    "pi_clock": ("pi_clock",),
    "parts": (),
    "network": ("wifi", "ntp_server", "timezone"),
    "contents": ("rom_tree", "mmb", "boot_disc", "built"),
    "card": ("target",),
}


@dataclasses.dataclass(frozen=True)
class Flow:
    settings: Settings
    machines: tuple[str, ...]

    def found(self) -> dict[str, str]:
        return problems(self.settings, list(self.machines))

    def problem(self, step: str) -> str:
        """Why Next is not allowed on this page, or "" when it is. The
        summary needs every page to be valid."""
        found = self.found()
        keys = tuple(found) if step == SUMMARY else OWNS.get(step, ())
        return "\n".join(found[k] for k in keys if k in found)

    def first_invalid(self) -> str | None:
        """The earliest setup page with a problem."""
        found = self.found()
        for step in SETUP:
            if any(k in found for k in OWNS[step]):
                return step
        return None

    @staticmethod
    def title(step: str) -> str:
        return TITLES[step]

    @staticmethod
    def position(step: str) -> str:
        """"Step 2 of 8" for the setup pages and the summary."""
        steps = (*SETUP, SUMMARY)
        if step not in steps:
            return ""
        return f"Step {steps.index(step) + 1} of {len(steps)}"


def summary(s: Settings, disk: devices.Disk | None) -> list[tuple[str, str]]:
    """What the card will hold, as label and value rows. Passwords are not
    shown."""
    rows = [("Machine", MACHINE_NAMES.get(s.machine or "", s.machine or ""))]
    rows.append(("Status bar", STATUS_BAR_NAMES.get(s.status_bar, s.status_bar)))
    if s.case != "none":
        rows.append(("Case", CASE_NAMES.get(s.case, s.case)))
    if s.fan_pin.strip():
        rows.append(("Cooling fan", f"GPIO {s.fan_pin.strip()}"))
    if s.pi_clock != "standard":
        name = PI_CLOCK_NAMES.get(s.pi_clock, s.pi_clock)
        rows.append(("Pi clock", name + (", risk accepted"
                                         if s.pi_clock_risk else "")))
    if s.remote:
        rows.append(("Remote display",
                     f"on, host {s.hostname or 'acorn'}, "
                     f"password {'set' if s.password else 'not set'}"))
    else:
        rows.append(("Remote display", "off"))
    if s.control:
        text = "on, password set"
        if s.control_firmware:
            text += ", firmware commands allowed"
        text += f", quiet connections dropped after {s.control_evict} s"
        rows.append(("Control port", text))
    else:
        rows.append(("Control port", "off"))
    if s.ntp or s.ntp_server.strip() or s.timezone.strip():
        parts = []
        if s.ntp:
            parts.append(f"set from the network: {s.ntp}")
        if s.ntp_server.strip():
            parts.append(f"server {s.ntp_server.strip()}")
        if s.timezone.strip():
            parts.append(f"time zone {s.timezone.strip()}")
        rows.append(("Clock", ", ".join(parts)))
    if s.wifi_wanted:
        rows.append(("Network", f"Wi-Fi {s.ssid}, country {s.country}"))
    else:
        rows.append(("Network", "Ethernet"))
    wanted = [make_card.parts.PARTS[p].title for p in s.parts
              if p in make_card.parts.PARTS]
    rows.append(("Optional parts", ", ".join(wanted) or "none"))
    rows.append(("ROMs", str(s.rom_tree or "the repository's roms folder")))
    rows.append(("Discs", str(s.mmb or "mmc/BEEB.MMB") if s.use_mmb else "none"))
    if s.boot_disc is not None:
        rows.append(("Boot disc", str(s.boot_disc)))
    if s.use_built:
        rows.append(("Kernels", "already built, not rebuilt"))
    if s.to_image:
        rows.append(("Save as", str(s.image)))
    elif disk is not None:
        rows.append(("Write to", f"{disk.path}, {disk.size_text}, {disk.model}"))
    return rows
