"""The pages the user fills in, one topic each: machine, remote display,
network, ROMs and discs, and the card.

A page edits the shared Settings and calls on_change; the window decides
whether Next is allowed from flow.Flow and shows the reason with
set_problem."""

from __future__ import annotations

import dataclasses
import pathlib
from collections.abc import Callable

import gi

gi.require_version("Gtk", "4.0")
gi.require_version("Adw", "1")
from gi.repository import Adw, Gtk  # noqa: E402

from . import parts  # noqa: E402
from .devices import Disk, offered, refused  # noqa: E402
from .parts import PartRow  # noqa: E402
from .card import make_card  # noqa: E402
from .settings import (CONTROL_EVICT_DEFAULT, CONTROL_EVICT_RANGE, MACHINE_NAMES,
                       PI_CLOCK_NAMES, STATUS_BAR_NAMES, Settings,
                       pi_clock_text)  # noqa: E402


from .settings import (CASE_NAMES, CONTROL_EVICT_DEFAULT, CONTROL_EVICT_RANGE, MACHINE_NAMES,
                       STATUS_BAR_NAMES, Settings)  # noqa: E402

NO_MACHINE = (
    "No machine has its ROMs. Put the ROM files in the roms folder of the "
    "repository, or choose another ROM folder on the ROMs and discs page."
)
MACHINE_BLURBS = {
    "modelb": "The 1981 BBC Micro with 32 KB of RAM, MOS 1.20 and BASIC II.",
    "bplus": "The BBC Micro B+ with 64 KB of RAM and shadow screen memory.",
    "master128": "The BBC Master 128 with 128 KB of RAM, MOS 3.20 and CMOS.",
    "electron": "The Acorn Electron, the cut-down home version of the Micro.",
}

Chooser = Callable[[Callable[[pathlib.Path], None]], None]


@dataclasses.dataclass
class Choosers:
    """File dialogs, supplied by the window so tests can replace them."""

    folder: Chooser | None = None
    file: Chooser | None = None
    save: Chooser | None = None


class StepPage(Adw.PreferencesPage):
    """A page with a title, an intro, and a line for what is wrong."""

    title_text = ""
    intro = ""

    def __init__(self, settings: Settings, on_change: Callable[[], None]) -> None:
        super().__init__()
        self.settings = settings
        self._on_change = on_change
        self._loading = True
        self.heading = Adw.PreferencesGroup(title=self.title_text,
                                            description=self.intro)
        self.add(self.heading)
        self.problem_label = Gtk.Label(wrap=True, xalign=0, visible=False,
                                       css_classes=["error"])
        notice = Adw.PreferencesGroup()
        notice.add(self.problem_label)
        self.build()
        self.add(notice)
        self._loading = False
        self.sync_from_settings()

    def build(self) -> None:
        raise NotImplementedError

    def sync_from_settings(self) -> None:
        """Show the settings in the widgets."""

    def refresh(self) -> None:
        """Show or hide rows to match the settings."""

    def set_problem(self, text: str) -> None:
        self.problem_label.set_label(text)
        self.problem_label.set_visible(bool(text))

    def changed(self, *_args) -> None:
        """Called by the widgets: copy them into the settings."""
        if self._loading:
            return
        self.read_widgets()
        self.refresh()
        self._on_change()

    def read_widgets(self) -> None:
        """Copy the widgets into the settings."""

    @staticmethod
    def button(label: str, callback: Callable[[], None],
               name: str = "") -> Gtk.Button:
        """A button; name is what a screen reader says when the visible text
        alone would not tell two of them apart."""
        button = Gtk.Button(label=label, valign=Gtk.Align.CENTER)
        if name:
            button.update_property([Gtk.AccessibleProperty.LABEL], [name])
        button.connect("clicked", lambda _b: callback())
        return button


class MachinePage(StepPage):
    title_text = "Machine"
    intro = "Which machine starts when the Pi boots. Only machines whose ROMs are present are listed."

    def __init__(self, settings, on_change, machines: list[str]) -> None:
        self.machines = machines
        self.radios: dict[str, Gtk.CheckButton] = {}
        self.status_choices = list(STATUS_BAR_NAMES)
        super().__init__(settings, on_change)

    def build(self) -> None:
        group = Adw.PreferencesGroup()
        first = None
        for machine in self.machines:
            radio = Gtk.CheckButton(valign=Gtk.Align.CENTER)
            if first is None:
                first = radio
            else:
                radio.set_group(first)
            radio.update_property([Gtk.AccessibleProperty.LABEL],
                                  [MACHINE_NAMES.get(machine, machine)])
            radio.connect("toggled", self.changed)
            row = Adw.ActionRow(
                title=MACHINE_NAMES.get(machine, machine),
                subtitle=MACHINE_BLURBS.get(machine, ""),
                activatable_widget=radio,
            )
            row.add_prefix(radio)
            group.add(row)
            self.radios[machine] = radio
        if not self.machines:
            row = Adw.ActionRow(title="No machine can start", subtitle=NO_MACHINE)
            row.add_prefix(Gtk.Image(icon_name="dialog-warning-symbolic"))
            group.add(row)
        self.add(group)
        screen = Adw.PreferencesGroup(title="Screen")
        self.status_row = Adw.ComboRow(
            title="Status bar",
            subtitle="A row of lights along the bottom of the screen: "
                     "power, lock keys, drives, tape and the SD card.",
            model=Gtk.StringList.new(list(STATUS_BAR_NAMES.values())))
        self.status_row.connect("notify::selected", self.changed)
        screen.add(self.status_row)
        self.add(screen)
        cooling = Adw.PreferencesGroup(title="Case and cooling")
        self.case_choices = list(CASE_NAMES)
        self.case_row = Adw.ComboRow(
            title="Case",
            subtitle="Its power button, reset button and LED are used, and "
                     "the Pi shuts down cleanly from its power switch.",
            model=Gtk.StringList.new(list(CASE_NAMES.values())))
        self.case_row.connect("notify::selected", self.changed)
        cooling.add(self.case_row)
        self.fan_row = Adw.EntryRow(title="Fan GPIO pin, blank for none")
        self.fan_row.connect("changed", self.changed)
        cooling.add(self.fan_row)
        self.add(cooling)

    def sync_from_settings(self) -> None:
        was, self._loading = self._loading, True
        radio = self.radios.get(self.settings.machine or "")
        if radio is not None:
            radio.set_active(True)
        if self.settings.status_bar in self.status_choices:
            self.status_row.set_selected(
                self.status_choices.index(self.settings.status_bar))
        self.fan_row.set_text(self.settings.fan_pin)
        if self.settings.case in self.case_choices:
            self.case_row.set_selected(
                self.case_choices.index(self.settings.case))
        self._loading = was

    def read_widgets(self) -> None:
        for machine, radio in self.radios.items():
            if radio.get_active():
                self.settings.machine = machine
        self.settings.status_bar = self.status_choices[
            self.status_row.get_selected()]
        self.settings.fan_pin = self.fan_row.get_text().strip()
        self.settings.case = self.case_choices[self.case_row.get_selected()]


class RemotePage(StepPage):
    title_text = "Remote display"
    intro = "See and use the Pi's screen from another computer over VNC."

    def build(self) -> None:
        group = Adw.PreferencesGroup()
        self.remote_row = Adw.SwitchRow(title="Remote display (VNC)")
        self.password_row = Adw.PasswordEntryRow(title="Password, 1 to 8 characters")
        self.hostname_row = Adw.EntryRow(title="Host name")
        self.remote_row.connect("notify::active", self.changed)
        self.password_row.connect("changed", self.changed)
        self.hostname_row.connect("changed", self.changed)
        for row in (self.remote_row, self.password_row, self.hostname_row):
            group.add(row)
        self.add(group)

    def sync_from_settings(self) -> None:
        was, self._loading = self._loading, True
        s = self.settings
        self.remote_row.set_active(s.remote)
        self.password_row.set_text(s.password)
        self.hostname_row.set_text(s.hostname)
        self._loading = was
        self.refresh()

    def read_widgets(self) -> None:
        s = self.settings
        s.remote = self.remote_row.get_active()
        s.password = self.password_row.get_text()
        s.hostname = self.hostname_row.get_text()

    def refresh(self) -> None:
        on = self.settings.remote
        self.password_row.set_visible(on)
        self.hostname_row.set_visible(on)


class ControlPage(StepPage):
    title_text = "Control port"
    intro = ("Let another computer run and debug the Pi over the network. "
             "Off unless you need it.")

    def build(self) -> None:
        group = Adw.PreferencesGroup()
        self.control_row = Adw.SwitchRow(title="Control port")
        self.password_row = Adw.PasswordEntryRow(
            title="Password, 8 to 32 characters")
        self.firmware_row = Adw.SwitchRow(
            title="Allow firmware commands",
            subtitle="Replaces kernels and boot files. For development cards only.")
        self.evict_row = Adw.SpinRow(
            title="Drop a quiet connection after (seconds) when the port is full",
            adjustment=Gtk.Adjustment(value=CONTROL_EVICT_DEFAULT,
                                      lower=CONTROL_EVICT_RANGE[0],
                                      upper=CONTROL_EVICT_RANGE[1],
                                      step_increment=1, page_increment=10))
        self.control_row.connect("notify::active", self.changed)
        self.password_row.connect("changed", self.changed)
        self.firmware_row.connect("notify::active", self.changed)
        self.evict_row.connect("notify::value", self.changed)
        for row in (self.control_row, self.password_row, self.firmware_row,
                    self.evict_row):
            group.add(row)
        self.add(group)

    def sync_from_settings(self) -> None:
        was, self._loading = self._loading, True
        s = self.settings
        self.control_row.set_active(s.control)
        self.password_row.set_text(s.control_password)
        self.firmware_row.set_active(s.control_firmware)
        self.evict_row.set_value(s.control_evict)
        self._loading = was
        self.refresh()

    def read_widgets(self) -> None:
        s = self.settings
        s.control = self.control_row.get_active()
        s.control_password = self.password_row.get_text()
        s.control_firmware = self.firmware_row.get_active()
        s.control_evict = int(self.evict_row.get_value())

    def refresh(self) -> None:
        on = self.settings.control
        for row in (self.password_row, self.firmware_row, self.evict_row):
            row.set_visible(on)


class PiClockPage(StepPage):
    title_text = "Pi clock"
    intro = ("Run the Pi itself faster than its rating. This is the board's "
             "own clock, not the emulated machine's CPU overclock. Standard "
             "changes nothing.")

    def build(self) -> None:
        group = Adw.PreferencesGroup()
        self.step_row = Adw.ComboRow(
            title="Pi clock",
            model=Gtk.StringList.new(list(PI_CLOCK_NAMES.values())))
        self.step_row.connect("notify::selected", self.changed)
        group.add(self.step_row)
        self.needs_row = Adw.ActionRow(title="Needs")
        group.add(self.needs_row)
        self.add(group)
        self.warning_group = Adw.PreferencesGroup()
        self.warning_label = Gtk.Label(
            label="\n\n".join(" ".join(p.split()) for p in
                             make_card.PI_CLOCK_WARNING.split("\n\n")),
            wrap=True, xalign=0,
            css_classes=["error", "title-3"])
        self.warning_group.add(self.warning_label)
        self.risk_row = Adw.SwitchRow(
            title="I accept the risk and the cost of any damage")
        self.risk_row.connect("notify::active", self.changed)
        self.warning_group.add(self.risk_row)
        self.add(self.warning_group)

    def sync_from_settings(self) -> None:
        was, self._loading = self._loading, True
        s = self.settings
        steps = list(PI_CLOCK_NAMES)
        self.step_row.set_selected(steps.index(s.pi_clock)
                                   if s.pi_clock in steps else 0)
        self.risk_row.set_active(s.pi_clock_risk)
        self._loading = was
        self.refresh()

    def read_widgets(self) -> None:
        s = self.settings
        step = list(PI_CLOCK_NAMES)[self.step_row.get_selected()]
        if step != s.pi_clock:
            s.pi_clock_risk = False
        else:
            s.pi_clock_risk = self.risk_row.get_active()
        s.pi_clock = step
        if step == "standard":
            s.pi_clock_risk = False

    def refresh(self) -> None:
        step = self.settings.pi_clock
        self.needs_row.set_subtitle(pi_clock_text(step))
        raised = step != "standard"
        self.warning_group.set_visible(raised)
        if self.risk_row.get_active() != self.settings.pi_clock_risk:
            was, self._loading = self._loading, True
            self.risk_row.set_active(self.settings.pi_clock_risk)
            self._loading = was


class PartsPage(StepPage):
    title_text = "Optional parts"
    intro = ("Parts that cannot be shipped with the emulator. Nothing is "
             "downloaded unless you switch it on; if a part cannot be made "
             "the card is built without it and the log says why.")

    def __init__(self, settings: Settings, on_change: Callable[[], None],
                 rows: list[PartRow] | None = None) -> None:
        self._rows = parts.rows() if rows is None else rows
        super().__init__(settings, on_change)

    def build(self) -> None:
        self.switches: dict[str, Adw.SwitchRow] = {}
        for row in self._rows:
            group = Adw.PreferencesGroup(title=row.title,
                                         description=row.licence)
            switch = Adw.SwitchRow(title=f"Add the {row.title}",
                                   subtitle=row.enables)
            switch.connect("notify::active", self.changed)
            source = Adw.ActionRow(title="Where it comes from",
                                   subtitle=row.source)
            source.set_subtitle_lines(0)
            group.add(switch)
            group.add(source)
            if row.missing:
                group.add(Adw.ActionRow(
                    title="Not available on this computer",
                    subtitle="Needs " + "; ".join(row.missing)))
            self.switches[row.name] = switch
            self.add(group)

    def sync_from_settings(self) -> None:
        was, self._loading = self._loading, True
        s = self.settings
        for name, switch in self.switches.items():
            switch.set_active(name in s.parts)
        self._loading = was

    def read_widgets(self) -> None:
        s = self.settings
        s.parts = tuple(n for n, sw in self.switches.items()
                        if sw.get_active())


class NetworkPage(StepPage):
    title_text = "Network"
    intro = "How the Pi reaches your network. Ethernet needs nothing more."

    def build(self) -> None:
        group = Adw.PreferencesGroup()
        self.connect_row = Adw.ComboRow(
            title="Connect with", model=Gtk.StringList.new(["Ethernet", "Wi-Fi"])
        )
        self.remote_note = Adw.ActionRow(
            title="Wi-Fi is for the remote display",
            subtitle="Turn the remote display on to set up Wi-Fi.",
        )
        self.ssid_row = Adw.EntryRow(title="Network name")
        self.passphrase_row = Adw.PasswordEntryRow(title="Passphrase")
        self.country_row = Adw.EntryRow(title="Country code, such as GB")
        self.connect_row.connect("notify::selected", self.changed)
        for row in (self.ssid_row, self.passphrase_row, self.country_row):
            row.connect("changed", self.changed)
        for row in (self.connect_row, self.remote_note,
                    self.ssid_row, self.passphrase_row, self.country_row):
            group.add(row)
        self.add(group)
        clock = Adw.PreferencesGroup(
            title="Clock",
            description="The Master 128 keeps local time. The Pi sets it from "
                        "a time server once the network is up.")
        self.ntp_row = Adw.ComboRow(
            title="Set the clock from the network",
            model=Gtk.StringList.new(["When the network is on", "Always", "Never"]))
        self.server_row = Adw.EntryRow(title="Time server, blank for pool.ntp.org")
        self.zone_row = Adw.EntryRow(title="Time zone: minutes from UTC, or uk")
        self.ntp_row.connect("notify::selected", self.changed)
        for row in (self.server_row, self.zone_row):
            row.connect("changed", self.changed)
        for row in (self.ntp_row, self.server_row, self.zone_row):
            clock.add(row)
        self.add(clock)

    def sync_from_settings(self) -> None:
        was, self._loading = self._loading, True
        s = self.settings
        self.connect_row.set_selected(1 if s.wifi else 0)
        self.ssid_row.set_text(s.ssid)
        self.passphrase_row.set_text(s.passphrase)
        self.country_row.set_text(s.country)
        self.ntp_row.set_selected({"": 0, "on": 1, "off": 2}.get(s.ntp, 0))
        self.server_row.set_text(s.ntp_server)
        self.zone_row.set_text(s.timezone)
        self._loading = was
        self.refresh()

    def read_widgets(self) -> None:
        s = self.settings
        s.wifi = self.connect_row.get_selected() == 1
        s.ssid = self.ssid_row.get_text()
        s.passphrase = self.passphrase_row.get_text()
        s.country = self.country_row.get_text()
        s.ntp = ("", "on", "off")[self.ntp_row.get_selected()]
        s.ntp_server = self.server_row.get_text()
        s.timezone = self.zone_row.get_text()

    def refresh(self) -> None:
        s = self.settings
        self.connect_row.set_visible(s.remote)
        self.remote_note.set_visible(not s.remote)
        for row in (self.ssid_row, self.passphrase_row, self.country_row):
            row.set_visible(s.remote and s.wifi)


class ContentsPage(StepPage):
    title_text = "ROMs and discs"
    intro = "What goes on the card besides the emulator. Most people press Next."

    def __init__(self, settings, on_change, choosers: Choosers,
                 default_rom_tree: pathlib.Path, default_mmb: pathlib.Path) -> None:
        self.choosers = choosers
        self.default_rom_tree = default_rom_tree
        self.default_mmb = default_mmb
        super().__init__(settings, on_change)

    def build(self) -> None:
        group = Adw.PreferencesGroup()
        self.roms_row = Adw.ActionRow(title="ROMs", subtitle_lines=1)
        self.roms_row.add_suffix(self.button("Change…", self._pick_roms, "Change ROM folder"))
        self.roms_row.add_suffix(self.button("Reset", self._reset_roms, "Use the default ROM folder"))
        self.mmb_row = Adw.ActionRow(title="MMB disc collection", subtitle_lines=1)
        self.mmb_switch = Gtk.Switch(valign=Gtk.Align.CENTER)
        self.mmb_switch.update_property([Gtk.AccessibleProperty.LABEL],
                                        ["Put the MMB disc collection on the card"])
        self.mmb_switch.connect("notify::active", self.changed)
        self.mmb_row.add_suffix(self.button("Change…", self._pick_mmb, "Change MMB file"))
        self.mmb_row.add_suffix(self.mmb_switch)
        self.boot_row = Adw.ActionRow(title="Boot disc", subtitle_lines=1)
        self.boot_row.add_suffix(self.button("Change…", self._pick_boot, "Choose a disc to boot"))
        self.boot_row.add_suffix(self.button("Clear", self._clear_boot, "Boot no disc"))
        self.built_row = Adw.SwitchRow(
            title="Use the kernels already built",
            subtitle="Skips the kernel build, which takes a while",
        )
        self.built_row.connect("notify::active", self.changed)
        for row in (self.roms_row, self.mmb_row, self.boot_row, self.built_row):
            group.add(row)
        self.add(group)

    def sync_from_settings(self) -> None:
        was, self._loading = self._loading, True
        self.mmb_switch.set_active(self.settings.use_mmb)
        self.built_row.set_active(self.settings.use_built)
        self._loading = was
        self.refresh()

    def read_widgets(self) -> None:
        self.settings.use_mmb = self.mmb_switch.get_active()
        self.settings.use_built = self.built_row.get_active()

    def refresh(self) -> None:
        s = self.settings
        self.roms_row.set_subtitle(str(s.rom_tree or self.default_rom_tree))
        self.mmb_row.set_subtitle(str(s.mmb or self.default_mmb))
        self.boot_row.set_subtitle(str(s.boot_disc or "None: the card starts at the prompt"))

    def _pick_roms(self) -> None:
        if self.choosers.folder:
            self.choosers.folder(lambda p: self._set("rom_tree", p))

    def _reset_roms(self) -> None:
        self._set("rom_tree", None)

    def _pick_mmb(self) -> None:
        if self.choosers.file:
            self.choosers.file(self._set_mmb)

    def _pick_boot(self) -> None:
        if self.choosers.file:
            self.choosers.file(lambda p: self._set("boot_disc", p))

    def _clear_boot(self) -> None:
        self._set("boot_disc", None)

    def _set_mmb(self, path: pathlib.Path) -> None:
        self.mmb_switch.set_active(True)
        self._set("mmb", path)

    def _set(self, name: str, value) -> None:
        setattr(self.settings, name, value)
        self.refresh()
        self._on_change()


class CardPage(StepPage):
    title_text = "Card"
    intro = "The SD card to write, or an image file to write later."

    def __init__(self, settings, on_change, scan: Callable[[], list[Disk]],
                 choosers: Choosers) -> None:
        self._scan = scan
        self.choosers = choosers
        self._disks: list[Disk] = []
        self._refused_rows: list[Gtk.Widget] = []
        super().__init__(settings, on_change)

    def build(self) -> None:
        group = Adw.PreferencesGroup()
        self.image_switch = Adw.SwitchRow(
            title="Save an image file instead",
            subtitle="Write it to a card later with another program",
        )
        self.image_switch.connect("notify::active", self.changed)
        self.target_row = Adw.ComboRow(title="SD card", use_subtitle=True,
                                       model=Gtk.StringList.new([]))
        self.target_row.connect("notify::selected", self.changed)
        self.target_row.add_suffix(self.button("Refresh", self.refresh_disks,
                                                   "Refresh the list of cards"))
        self.refused_row = Adw.ExpanderRow(
            title="Not offered", subtitle="Disks that cannot be written, and why"
        )
        self.image_row = Adw.ActionRow(title="Image file", subtitle_lines=1)
        self.image_row.add_suffix(self.button("Choose…", self._pick_image, "Choose the image file"))
        for row in (self.image_switch, self.target_row, self.refused_row,
                    self.image_row):
            group.add(row)
        self.add(group)
        self.refresh_disks()

    def refresh_disks(self) -> None:
        """Read the disks again, keeping the chosen one if still offered."""
        keep = self.settings.device
        self._disks = self._scan()
        card = offered(self._disks)
        was, self._loading = self._loading, True
        self.target_row.set_model(
            Gtk.StringList.new([d.label for d in card] or ["No SD card found"])
        )
        paths = [d.path for d in card]
        self.target_row.set_selected(paths.index(keep) if keep in paths else 0)
        for row in self._refused_rows:
            self.refused_row.remove(row)
        self._refused_rows = []
        for disk in refused(self._disks):
            row = Adw.ActionRow(title=disk.label, subtitle_lines=0,
                                subtitle="; ".join(disk.reasons))
            self.refused_row.add_row(row)
            self._refused_rows.append(row)
        self._loading = was
        self.settings.device = paths[self.target_row.get_selected()] if paths else ""
        self.refresh()
        if not was:
            self._on_change()

    @property
    def selected_disk(self) -> Disk | None:
        card = offered(self._disks)
        index = self.target_row.get_selected()
        return card[index] if 0 <= index < len(card) else None

    def sync_from_settings(self) -> None:
        was, self._loading = self._loading, True
        self.image_switch.set_active(self.settings.to_image)
        self._loading = was
        self.refresh()

    def read_widgets(self) -> None:
        self.settings.to_image = self.image_switch.get_active()
        disk = self.selected_disk
        self.settings.device = disk.path if disk else ""

    def refresh(self) -> None:
        image = self.settings.to_image
        self.target_row.set_visible(not image)
        self.refused_row.set_visible(not image and bool(self._refused_rows))
        self.image_row.set_visible(image)
        self.image_row.set_subtitle(str(self.settings.image))

    def _pick_image(self) -> None:
        if self.choosers.save:
            self.choosers.save(self._set_image)

    def _set_image(self, path: pathlib.Path) -> None:
        self.settings.image = path
        self.refresh()
        self._on_change()


__all__ = ["CardPage", "Choosers", "ContentsPage", "MachinePage", "PartsPage",
           "NetworkPage", "RemotePage", "StepPage"]
