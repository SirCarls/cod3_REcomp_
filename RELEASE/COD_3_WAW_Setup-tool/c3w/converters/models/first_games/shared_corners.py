"""What the corners that several joints move say about where those joints are."""
from __future__ import annotations

from typing import Dict, Iterable, Tuple

from ..rotation import Vector
from .surfaces_file import Surface

SeenByBoth = Tuple[Vector, Vector]                    # one corner, as this joint and as the other joint sees it


class SharedCorners:
    """A corner that several joints move is stored once for each of them, as that joint sees it. All of these are the
    same spot of the model, so one such corner says exactly how far apart two joints are."""

    def __init__(self, surfaces: Iterable[Surface]) -> None:
        self._examples: Dict[int, Dict[int, SeenByBoth]] = {}
        for surface in surfaces:
            for corner in surface.corners:
                first = corner.ties[0]
                for other in corner.ties[1:]:
                    if other.joint != first.joint:
                        self._keep(first.joint, other.joint, (first.place, other.place))
                        self._keep(other.joint, first.joint, (other.place, first.place))

    def _keep(self, joint: int, other: int, seen: SeenByBoth) -> None:
        self._examples.setdefault(joint, {}).setdefault(other, seen)        # one corner is enough: all agree

    def with_joint(self, joint: int) -> Dict[int, SeenByBoth]:
        """The joints that share a corner with this one, each with one such corner."""
        return self._examples.get(joint, {})
