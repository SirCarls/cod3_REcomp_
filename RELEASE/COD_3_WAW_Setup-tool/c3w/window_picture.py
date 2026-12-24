"""[portable-1221] 2026-12-22 The picture on the setup tool's windows: title bar, taskbar and Alt+Tab.

The owner, 2026-12-21: "Make sure each application and appimage we make have their game icons from the discs." The
launcher in a game folder is one of those applications. It shows the picture that the build took from the player's own
disc and left in that folder (packaging.write_icon_files). The setup tool's window shows the same picture once a game
is built, and its own plain icon before that. No game's picture is shipped or drawn here.
"""
from __future__ import annotations

import base64
import struct
import tkinter as tk
import zlib
from pathlib import Path
from typing import Callable, List, Optional

from . import common, packaging
from .pipeline import make_icon_png


def name_this_program() -> None:
    """Windows shows a window of pythonw.exe under Python's own taskbar entry, with Python's icon, unless the program
    gives itself a name before its first window."""
    if common.IS_WINDOWS:
        try:
            import ctypes
            ctypes.windll.shell32.SetCurrentProcessExplicitAppUserModelID(common.APP_ID)
        except (AttributeError, OSError):
            pass


class WindowPicture:
    """Puts the picture of the game in the output folder on every window of this program."""

    SIZES = (64, 48, 32, 16)      # the desktop takes the one that fits the place
    OWN_ICON = "the setup tool's own icon"

    def __init__(self, root: tk.Misc, game: str = "cod3", make_photo: Optional[Callable[[bytes], object]] = None):
        self._root = root
        self._file_name = f"{game}.png"
        self._make_photo = make_photo or self._tk_photo
        self._shown: Optional[bytes] = None

    def show(self, game_folder: str) -> str:
        """Shows the picture of the game in `game_folder` and returns what is shown. Called at the start, and again
        when the output folder changes or a build ends there. A window that can't show a picture works without one."""
        picture = self._picture_in(game_folder)
        name = self._file_name if picture else self.OWN_ICON
        png = picture or make_icon_png()
        if png != self._shown:
            try:
                self._root.iconphoto(True, *[self._make_photo(sized) for sized in self._at_each_size(png)])
            except tk.TclError:
                return ""
            self._shown = png
        return name

    def _picture_in(self, game_folder: str) -> Optional[bytes]:
        if not str(game_folder).strip():
            return None
        try:
            png = (Path(game_folder) / self._file_name).read_bytes()
            packaging.Image.from_png(png)
            return png
        except (OSError, packaging.ImageError, zlib.error, struct.error):
            return None     # nothing built there yet, or a file that isn't a picture

    def _at_each_size(self, png: bytes) -> List[bytes]:
        image = packaging.Image.from_png(png)
        return [image.resized(size).to_png() for size in self.SIZES]

    def _tk_photo(self, png: bytes) -> tk.PhotoImage:
        return tk.PhotoImage(master=self._root, data=base64.b64encode(png), format="png")
