"""The list a drop-down opens: wide enough for its longest choice, and never past the screen's edge."""
from __future__ import annotations

import tkinter.font as tkfont
from tkinter import ttk

from .scaling import px


class DropDownList:
    """The open list of one drop-down, fitted to its longest choice and to the screen."""
    BESIDE_THE_TEXT = 14         # the list's borders and the space around a choice
    SCROLL_BAR = 16              # only a list with more choices than it shows has one

    def __init__(self, combo: ttk.Combobox) -> None:
        self._combo = combo
        self._style = str(combo.cget("style")) or combo.winfo_class()

    @classmethod
    def of(cls, combo: ttk.Combobox) -> "DropDownList":
        """Worked out each time it opens: the field's width follows the window's."""
        if not hasattr(combo, "c3w_drop_down"):
            combo.c3w_drop_down = cls(combo)
            combo.configure(postcommand=combo.c3w_drop_down.fit)
        return combo.c3w_drop_down

    @staticmethod
    def is_open(widget) -> bool:
        """Any drop-down's: Tk gives the open one all input."""
        return any(str(window).endswith(".popdown")
                   for window in widget.tk.splitlist(widget.tk.call("grab", "current")))

    def fit(self) -> None:
        field = self._combo.winfo_width()
        wide = min(max(field, self._widest_choice()), self._combo.winfo_screenwidth())
        left = self._combo.winfo_rootx()
        shift = min(0, self._screen_right() - (left + wide))
        own = f"C3WDrop{self._combo.winfo_id()}.{self._style}"
        ttk.Style(self._combo).configure(own, postoffset=(shift, 0, wide - field, 0))
        self._combo.configure(style=own)

    def _widest_choice(self) -> int:
        choices = [str(choice) for choice in self._combo.cget("values")]
        font = tkfont.Font(root=self._combo, name="TkDefaultFont", exists=True)
        bar = px(self.SCROLL_BAR) if len(choices) > int(self._combo.cget("height")) else 0
        return max((font.measure(choice) for choice in choices), default=0) + px(self.BESIDE_THE_TEXT) + bar

    def _screen_right(self) -> int:
        """Of all the screens together: a window on the second one is past the first one's edge."""
        return max(self._combo.winfo_vrootx() + self._combo.winfo_vrootwidth(), self._combo.winfo_screenwidth())
