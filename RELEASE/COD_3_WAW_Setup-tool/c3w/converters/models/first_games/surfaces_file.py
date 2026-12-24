"""Reads xmodelsurfs/<skin>: the triangles of a model.

A corner is not stored where it is in the model, but where it is as seen from the joint that moves it. A corner that
several joints move is stored once for each of them."""
from __future__ import annotations

from typing import List, NamedTuple, Tuple

from ...byte_stream import ByteStream
from ...errors import ConversionError
from ...safety_limits import SafetyLimits
from ..rotation import Vector
from .file_version import FileVersion


class Tie(NamedTuple):
    """A corner as one of its joints sees it."""
    joint: int
    place: Vector
    share: float


class Corner(NamedTuple):
    """One corner of a triangle, as seen from the joints that move it."""
    ties: List[Tie]                                   # the first joint's comes first
    normal: Vector                                    # as the first joint sees it
    uv: Tuple[float, float]


class Surface(NamedTuple):
    """The corners and triangles that one material is on."""
    corners: List[Corner]
    triangles: List[Tuple[int, int, int]]


class SurfacesFile:
    """Reads xmodelsurfs/<skin>: the triangles of a model."""
    MANY_JOINTS = 0xFFFF                              # in place of a joint's number: each corner names its own
    FIRST_SHARE, OTHER_SHARE = 256.0, 65536.0         # what a whole share is in Call of Duty 2

    def __init__(self, data: bytes) -> None:
        self._stream = ByteStream(data, "an xmodelsurfs file")
        version = FileVersion.read(self._stream, "an xmodelsurfs file")
        read = self._first_game_surface if version == FileVersion.FIRST_GAME else self._second_game_surface
        self.surfaces: List[Surface] = [read() for _ in range(self._stream.number("H"))]

    def _first_game_surface(self) -> Surface:
        """Strips, corners, then the other joints of the corners that have several."""
        stream = self._stream
        _drawn_as, corner_count, triangle_count, strip_count, joint = stream.take("B4H")
        many = joint == self.MANY_JOINTS
        if many:
            stream.skip(4)                            # how many ties follow, and how many corners have only one
        triangles = [triangle for _ in range(strip_count) for triangle in self._strip()]
        if len(triangles) != triangle_count:
            raise ConversionError(f"{len(triangles)} triangles where the file says {triangle_count}")
        corners, others = [], []
        for _ in range(corner_count):
            numbers = stream.take("5f")               # normal, uv
            other_count, own = stream.take("2H") if many else (0, joint)
            place = stream.take("3f")
            share = stream.number("f") if other_count else 1.0
            corners.append(Corner([Tie(own, place, share)], numbers[:3], numbers[3:]))
            others.append(other_count)
        for corner, other_count in zip(corners, others):
            for _ in range(other_count):
                other, *place, share = stream.take("H4f")
                corner.ties.append(Tie(other, tuple(place), share))
        return Surface(corners, triangles)

    def _strip(self) -> List[Tuple[int, int, int]]:
        """Every corner after the second makes a triangle with the two before it, every other one the other way
        round. Triangles that use a corner twice only join two strips."""
        numbers = self._stream.take(f"{self._stream.number('B')}H")
        triangles = []
        for at in range(len(numbers) - 2):
            a, b, c = numbers[at:at + 3]
            if a != b and b != c and a != c:
                triangles.append((a, b, c) if at % 2 == 0 else (b, a, c))
        return triangles

    def _second_game_surface(self) -> Surface:
        """Corners with all their joints, then plain triangles."""
        stream = self._stream
        _drawn_as, corner_count, triangle_count, joint = stream.take("B3H")
        many = joint == self.MANY_JOINTS
        if many:
            stream.skip(2)                            # how many ties beyond the first there are
        corners = []
        for _ in range(corner_count):
            numbers = stream.take("3f4B2f6f")         # normal, colour, uv, the picture's two directions
            other_count, own = stream.take("BH") if many else (0, joint)
            place = stream.take("3f")
            ties = [Tie(own, place, stream.number("B") / self.FIRST_SHARE if other_count else 1.0)]
            for _ in range(other_count):
                other, *place, share = stream.take("H3fH")
                ties.append(Tie(other, tuple(place), share / self.OTHER_SHARE))
            corners.append(Corner(ties, numbers[:3], numbers[7:9]))
        numbers = stream.take(f"{3 * triangle_count}H")
        return Surface(corners, [numbers[at:at + 3] for at in range(0, len(numbers), 3)])

    def check(self, joint_count: int) -> None:
        """Refuses corners tied to joints the bones file doesn't have."""
        if sum(len(surface.corners) for surface in self.surfaces) > SafetyLimits.MOST_MODEL_CORNERS:
            raise ConversionError("more corners than a model has")
        for surface in self.surfaces:
            for corner in surface.corners:
                if any(tie.joint >= joint_count for tie in corner.ties):
                    raise ConversionError("a corner tied to a joint that isn't there")
