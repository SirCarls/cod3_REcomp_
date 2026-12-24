"""The mouse wheel, the touchpad and the keys that scroll, for a whole window at once.

Tk gives every kind of widget a wheel of its own: a closed drop-down changes its value, a list scrolls and the page under it as
well. Here one place decides instead what a turn moves: the list under the pointer when it has more than it shows,
otherwise the page. While a drop-down is open, only its list."""
from __future__ import annotations

import tkinter as tk
import weakref
from typing import Callable, Optional

from .scaling import px


class WheelTarget:
    """Something that scrolls, by its Tk name: Tk's own windows (a drop-down's list) have no Python object."""
    LISTS = frozenset({"Listbox", "Text", "Treeview"})
    LINES = 3                    # a list moves this far for one notch of the wheel
    PAGE = 90                    # and a page this many pixels, at 96 DPI

    def __init__(self, root, name: str, is_page: bool) -> None:
        self._root = root
        self.name = name
        self._step = px(self.PAGE) if is_page else self.LINES
        self._rest = 0.0         # a touchpad turns in small parts of a notch

    def has_more(self, axis: str) -> bool:
        first, last = (float(place) for place in self._root.tk.splitlist(self._root.tk.call(self.name, axis + "view")))
        return first > 0.0 or last < 1.0

    def turn(self, axis: str, notches: float) -> None:
        self._rest += notches * self._step
        whole = int(self._rest)
        self._rest -= whole
        if whole:
            self._root.tk.call(self.name, axis + "view", "scroll", whole, "units")


class WindowScrolling:
    """Decides for the whole window what a turn of the wheel or a scroll key moves."""
    OWN_WHEELS = ("TSpinbox", "TCombobox", "TScrollbar", "Scrollbar", "Listbox", "Text", "Treeview", "ComboboxListbox")
    NOTCH = 120                  # what Windows calls one notch of the wheel
    OLD_BUTTONS = {4: ("y", -1), 5: ("y", 1), 6: ("x", -1), 7: ("x", 1)}     # the wheel of Linux before Tk 9
    SHIFT = 0x1
    TAKES_THE_KEYS = frozenset({"Text", "Listbox", "Treeview", "TEntry", "Entry", "TCombobox", "TSpinbox",
                                "TRadiobutton", "ComboboxListbox"})
    TAKES_THE_PAGE_KEYS = frozenset({"Text", "Listbox", "Treeview", "ComboboxListbox"})

    def __init__(self, root) -> None:
        self._root = root
        self._pages: "weakref.WeakValueDictionary[str, object]" = weakref.WeakValueDictionary()
        self._target: Optional[WheelTarget] = None
        self._take_over_the_wheel()
        for key, places in (("<Prior>", -1), ("<Next>", 1)):
            root.bind_all(key, lambda event, places=places: self._page_key(event, places))
        for key, notches in (("<Up>", -0.5), ("<Down>", 0.5)):
            root.bind_all(key, lambda event, notches=notches: self._line_key(event, notches))
        for key, place in (("<Home>", 0.0), ("<End>", 1.0)):
            root.bind_all(key, lambda event, place=place: self._end_key(event, place))
        root.bind_all("<<TraverseIn>>", self._show_what_tab_reached, add="+")

    @classmethod
    def of(cls, widget) -> "WindowScrolling":
        """One for all windows of the program."""
        root = widget._root()
        if not hasattr(root, "c3w_scrolling"):
            root.c3w_scrolling = cls(root)
        return root.c3w_scrolling

    def add_page(self, canvas, page) -> None:
        self._pages[str(canvas)] = page

    # ------------------------------------------------------------------ wheel and touchpad
    def _take_over_the_wheel(self) -> None:
        handlers = {"<MouseWheel>": self._wheel, "<Shift-MouseWheel>": self._wheel, "<TouchpadScroll>": self._touchpad}
        for button in self.OLD_BUTTONS:
            handlers[f"<Button-{button}>"] = handlers[f"<Shift-Button-{button}>"] = self._old_wheel
        for sequence, handler in handlers.items():
            for kind in self.OWN_WHEELS:
                self._bind(lambda: self._root.bind_class(kind, sequence, lambda _event: None))
            self._bind(lambda: self._root.bind_all(sequence, handler))

    @staticmethod
    def _bind(bind: Callable[[], object]) -> None:
        try:
            bind()
        except tk.TclError:
            pass                 # an event this version of Tk doesn't have

    def _wheel(self, event) -> None:
        self.turn(event.widget, "x" if event.state & self.SHIFT else "y", -event.delta / self.NOTCH)

    def _old_wheel(self, event) -> None:
        axis, notches = self.OLD_BUTTONS[event.num]
        self.turn(event.widget, "x" if event.state & self.SHIFT else axis, notches)

    def _touchpad(self, event) -> None:
        """Tk 9: both directions in one number, in pixels."""
        across, down = (int(part) for part in
                        self._root.tk.splitlist(self._root.tk.call("tk::PreciseScrollDeltas", event.delta)))
        for axis, pixels in (("x", across), ("y", down)):
            if pixels:
                self.turn(event.widget, axis, -pixels / WheelTarget.PAGE)

    def turn(self, widget, axis: str, notches: float) -> None:
        name = self._what_scrolls(str(widget), axis)
        if name is None:
            return
        if self._target is None or self._target.name != name:
            self._target = WheelTarget(self._root, name, name in self._pages)
        if name in self._pages:
            self._pages[name].moved_by_hand()
        self._target.turn(axis, notches)

    def _what_scrolls(self, name: str, axis: str) -> Optional[str]:
        """From the widget under the pointer outwards, up to its window."""
        grabs = [str(window) for window in self._root.tk.splitlist(self._root.tk.call("grab", "current"))]
        if any(window.endswith(".popdown") and not name.startswith(window) for window in grabs):
            return None
        while name:
            for candidate in (name, *self._beside_a_bar(name)):
                if self._scrolls(candidate) and WheelTarget(self._root, candidate, False).has_more(axis):
                    return candidate
            if name == str(self._root.tk.call("winfo", "toplevel", name)):
                return None
            name = str(self._root.tk.call("winfo", "parent", name))
        return None

    def _beside_a_bar(self, name: str) -> tuple:
        """Over a scroll bar: what it belongs to."""
        if self._class(name) not in ("TScrollbar", "Scrollbar"):
            return ()
        parent = self._root.tk.call("winfo", "parent", name)
        return tuple(self._root.tk.splitlist(self._root.tk.call("winfo", "children", parent)))

    def _scrolls(self, name: str) -> bool:
        return name in self._pages or self._class(name) in WheelTarget.LISTS

    def _class(self, name: str) -> str:
        return str(self._root.tk.call("winfo", "class", name))

    # ------------------------------------------------------------------ keys
    def _page_key(self, event, places: int) -> None:
        page = self._page_of(event, self.TAKES_THE_PAGE_KEYS)
        if page is not None:
            page.moved_by_hand()
            page.canvas.yview_scroll(places, "pages")

    def _line_key(self, event, notches: float) -> None:
        page = self._page_of(event, self.TAKES_THE_KEYS)
        if page is not None:
            self.turn(page.canvas, "y", notches)

    def _end_key(self, event, place: float) -> None:
        page = self._page_of(event, self.TAKES_THE_KEYS)
        if page is not None:
            page.moved_by_hand()
            page.canvas.yview_moveto(place)

    def _show_what_tab_reached(self, event) -> None:
        page = self._page_around(str(event.widget))
        if page is not None:
            page.see(event.widget)

    def _page_of(self, event, busy_kinds: frozenset) -> Optional[object]:
        """The page a key is for, unless the widget with the focus has its own use for that key."""
        name = str(event.widget)
        if self._class(name) in busy_kinds or event.state & 0x4:              # with Ctrl it's a shortcut
            return None
        return self._page_around(name) or self._page_in(str(self._root.tk.call("winfo", "toplevel", name)))

    def _page_around(self, name: str) -> Optional[object]:
        while name and name != ".":
            if name in self._pages:
                return self._pages[name]
            name = str(self._root.tk.call("winfo", "parent", name))
        return None

    def _page_in(self, window: str) -> Optional[object]:
        """The page in view when the focus is on none of its parts."""
        for page in list(self._pages.values()):
            if page.winfo_ismapped() and str(page.winfo_toplevel()) == window:
                return page
        return None
