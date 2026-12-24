"""A page that scrolls when the window is too small for it."""
from __future__ import annotations

import tkinter as tk
from tkinter import ttk
from typing import Optional, Tuple

from . import theme
from .page_fit import PageFit
from .scaling import px
from .scrolling import WindowScrolling


class ReadingPlace:
    """What stands at the top of a page in view, so that it still stands there after the texts wrapped anew."""

    def __init__(self, page: "ScrollFrame") -> None:
        self._page = page
        self._widget: Optional[tk.Misc] = None
        self._share = 0.0        # how much of the widget is above the edge

    def keep(self) -> None:
        """The first call counts, until forget(): a window dragged smaller changes many times."""
        top = self._page.canvas.canvasy(0)
        if self._widget is not None or top <= 0:
            return
        self._widget = self._at(self._page.inner, top)
        if self._widget is not None:
            self._share = (top - self._top_of(self._widget)) / max(1, self._widget.winfo_height())

    def restore(self) -> None:
        if self._widget is None or not self._widget.winfo_exists():
            return
        place = self._top_of(self._widget) + self._share * self._widget.winfo_height()
        self._page.canvas.yview_moveto(max(0.0, place) / self._page.page_height)

    def forget(self) -> None:
        self._widget = None

    def _top_of(self, widget) -> int:
        return widget.winfo_rooty() - self._page.inner.winfo_rooty()

    def _at(self, box, height: float):
        """The smallest part of the page at this height, or the next one below."""
        parts = [child for child in box.winfo_children() if child.winfo_ismapped()
                 and self._top_of(child) + child.winfo_height() > height]
        if not parts:
            return None
        first = min(parts, key=self._top_of)
        return self._at(first, height) or first


class ScrollFrame(ttk.Frame):
    """A frame whose content (`.inner`) is fitted to its width (page_fit.py) and scrolls when it is still too big: a vertical and
    a horizontal bar, each shown only when needed. While the window is big enough, the content stretches to fill it as
    a plain frame would. scrolling.py has the wheel, the touchpad and the keys."""
    STEP = 1                     # pixels; scrolling.py says how many to go
    RIGHT_MARGIN = 24
    WATCH_EVERY = 500            # ms
    SETTLED_AFTER = 400          # ms without another resize

    def __init__(self, parent, **kw) -> None:
        super().__init__(parent, **kw)
        self.canvas = tk.Canvas(self, highlightthickness=0, borderwidth=0, background=theme.current["bg"],
                                yscrollincrement=self.STEP, xscrollincrement=self.STEP)
        self.vbar = ttk.Scrollbar(self, orient="vertical", command=self._bar_moved)
        self.hbar = ttk.Scrollbar(self, orient="horizontal", command=self.canvas.xview)
        self.canvas.configure(yscrollcommand=self.vbar.set, xscrollcommand=self.hbar.set)
        self.canvas.grid(row=0, column=0, sticky="nsew")
        self.vbar.grid(row=0, column=1, sticky="ns")
        self.hbar.grid(row=1, column=0, sticky="ew")
        self.rowconfigure(0, weight=1)
        self.columnconfigure(0, weight=1)
        self.inner = ttk.Frame(self.canvas)
        self._window = self.canvas.create_window(0, 0, window=self.inner, anchor="nw")
        self._fit = PageFit(self.inner)
        self._place = ReadingPlace(self)
        self._busy = False
        self._last_width = 0
        self._last_need: Tuple[int, int] = (0, 0)
        self._layout_pending: Optional[str] = None
        self._needs_layout = True
        self._settling: Optional[str] = None
        self._watching: Optional[str] = None
        self.page_height = 1
        self.inner.bind("<Configure>", lambda _event: self._schedule_layout())
        self.bind("<Configure>", lambda _event: self._schedule_layout())
        self.bind("<Map>", lambda _event: self._needs_layout and self._schedule_layout())
        WindowScrolling.of(self).add_page(self.canvas, self)
        self.bind("<Destroy>", self._gone)
        self._watch()

    def moved_by_hand(self) -> None:
        """The player scrolled: from now on that place counts, also while the window is still being resized."""
        self._place.forget()

    def _bar_moved(self, *how) -> None:
        self.moved_by_hand()
        self.canvas.yview(*how)

    def _gone(self, event) -> None:
        if event.widget is self:
            for waiting in (self._watching, self._settling, self._layout_pending):
                if waiting:
                    try:
                        self.after_cancel(waiting)
                    except tk.TclError:
                        pass

    def invalidate_look(self) -> None:
        """Fonts, theme or scaling changed: remeasure cached widget paddings and text widths."""
        self._fit.measure_again()
        self._needs_layout = True
        if self.winfo_ismapped():
            self.relayout()

    def relayout(self) -> None:
        """After its content changed. (Its own frame doesn't report that: the canvas sets its size.)"""
        self._needs_layout = True
        self._schedule_layout()

    def _schedule_layout(self) -> None:
        if not self.winfo_ismapped():
            self._needs_layout = True
            return
        if self._layout_pending is None:
            self._layout_pending = self.after_idle(self._run_scheduled_layout)

    def _run_scheduled_layout(self) -> None:
        self._layout_pending = None
        self._layout()

    def height_at(self, width: int) -> int:
        """How tall the content is in a frame this wide, for a window that opens at its content's size."""
        self._fit.fit(width - self.vbar.winfo_reqwidth())
        self.update_idletasks()
        return self.inner.winfo_reqheight()

    def to_top(self) -> None:
        self._place.forget()
        self.canvas.yview_moveto(0)

    def see(self, widget) -> None:
        """Scrolls just far enough to have the widget in view, with a little room around it."""
        self.moved_by_hand()
        for axis, place, size, page_size, seen in (
                ("y", widget.winfo_rooty() - self.inner.winfo_rooty(), widget.winfo_height(),
                 self.inner.winfo_height(), self.canvas.winfo_height()),
                ("x", widget.winfo_rootx() - self.inner.winfo_rootx(), widget.winfo_width(),
                 self.inner.winfo_width(), self.canvas.winfo_width())):
            first = self.canvas.canvasy(0) if axis == "y" else self.canvas.canvasx(0)
            around = px(self.RIGHT_MARGIN)
            wanted = min(first, place - around) if place - around < first else \
                max(first, min(place - around, place + size + around - seen))
            if wanted != first:
                getattr(self.canvas, axis + "view_moveto")(max(0.0, wanted) / max(1, page_size))

    # ------------------------------------------------------------------ layout
    def _watch(self) -> None:
        """The content can come to want another size without Tk telling this frame (a label's new text). Looked at twice a
        second while in view: two numbers compared."""
        if self.winfo_ismapped() and (self.inner.winfo_reqwidth(), self.inner.winfo_reqheight()) != self._last_need:
            self._layout()
        self._watching = self.after(self.WATCH_EVERY, self._watch)

    def _layout(self) -> None:
        if self._busy or not self.winfo_ismapped():
            self._needs_layout = True
            return               # update_idletasks() below delivers this frame's own <Configure>; the loop sees the new size
        self._busy = True
        try:
            done = None
            while done != (size := (self.winfo_width(), self.winfo_height())):
                if min(size) <= 1:
                    self._needs_layout = True
                    return       # not drawn yet
                self._layout_in(*size)
                done = size
            self._needs_layout = False
        finally:
            self._busy = False

    def _layout_in(self, width: int, height: int) -> None:
        if width != self._last_width:
            self._last_width = width
            self._place.keep()
            self._settle_later()
        # Reuse cached Look measurements across same-width updates; only invalidate_look() clears them
        # on font/theme/scale changes so widget edits never recreate temporary sample Tk widgets.
        # The bar's room is always kept free, so that the texts don't wrap anew when it comes or goes.
        if self._fit.fit(width - self.vbar.winfo_reqwidth()):
            self.update_idletasks()      # passes the new sizes up from the texts through their frames
        self._show_bars(width, height)
        self._place.restore()

    def _show_bars(self, width: int, height: int) -> None:
        """Both are decided from the frame's whole size, in one go: deciding each from the canvas, which shrinks when the
        other shows, can flip them back and forth forever."""
        need_width, need_height = self._last_need = (self.inner.winfo_reqwidth(), self.inner.winfo_reqheight())
        bar_width, bar_height = self.vbar.winfo_reqwidth(), self.hbar.winfo_reqheight()
        down = need_height > height
        across = need_width > width - (bar_width if down else 0)
        if across and not down:
            down = need_height > height - bar_height
            across = need_width > width - (bar_width if down else 0)
        page_width = max(need_width, width - (bar_width if down else 0))
        page_height = max(need_height, height - (bar_height if across else 0))
        self.page_height = page_height
        self.canvas.itemconfigure(self._window, width=page_width, height=page_height)
        self.canvas.configure(scrollregion=(0, 0, page_width, page_height))
        # By whether each is gridded, not whether it is in view: the page may be hidden now.
        for bar, needed in ((self.vbar, down), (self.hbar, across)):
            if needed and not bar.winfo_manager():
                bar.grid()
            elif not needed and bar.winfo_manager():
                bar.grid_remove()
        if not down:
            self.canvas.yview_moveto(0)
        if not across:
            self.canvas.xview_moveto(0)

    def _settle_later(self) -> None:
        if self._settling:
            self.after_cancel(self._settling)
        self._settling = self.after(self.SETTLED_AFTER, self._settled)

    def _settled(self) -> None:
        self._settling = None
        if self.winfo_ismapped():
            self._place.restore()
        self._place.forget()
