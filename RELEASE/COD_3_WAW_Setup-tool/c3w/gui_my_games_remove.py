"""The small window that asks which map packs to take out of a game."""
from __future__ import annotations

import tkinter as tk
from tkinter import ttk
from typing import Callable, List

from . import widgets
from .my_games.catalog import Game, MapPack
from .widgets import hint, px


class RemovePacksWindow:
    """Asks which map packs to take out, and tells the panel the answer."""

    def __init__(self, root, game: Game, packs: List[MapPack], remove: Callable[[List[MapPack]], None]) -> None:
        self._packs, self._remove = packs, remove
        self._window = widgets.dialog(root, f"{game.name}: remove map packs")
        ttk.Label(self._window, text="Which ones should go?", style="Heading.TLabel").pack(
            anchor="w", padx=px(16), pady=(px(14), px(6)))
        self._ticked = [tk.BooleanVar(self._window, False) for _ in packs]
        for pack, ticked in zip(packs, self._ticked):
            ttk.Checkbutton(self._window, text=pack.name, variable=ticked).pack(anchor="w", padx=px(20), pady=px(2))
        hint(self._window, "Only the copy in the game is deleted. Your own file stays.").pack(
            anchor="w", padx=px(16), pady=(px(8), 0))
        buttons = ttk.Frame(self._window)
        buttons.pack(fill="x", padx=px(16), pady=px(14))
        ttk.Button(buttons, text="Remove", style="Accent.TButton", command=self._answer).pack(side="right")
        ttk.Button(buttons, text="Cancel", command=self._window.destroy).pack(side="right", padx=(0, px(6)))
        self._window.bind("<Escape>", lambda _event: self._window.destroy())
        widgets.show_dialog(self._window, root)

    def _answer(self) -> None:
        chosen = [pack for pack, ticked in zip(self._packs, self._ticked) if ticked.get()]
        self._window.destroy()
        if chosen:
            self._remove(chosen)
