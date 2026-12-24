"""Numbers the games squeeze into a few bits for the graphics card."""
from __future__ import annotations

import struct
from typing import Tuple

from ..rotation import Vector


class PackedNumbers:
    @staticmethod
    def direction(word: int) -> Vector:
        """A direction of length 1: three bytes, and a fourth that makes up for what they are rounded by."""
        scale = ((word >> 24) + 192.0) / 32385.0
        return (((word & 0xFF) - 127.0) * scale, ((word >> 8 & 0xFF) - 127.0) * scale,
                ((word >> 16 & 0xFF) - 127.0) * scale)

    @staticmethod
    def place_on_picture(word: int) -> Tuple[float, float]:
        """How far across the picture and how far down: two numbers of 16 bits, the second one in the low bits."""
        down, across = struct.unpack("<2e", struct.pack("<I", word))
        return across, down
