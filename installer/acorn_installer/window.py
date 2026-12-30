"""The installer window: a short sequence of pages, one topic each, with Back
and Next, then the work and its result."""

from __future__ import annotations

import pathlib
import threading
from collections.abc import Callable

import gi

gi.require_version("Gtk", "4.0")
gi.require_version("Adw", "1")
from gi.repository import Adw, Gdk, Gio, GLib, Gtk  # noqa: E402

from . import __version__, devices, flow, job, memory, steps  # noqa: E402
from .branding import (  # noqa: E402
    APPLICATION_ICON,
    APPLICATION_NAME,
    APPLICATION_SUBTITLE,
    HOMEPAGE,
)
from .card import make_card  # noqa: E402
from .help_view import HelpWindow  # noqa: E402
from .run import Outcome, Run  # noqa: E402
from .run_pages import DonePage, SummaryPage, WorkingPage  # noqa: E402
from .settings import Settings  # noqa: E402


class MainWindow(Adw.ApplicationWindow):
    """Machine, remote display, network, ROMs and discs, card, summary, then
    working and done. Back and Next move between them; Next stays off until
    the page is valid, and says why."""

    def __init__(
        self,
        *,
        machines: list[str] | None = None,
        scan: Callable[[], list[devices.Disk]] | None = None,
        recheck: Callable[[str], devices.Disk | None] = devices.recheck,
        make_run: Callable[[Settings, devices.Disk | None], Run] = Run,
        settings_path: pathlib.Path | None = None,
        **kwargs,
    ) -> None:
        super().__init__(**kwargs)
        if machines is None:
            machines = make_card.available_machines(make_card.parse_args([]))
        self._settings_path = settings_path or memory.location()
        self.settings = memory.load(self._settings_path)
        if machines and self.settings.machine not in machines:
            self.settings.machine = machines[0]
        self.flow = flow.Flow(self.settings, tuple(machines))
        self._recheck = recheck
        self._make_run = make_run
        self._run: Run | None = None
        self.step = flow.SETUP[0]
        self.confirm: Adw.MessageDialog | None = None
        self.set_title(APPLICATION_NAME)
        self.set_default_size(720, 820)
        self._create_actions()

        self.title = Adw.WindowTitle(title=APPLICATION_NAME,
                                     subtitle=APPLICATION_SUBTITLE)
        header = Adw.HeaderBar(title_widget=self.title)
        menu = Gio.Menu()
        menu.append("Help", "win.help")
        menu.append("About", "win.about")
        header.pack_end(Gtk.MenuButton(icon_name="open-menu-symbolic", menu_model=menu))

        scan = scan or devices.scan
        pick = self._chooser
        choosers = steps.Choosers(folder=lambda d: pick("select_folder", d),
                                  file=lambda d: pick("open", d),
                                  save=lambda d: pick("save", d))
        self.pages: dict[str, Gtk.Widget] = {
            "machine": steps.MachinePage(self.settings, self._changed, machines),
            "remote": steps.RemotePage(self.settings, self._changed),
            "control": steps.ControlPage(self.settings, self._changed),
            "pi_clock": steps.PiClockPage(self.settings, self._changed),
            "parts": steps.PartsPage(self.settings, self._changed),
            "network": steps.NetworkPage(self.settings, self._changed),
            "contents": steps.ContentsPage(self.settings, self._changed, choosers,
                                           make_card.ROM_TREE, make_card.MMB_DEFAULT),
            "card": steps.CardPage(self.settings, self._changed, scan, choosers),
            flow.SUMMARY: SummaryPage(),
            flow.WORKING: WorkingPage(self._cancel),
            flow.DONE: DonePage(),
        }
        self.nav = Adw.NavigationView(pop_on_escape=False)
        self.nav_pages: dict[str, Adw.NavigationPage] = {}
        for tag, widget in self.pages.items():
            page = Adw.NavigationPage(child=widget, tag=tag,
                                      title=self.flow.title(tag))
            self.nav_pages[tag] = page
            self.nav.add(page)
        self.nav.connect("popped", self._popped)

        self.back_button = Gtk.Button(label="_Back", use_underline=True)
        self.next_button = Gtk.Button(label="Next",
                                      css_classes=["suggested-action"])
        self.back_button.connect("clicked", lambda _b: self.back())
        self.next_button.connect("clicked", lambda _b: self.next())
        self.bar = Gtk.ActionBar()
        self.bar.pack_start(self.back_button)
        self.bar.pack_end(self.next_button)

        self.toasts = Adw.ToastOverlay(child=self.nav)
        view = Adw.ToolbarView()
        view.add_top_bar(header)
        view.set_content(self.toasts)
        view.add_bottom_bar(self.bar)
        self.set_content(view)

        keys = Gtk.EventControllerKey(propagation_phase=Gtk.PropagationPhase.CAPTURE)
        keys.connect("key-pressed", self._key)
        self.add_controller(keys)
        self.connect("close-request", self._close_requested)
        self._show(self.step)

    # Navigation

    def _show(self, step: str) -> None:
        """Make step the visible page; the pages before it stay behind it."""
        self.step = step
        if step in (flow.WORKING, flow.DONE):
            tags = [step]
        else:
            tags = list(flow.ORDER[: flow.ORDER.index(step) + 1])
        if step == flow.SUMMARY:
            self.pages[step].show(self.settings, self.pages["card"].selected_disk)
        self.nav.replace_with_tags(tags)
        self._update()

    def _popped(self, _nav, page) -> None:
        tag = self.nav.get_visible_page_tag()
        if tag and tag != self.step:
            self.step = tag
            self._update()

    def _changed(self) -> None:
        # The Wi-Fi rows depend on answers given on other pages.
        self.pages["network"].refresh()
        self._update()

    def _update(self) -> None:
        step = self.step
        problem = self.flow.problem(step) if step in (*flow.SETUP, flow.SUMMARY) else ""
        page = self.pages[step]
        if hasattr(page, "set_problem"):
            page.set_problem(problem)
        position = self.flow.position(step)
        self.title.set_subtitle(
            f"{position}: {self.flow.title(step)}" if position
            else self.flow.title(step))
        working = step == flow.WORKING
        done = step == flow.DONE
        self.bar.set_visible(not working)
        self.back_button.set_label("Make another" if done else "Back")
        self.back_button.set_sensitive(done or step != flow.SETUP[0])
        if done:
            self.next_button.set_label("Close")
        elif step == flow.SUMMARY:
            self.next_button.set_label(
                "Save image" if self.settings.to_image else "Write card")
        else:
            self.next_button.set_label("Next")
        self.next_button.set_sensitive(done or not problem)

    def back(self) -> None:
        step = self.step
        if step == flow.DONE:
            self.pages["card"].refresh_disks()
            self._show(flow.SETUP[0])
        elif step in (flow.WORKING, flow.SETUP[0]):
            return
        else:
            self._show(flow.ORDER[flow.ORDER.index(step) - 1])

    def next(self) -> None:
        step = self.step
        if step == flow.DONE:
            self.close()
        elif step == flow.WORKING or self.flow.problem(step):
            return
        elif step == flow.SUMMARY:
            self._confirm_and_start()
        else:
            self._show(flow.ORDER[flow.ORDER.index(step) + 1])

    def _popover_has_focus(self) -> bool:
        """True while a drop-down list or similar is open: Escape closes it
        and must not also go back a page."""
        widget = self.get_focus()
        while widget is not None:
            if isinstance(widget, Gtk.Popover):
                return True
            widget = widget.get_parent()
        return False

    def _key(self, _controller, keyval, _code, _state) -> bool:
        if self.confirm is not None or self._popover_has_focus():
            return False
        if keyval == Gdk.KEY_Escape and self.back_button.get_sensitive() \
                and self.bar.get_visible():
            self.back()
            return True
        if keyval in (Gdk.KEY_Return, Gdk.KEY_KP_Enter) \
                and self.next_button.get_sensitive() and self.bar.get_visible():
            if isinstance(self.get_focus(), Gtk.Button):
                return False
            self.next()
            return True
        return False

    # Writing

    def _confirm_and_start(self) -> None:
        disk = self.pages["card"].selected_disk
        if self.settings.to_image:
            self._start(None)
            return
        if disk is None or self._recheck(disk.path) is None:
            self.pages["card"].refresh_disks()
            self._show("card")
            self.toasts.add_toast(Adw.Toast(
                title="That card is no longer available. Choose it again."))
            return
        dialog = Adw.MessageDialog.new(
            self, f"Erase {disk.path}?",
            f"{disk.size_text}, {disk.model}. Everything on it will be erased.")
        dialog.add_response("cancel", "Cancel")
        dialog.add_response("write", "Erase and write")
        dialog.set_response_appearance("write", Adw.ResponseAppearance.DESTRUCTIVE)
        dialog.set_default_response("cancel")
        dialog.set_close_response("cancel")
        self.confirm = dialog

        def answered(_dialog, response: str) -> None:
            self.confirm = None
            if response == "write":
                self._start(disk)

        dialog.connect("response", answered)
        dialog.present()

    def _start(self, disk: devices.Disk | None) -> None:
        working: WorkingPage = self.pages[flow.WORKING]
        memory.save(self.settings, self._settings_path)
        working.start()
        self._run = self._make_run(self.settings, disk)
        self._show(flow.WORKING)
        run = self._run

        def on_event(event: job.Event) -> None:
            GLib.idle_add(self._event, event)

        def work() -> None:
            try:
                outcome = run.execute(on_event)
            except Exception as exc:  # report it on the done page
                outcome = Outcome(False, "The run failed", str(exc))
            GLib.idle_add(self._finished, outcome)

        threading.Thread(target=work, daemon=True).start()

    def _event(self, event: job.Event) -> bool:
        working: WorkingPage = self.pages[flow.WORKING]
        if event.kind == "step":
            working.set_step(str(event.value))
        elif event.kind == "fraction":
            working.set_fraction(float(event.value))
        else:
            working.add_log(str(event.value))
        return False

    def _finished(self, outcome) -> bool:
        working: WorkingPage = self.pages[flow.WORKING]
        working.stop()
        self.pages[flow.DONE].show(self.settings, outcome, working.log_text())
        self._run = None
        self._show(flow.DONE)
        return False

    def _cancel(self) -> None:
        if self._run is not None and not self._run.cancel():
            self.toasts.add_toast(Adw.Toast(
                title="The card is being written. Do not remove it."))

    def _close_requested(self, _window) -> bool:
        run = self._run
        if run is None:
            return False
        if run.writing:
            self.toasts.add_toast(Adw.Toast(
                title="The card is being written. Wait until it finishes."))
            return True
        run.cancel()
        run.discard()
        return False

    # Files

    def _chooser(self, method: str, done: Callable[[pathlib.Path], None]) -> None:
        dialog = Gtk.FileDialog()

        def finished(source, result) -> None:
            try:
                chosen = getattr(source, f"{method}_finish")(result)
            except Exception:  # the dialog was dismissed
                return
            if chosen is not None and chosen.get_path():
                done(pathlib.Path(chosen.get_path()))

        getattr(dialog, method)(self, None, finished)

    # Menu

    def _create_actions(self) -> None:
        for name, callback in (("help", self._show_help), ("about", self._show_about),
                               ("quit", self.close)):
            action = Gio.SimpleAction.new(name, None)
            action.connect("activate", lambda _a, _p, cb=callback: cb())
            self.add_action(action)

    def _show_help(self) -> None:
        HelpWindow(self).present()

    def _show_about(self) -> None:
        about = Adw.AboutWindow(
            transient_for=self,
            modal=True,
            application_name=APPLICATION_NAME,
            application_icon=APPLICATION_ICON,
            developer_name="Pete Clarke",
            version=__version__,
            comments="Builds a bootable SD card for the Acorn emulator on the "
            "Raspberry Pi.",
            website=HOMEPAGE,
            issue_url=f"{HOMEPAGE}/issues",
            developers=["Pete Clarke"],
            copyright="Copyright 2026 Pete Clarke",
            license_type=Gtk.License.GPL_3_0,
        )
        about.present()
