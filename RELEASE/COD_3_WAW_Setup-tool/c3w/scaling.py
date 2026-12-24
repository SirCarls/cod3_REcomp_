"""The desktop's text scale. Pixel sizes in the window's layout (paddings, wrap widths) go through px()."""
from __future__ import annotations


class DesktopScale:
    """The desktop's text scale, kept in one place for the whole window."""
    factor = 1.0                 # 1.0 = 96 DPI; set before the window is made


def set_scale(scale: float) -> None:
    DesktopScale.factor = scale


def ui_scale() -> float:
    return DesktopScale.factor


def px(size: float) -> int:
    return int(round(size * DesktopScale.factor))
