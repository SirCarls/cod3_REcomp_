"""A page's big title, written as the shown game writes the titles of its own menus."""
from __future__ import annotations

import tkinter as tk
import tkinter.font as tkfont
from tkinter import ttk

from . import theme
from .fonts import FontFace
from .menu_lettering import MenuLettering
from .scaling import px
from .title_marks import MenuUnderline


class PageTitle(ttk.Frame):
    """Draws one page's title in the shown game's lettering, with its line."""
    FONT = "C3WTitle"

    AIR = 4                      # between the lines and the text below, before scaling

    def __init__(self, parent, title: str, head) -> None:
        """`head`: what the line under the title crosses from edge to edge. Buttons made in it later stay in front."""
        super().__init__(parent)
        self._title = title
        self._label = ttk.Label(self, text=title, style="Title.TLabel")
        self._label.pack(anchor="w")
        self._line = tk.Canvas(head, width=1, height=1, borderwidth=0, highlightthickness=0)
        self._underline = None
        self._capital = 0.0
        self._descent = 0
        self._label.bind("<Configure>", lambda _event: self._place_line())
        self._line.bind("<Configure>", lambda event: self._draw())

    def show(self, lettering: MenuLettering, face: FontFace) -> None:
        """Again whenever the game, its colors or the font's size may have changed."""
        self._label.configure(text=lettering.written(self._title))
        self._underline = lettering.mark if isinstance(lettering.mark, MenuUnderline) else None
        if self._underline is None:
            self._line.place_forget()
            self._label.pack_configure(pady=0)
            return
        font = tkfont.Font(root=self, name=self.FONT, exists=True)
        size = float(font.cget("size"))
        pixels = -size if size < 0 else size * self.winfo_fpixels("1p")
        self._capital = pixels * face.capital_height
        self._line.configure(height=self._underline.thickness(self._capital), background=theme.current["bg"])
        self._descent = font.metrics("descent")
        below = self._underline.depth(self._capital) + px(self.AIR) - self._descent
        self._label.pack_configure(pady=(0, max(0, round(below))))
        self.update_idletasks()
        self._place_line()
        self._draw()

    def _place_line(self) -> None:
        """Under the title's last row, when a long one takes two."""
        if self._underline is not None:
            bottom = self._label.winfo_rooty() + self._label.winfo_height() - self._line.master.winfo_rooty()
            self._line.place(x=0, relwidth=1.0, y=bottom - self._descent + self._underline.gap(self._capital))

    def _draw(self) -> None:
        self._line.delete("all")
        if self._underline is not None:
            self._underline.draw(self._line, 0, 0, self._capital)
