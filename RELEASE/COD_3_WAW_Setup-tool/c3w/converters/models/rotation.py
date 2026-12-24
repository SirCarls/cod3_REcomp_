"""A rotation in space, kept as a unit quaternion (x, y, z, w), the way Call of Duty's own files keep it."""
from __future__ import annotations

import math
from typing import Sequence, Tuple

from ..errors import ConversionError

Vector = Tuple[float, float, float]


class Rotation:
    """A rotation in space, kept as a unit quaternion (x, y, z, w)."""

    def __init__(self, x: float, y: float, z: float, w: float) -> None:
        """Any length but 0: it is made a unit quaternion."""
        length = math.sqrt(x * x + y * y + z * z + w * w)
        if not math.isfinite(length) or length < 1e-6:
            raise ConversionError("a rotation that isn't one")
        self.x, self.y, self.z, self.w = x / length, y / length, z / length, w / length

    @classmethod
    def none(cls) -> "Rotation":
        return cls(0.0, 0.0, 0.0, 1.0)

    @classmethod
    def from_axes(cls, x_axis: Sequence[float], y_axis: Sequence[float], z_axis: Sequence[float]) -> "Rotation":
        """The rotation that turns the world's axes into these three (each a unit vector)."""
        # The four components' squares follow from the matrix's diagonal; the largest is worked out first, so the
        # division is never by a number near 0.
        diagonal = (x_axis[0], y_axis[1], z_axis[2])
        squares = (1 + diagonal[0] - diagonal[1] - diagonal[2], 1 - diagonal[0] + diagonal[1] - diagonal[2],
                   1 - diagonal[0] - diagonal[1] + diagonal[2], 1 + sum(diagonal))
        largest = max(range(4), key=lambda component: squares[component])
        by_x, by_y, by_z = y_axis[2] - z_axis[1], z_axis[0] - x_axis[2], x_axis[1] - y_axis[0]
        xy, xz, yz = x_axis[1] + y_axis[0], x_axis[2] + z_axis[0], y_axis[2] + z_axis[1]
        rows = ((squares[0], xy, xz, by_x), (xy, squares[1], yz, by_y), (xz, yz, squares[2], by_z),
                (by_x, by_y, by_z, squares[3]))
        return cls(*rows[largest])

    def combined_with(self, inner: "Rotation") -> "Rotation":
        """How something is turned in the model when it is turned by `inner` inside something turned by this."""
        a, b = self, inner
        return Rotation(a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
                        a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
                        a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
                        a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z)

    def turn(self, vector: Sequence[float]) -> Vector:
        """The vector, turned by this rotation."""
        vx, vy, vz = vector
        # t = 2 (q x v); v' = v + w t + q x t
        tx = 2.0 * (self.y * vz - self.z * vy)
        ty = 2.0 * (self.z * vx - self.x * vz)
        tz = 2.0 * (self.x * vy - self.y * vx)
        return (vx + self.w * tx + self.y * tz - self.z * ty,
                vy + self.w * ty + self.z * tx - self.x * tz,
                vz + self.w * tz + self.x * ty - self.y * tx)

    def as_tuple(self) -> Tuple[float, float, float, float]:
        return self.x, self.y, self.z, self.w
