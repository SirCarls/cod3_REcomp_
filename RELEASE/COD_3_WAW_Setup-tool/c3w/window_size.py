"""The size the main window opens at: the one it had last time, or the one its pages need, but never more than the screen has."""
from __future__ import annotations

import re
import subprocess
from typing import NamedTuple, Optional, Tuple

from .common import IS_WINDOWS
from .scaling import ui_scale


class Area(NamedTuple):
    """A rectangle on the desktop."""
    left: int
    top: int
    width: int
    height: int

    def holds(self, x: int, y: int) -> bool:
        return self.left <= x < self.left + self.width and self.top <= y < self.top + self.height


class Screens:
    """Tk on Linux calls all monitors together one screen; a window opens on the one the pointer is on."""
    LIST = ("xrandr", "--listmonitors")
    MONITOR = re.compile(r"(\d+)/\d+x(\d+)/\d+\+(\d+)\+(\d+)")       # "1920/527x1080/296+2560+0": mm after each slash
    PATIENCE = 2                 # seconds

    @classmethod
    def under_the_pointer(cls, root) -> Area:
        whole = Area(0, 0, root.winfo_screenwidth(), root.winfo_screenheight())
        if IS_WINDOWS:
            return whole         # there it is the main monitor alone
        x, y = root.winfo_pointerxy()
        return next((area for area in cls._monitors() if area.holds(x, y)), whole)

    @classmethod
    def _monitors(cls) -> list:
        try:
            said = subprocess.run(cls.LIST, capture_output=True, text=True, timeout=cls.PATIENCE).stdout
        except (OSError, subprocess.SubprocessError):
            return []
        return cls.read(said)

    @classmethod
    def read(cls, said: str) -> list:
        return [Area(int(left), int(top), int(width), int(height))
                for width, height, left, top in cls.MONITOR.findall(said)]


class WindowSize:
    """Reads, checks and saves the size the main window opens at."""
    SETTING, SCALE_SETTING = "ui_geometry", "ui_geometry_scale"
    WIDTH_SHARE, HEIGHT_SHARE = 0.95, 0.88      # of the screen: the rest is for panels and the window's own frame

    @classmethod
    def saved(cls, settings: dict) -> Optional[Tuple[int, int]]:
        """In today's pixels: the desktop's scaling may have been another one then."""
        try:
            width, height = (int(side) for side in str(settings.get(cls.SETTING) or "").lower().split("x", 1))
            then = float(settings.get(cls.SCALE_SETTING) or ui_scale())
        except (TypeError, ValueError):
            return None
        if then <= 0:
            return None
        return round(width * ui_scale() / then), round(height * ui_scale() / then)

    @classmethod
    def to_save(cls, width: int, height: int) -> dict:
        return {cls.SETTING: f"{width}x{height}", cls.SCALE_SETTING: ui_scale()}

    @classmethod
    def that_fits(cls, wanted: Tuple[int, int], screen: Area) -> str:
        """As Tk takes it."""
        return (f"{min(wanted[0], int(screen.width * cls.WIDTH_SHARE))}x"
                f"{min(wanted[1], int(screen.height * cls.HEIGHT_SHARE))}")
