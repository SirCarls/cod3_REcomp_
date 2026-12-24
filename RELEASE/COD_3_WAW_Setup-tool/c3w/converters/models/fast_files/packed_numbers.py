"""Numbers the games squeeze into a few bits for the graphics card."""
from __future__ import annotations

import struct
from typing import Callable, Tuple

from ..rotation import Vector


class PackedNumbers:
    """Unpacks directions and places that the games squeeze into a few bits."""
    TEN_BITS, LARGEST_OF_TEN = 0x3FF, 511.0

    @classmethod
    def direction_in(cls, kind: str) -> Callable[[int], Vector]:
        """How a game keeps directions, by the word tables/fast_files.json has for it."""
        return {"bytes": cls.direction, "ten bits": cls.direction_of_ten_bits}[kind]

    @classmethod
    def direction_of_ten_bits(cls, word: int) -> Vector:
        """A direction of length 1 as the Xbox 360's graphics chip reads it: three numbers with a sign, of 10 bits
        each, the first one in the lowest bits."""
        across, along, up = (max(-1.0, cls._with_sign(word >> shift & cls.TEN_BITS) / cls.LARGEST_OF_TEN)
                             for shift in (0, 10, 20))                      # the lowest number counts as -1 too
        return across, along, up

    @classmethod
    def _with_sign(cls, number: int) -> int:
        return number - (cls.TEN_BITS + 1) if number > cls.LARGEST_OF_TEN else number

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
