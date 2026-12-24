"""One picture read from a source file, in a form our own files can store."""
from __future__ import annotations

from typing import List, Optional

from ..errors import ConversionError
from .finish import Finish
from .pixel_format import PixelFormat, full_level_count
from ..safety_limits import SafetyLimits


class Picture:
    """A 2D picture: its format, its size, and its levels (the full-size one first, each half the one before).

    The full-size level is always kept. Nothing here shrinks a picture: the game gets the high-definition copy and
    decides at run time what the graphics card can hold."""

    def __init__(self, pixel_format: PixelFormat, width: int, height: int, levels: List[bytes],
                 read_as: str = "", note: str = "") -> None:
        self.pixel_format = pixel_format
        self.width = width
        self.height = height
        self.levels = levels
        self.read_as = read_as    # what the source was, for the log: "iwi 13, DXT5"
        self.note = note          # anything the player should know: "2 small levels were cut off"
        self._check()

    def _check(self) -> None:
        check_side(self.width, self.height)
        most = min(SafetyLimits.MOST_LEVELS, full_level_count(self.width, self.height))
        if not 1 <= len(self.levels) <= most:
            raise ConversionError(f"{len(self.levels)} levels for a {self.width}x{self.height} picture")
        sizes = self.pixel_format.chain(self.width, self.height, len(self.levels))
        if [len(level) for level in self.levels] != [size[2] for size in sizes]:
            raise ConversionError("a level of the wrong size")
        if sum(size[2] for size in sizes) > SafetyLimits.LARGEST_MAP_BYTES:
            raise ConversionError(f"over {SafetyLimits.LARGEST_MAP_BYTES >> 20} MB")

    finish: Optional[Finish] = None       # set for a pattern that has to be put on the gun in a way of its own

    @property
    def stored_bytes(self) -> int:
        return sum(len(level) for level in self.levels)

    def describe(self) -> str:
        return f"{self.pixel_format.name} {self.width}x{self.height}, {len(self.levels)} level(s)"


def check_side(width: int, height: int) -> None:
    """Raises ConversionError for a size no converted picture may have."""
    if width < 1 or height < 1:
        raise ConversionError(f"size {width}x{height}")
    if width > SafetyLimits.LARGEST_SIDE or height > SafetyLimits.LARGEST_SIDE:
        raise ConversionError(f"size {width}x{height}, over {SafetyLimits.LARGEST_SIDE} a side")
