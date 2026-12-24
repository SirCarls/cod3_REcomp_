"""How a camo moves. Three ways, which can be combined:

- crawl: the pattern slides across the gun;
- flip book: the camo is several pictures, its frames, shown one after another;
- glow: a second picture slides behind the pattern and shines through its gaps (animated Pack-a-Punch camos do this).

Speeds are per second of real time, so a camo moves the same at any frame rate. The limits are in SafetyLimits; the
game has the same ones and refuses a file outside them."""
from __future__ import annotations

import math
from typing import Optional, Tuple

from ..errors import ConversionError
from ..safety_limits import SafetyLimits


class GlowCrawl:
    """How a glow picture slides. It is laid over itself, the two copies multiplied, and each copy has a speed of its
    own: so the light behind the pattern changes its shape as it moves."""

    def __init__(self, first: Tuple[float, float], second: Tuple[float, float]) -> None:
        self.first = (float(first[0]), float(first[1]))         # u and v, pattern widths a second
        self.second = (float(second[0]), float(second[1]))

    @property
    def speeds(self) -> Tuple[float, float, float, float]:
        return (*self.first, *self.second)

    @property
    def moves(self) -> bool:
        return any(self.speeds)

    def describe(self) -> str:
        first, second = (f"{u:g}, {v:g}" for u, v in (self.first, self.second))
        return f"a glow sliding {first} and {second} pattern widths a second"


class CamoAnimation:
    """How a camo moves: it slides, changes its picture, or glows."""

    def __init__(self, crawl_u: float = 0.0, crawl_v: float = 0.0, frame_count: int = 0,
                 frames_per_second: float = 0.0, glow: Optional[GlowCrawl] = None) -> None:
        self.crawl_u = float(crawl_u)             # pattern widths a second; 0 = still
        self.crawl_v = float(crawl_v)
        self.frame_count = int(frame_count)       # 0 without a flip book, else 2 or more
        self.frames_per_second = float(frames_per_second)
        self.glow = glow                          # None for a camo without a glow picture
        self._check()

    @property
    def crawls(self) -> bool:
        return self.crawl_u != 0.0 or self.crawl_v != 0.0

    @property
    def is_flip_book(self) -> bool:
        return self.frame_count > 1

    @property
    def moves(self) -> bool:
        return self.crawls or self.is_flip_book or (self.glow is not None and self.glow.moves)

    def describe(self) -> str:
        parts = []
        if self.crawls:
            parts.append(f"crawls {self.crawl_u:g}, {self.crawl_v:g} pattern widths a second")
        if self.is_flip_book:
            parts.append(f"flip book of {self.frame_count} frames, {self.frames_per_second:g} a second")
        if self.glow is not None and self.glow.moves:
            parts.append(self.glow.describe())
        return "; ".join(parts) or "still"

    def _check(self) -> None:
        crawls = (self.crawl_u, self.crawl_v, *(self.glow.speeds if self.glow is not None else ()))
        for speed in (*crawls, self.frames_per_second):
            if not math.isfinite(speed):
                raise ConversionError("a speed that is not a number")
        fastest_crawl, most_frames = SafetyLimits.FASTEST_CRAWL, SafetyLimits.MOST_FRAMES
        slowest, fastest = SafetyLimits.SLOWEST_FRAMES_PER_SECOND, SafetyLimits.FASTEST_FRAMES_PER_SECOND
        if any(abs(speed) > fastest_crawl for speed in crawls):
            raise ConversionError(f"a crawl faster than {fastest_crawl:g} pattern widths a second")
        if self.frame_count == 1 or not 0 <= self.frame_count <= most_frames:
            raise ConversionError(f"a flip book of {self.frame_count} frames (2 to {most_frames} are allowed)")
        if self.is_flip_book and not slowest <= self.frames_per_second <= fastest:
            raise ConversionError(f"a flip book needs {slowest:g} to {fastest:g} frames a second")
        if not self.is_flip_book and self.frames_per_second != 0.0:
            raise ConversionError("a frame speed without a flip book")
