"""The guide window: topics on the left, the article on the right."""

from __future__ import annotations

from importlib.resources import files

import gi

gi.require_version("Gtk", "4.0")
gi.require_version("Adw", "1")
from gi.repository import Adw, Gtk  # noqa: E402

from .help_content import HELP_TOPICS, HelpTopic  # noqa: E402


class HelpWindow(Adw.Window):
    def __init__(self, parent: Gtk.Window | None = None) -> None:
        super().__init__(title="Help", transient_for=parent, modal=False,
                         default_width=900, default_height=640)
        self._topics = Gtk.ListBox(selection_mode=Gtk.SelectionMode.SINGLE,
                                   css_classes=["navigation-sidebar"])
        self._topics.connect("row-selected", self._selected)
        for index, topic in enumerate(HELP_TOPICS):
            row = Gtk.ListBoxRow(child=Gtk.Label(
                label=topic.title, xalign=0, margin_top=10, margin_bottom=10,
                margin_start=12, margin_end=12))
            row.topic_index = index
            self._topics.append(row)
        sidebar = Gtk.ScrolledWindow(width_request=240, child=self._topics,
                                     hscrollbar_policy=Gtk.PolicyType.NEVER)
        self._article = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=16,
                                margin_top=24, margin_bottom=32,
                                margin_start=32, margin_end=32)
        article = Gtk.ScrolledWindow(hexpand=True, child=self._article,
                                     hscrollbar_policy=Gtk.PolicyType.NEVER)
        body = Gtk.Box()
        body.append(sidebar)
        body.append(Gtk.Separator(orientation=Gtk.Orientation.VERTICAL))
        body.append(article)
        view = Adw.ToolbarView(content=body)
        view.add_top_bar(Adw.HeaderBar())
        self.set_content(view)
        self._topics.select_row(self._topics.get_row_at_index(0))

    def _selected(self, _list, row) -> None:
        if row is not None:
            self.show_topic(HELP_TOPICS[row.topic_index])

    def show_topic(self, topic: HelpTopic) -> None:
        while child := self._article.get_first_child():
            self._article.remove(child)
        self._article.append(Gtk.Label(label=topic.title, xalign=0, wrap=True,
                                       css_classes=["title-1"]))
        self._article.append(Gtk.Label(label=topic.summary, xalign=0, wrap=True,
                                       css_classes=["dim-label"]))
        image = files("acorn_installer").joinpath("help_images", topic.screenshot)
        if image.is_file():
            picture = Gtk.Picture.new_for_filename(str(image))
            picture.set_can_shrink(True)
            picture.set_size_request(-1, 360)
            self._article.append(picture)
        for section in topic.sections:
            self._article.append(Gtk.Label(label=section.heading, xalign=0,
                                           css_classes=["title-3"]))
            for text in section.paragraphs:
                self._article.append(Gtk.Label(label=text, xalign=0, wrap=True,
                                               selectable=True))
