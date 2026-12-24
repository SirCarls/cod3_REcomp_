"""How wide a label's or a checkbox's text runs before it wraps."""
from __future__ import annotations

from tkinter import ttk
from typing import Optional

from .scaling import px


class TextWrap:
    """ttk's checkboxes take their wrap only from their style, so each that wraps gets a style of its own, under its own."""

    OWN_STYLE = "C3WWrap"

    def __init__(self, widget) -> None:
        self._widget = widget
        self._by_style = widget.winfo_class() != "TLabel" and widget.winfo_class() != "Label"

    def limit(self) -> Optional[int]:
        """The widest the page wants this text, in pixels; None = as wide as it is."""
        if not hasattr(self._widget, "c3w_widest_text"):
            self._widget.c3w_widest_text = self.width() or None
        return self._widget.c3w_widest_text

    def set_limit(self, widest: float) -> None:
        """`widest`: at 96 DPI."""
        self._widget.c3w_widest_text = px(widest)
        self.set_width(px(widest))

    def width(self) -> int:
        """0: it doesn't wrap."""
        if self._by_style:
            value = ttk.Style(self._widget).lookup(self._style(), "wraplength")
        else:
            value = self._widget.cget("wraplength")
        try:
            return int(float(str(value) or 0))
        except ValueError:
            return 0

    def set_width(self, width: int) -> bool:
        """Whether that is another width than before."""
        if width == self.width():
            return False
        if self._by_style:
            ttk.Style(self._widget).configure(self._own_style(), wraplength=width)
        else:
            self._widget.configure(wraplength=width)
        return True

    @classmethod
    def page_style(cls, widget) -> str:
        """The style its page gave it, without the one of its own."""
        style = str(widget.cget("style")) or widget.winfo_class()
        return style.split(".", 1)[1] if style.startswith(cls.OWN_STYLE) else style

    def _style(self) -> str:
        return str(self._widget.cget("style")) or self._widget.winfo_class()

    def _own_style(self) -> str:
        own = f"{self.OWN_STYLE}{self._widget.winfo_id()}."
        style = self._style()
        if not style.startswith(own):
            style = own + style
            self._widget.configure(style=style)
        return style
