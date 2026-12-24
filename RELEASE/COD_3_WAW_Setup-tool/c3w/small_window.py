"""What the main window does when it gets small: how small it may be made, and how its page list and its buttons then save room."""
from __future__ import annotations

import tkinter.font as tkfont
from tkinter import ttk
from typing import Dict, Iterable

from .scaling import px
from .window_size import Area, WindowSize


class SmallestWindow:
    """Every page still fits its width here, and shows several lines beside the buttons (tests/test_small_window.py tries all).
    At 96 DPI."""
    WIDTH, HEIGHT = 600, 400

    @classmethod
    def on(cls, screen: Area) -> tuple:
        """In pixels; never more than the screen has."""
        return (min(px(cls.WIDTH), int(screen.width * WindowSize.WIDTH_SHARE)),
                min(px(cls.HEIGHT), int(screen.height * WindowSize.HEIGHT_SHARE)))


class PageList:
    """The pages' names at the window's left side: their rows stand closer together when the window is low, so that the last
    one can still be reached."""
    STYLES = {"Nav.TButton": "C3WNav", "NavSelected.TButton": "C3WNavBold"}
    SIDES, AIR = 14, 8           # around a name, at 96 DPI
    LEAST_AIR = 1

    def __init__(self, root, top_margin: ttk.Frame, lists: Dict[str, ttk.Frame]) -> None:
        self._root = root
        self._top_margin = top_margin
        self._lists = lists

    def fit(self, height: int) -> None:
        """Again after a change of the theme or the font, which gives the names their usual air."""
        rows = max(len(names.winfo_children()) for names in self._lists.values())
        air = max(px(self.LEAST_AIR), min(px(self.AIR), self._air_for(height, rows)))
        self._top_margin.configure(height=px(self.SIDES) if air == px(self.AIR) else px(self.LEAST_AIR))
        style = ttk.Style(self._root)
        for name in self.STYLES:
            style.configure(name, padding=(px(self.SIDES), air))

    def _air_for(self, height: int, rows: int) -> int:
        """Above and below each name."""
        name = max(tkfont.Font(root=self._root, name=font, exists=True).metrics("linespace") for font in self.STYLES.values())
        borders = 2 * px(3)      # what ttk's button draws around its padding
        return ((height - px(self.LEAST_AIR)) // rows - name - borders) // 2


class ActionButtons:
    """The bottom bar's buttons: large ones like a launcher's, or in a small window the usual size and no wider than their names."""
    LARGE = "Big."
    AS_ITS_NAME = -1             # ttk: at least so many letters wide

    @classmethod
    def set_small(cls, buttons: Iterable[ttk.Button], small: bool) -> None:
        for button in buttons:
            usual = str(button.cget("style")).replace(cls.LARGE, "", 1)
            button.configure(style=usual if small else cls.LARGE + usual, width=cls.AS_ITS_NAME if small else "")
