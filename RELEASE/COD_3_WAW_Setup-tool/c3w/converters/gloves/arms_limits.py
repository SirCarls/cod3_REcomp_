"""What the game's reader of arms files takes (recomp/src/game/gloves/arms_limits.h keeps the same numbers)."""
from __future__ import annotations

from typing import Iterable

from ..models.mesh import Vertex


class ArmsLimits:
    """What the game's reader of arms files takes at most."""
    MOST_SURFACES = 16
    MOST_CORNERS_A_SURFACE = 65535
    MOST_TRIANGLES_A_SURFACE = 3 * MOST_CORNERS_A_SURFACE
    MOST_JOINTS_A_CORNER = 4
    LARGEST_FILE_BYTES = 32 * 1024 * 1024
    LARGEST_PLACE = 1e4               # how far from the middle of the model anything may be
    LARGEST_UV = 1e3
    LARGEST_NORMAL = 2.0

    @staticmethod
    def within(numbers: Iterable[float], largest: float) -> bool:
        return all(abs(number) <= largest for number in numbers)      # False for a number that isn't one, too

    @classmethod
    def take(cls, corner: Vertex) -> bool:
        """Whether the corner is where the game lets one be."""
        return (cls.within(corner.position, cls.LARGEST_PLACE) and cls.within(corner.normal, cls.LARGEST_NORMAL)
                and cls.within(corner.uv, cls.LARGEST_UV))
