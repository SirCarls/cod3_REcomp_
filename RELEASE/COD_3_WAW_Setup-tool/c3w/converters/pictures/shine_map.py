"""Specular maps: pictures of how strongly a surface shines at each spot, and in which colour."""
from __future__ import annotations

import struct
from typing import Iterator, Tuple

from . import pixel_format
from .bc7_decoder import Bc7Decoder
from .picture import Picture


class ShineMap:
    """A specular map is a colour picture, most often a grey one. Black Ops also has some that keep separate numbers
    in their channels, for a way of drawing that Call of Duty 3 doesn't have: red says how dull a spot is, green is
    full and blue is empty everywhere. Taken for a colour, such a picture shines bright yellow."""

    @classmethod
    def holds_a_colour(cls, picture: Picture) -> bool:
        return any(green < 255 or blue > 0 for green, blue in cls._greens_and_blues(picture))

    @staticmethod
    def _greens_and_blues(picture: Picture) -> Iterator[Tuple[int, int]]:
        """The green and blue of the full-size level's colours, one after another. They stop being asked for at the
        first real colour, so a common specular map costs no time."""
        level, stored = picture.levels[0], picture.pixel_format
        size = stored.bytes_per_unit
        for at in range(0, len(level), size):
            if stored is pixel_format.RGBA8:
                yield level[at + 1], level[at + 2]
            elif stored is pixel_format.BC7:
                rgba = Bc7Decoder().decode_block(level[at:at + size])[0]
                yield from zip(rgba[1::4], rgba[2::4])
            else:       # BC1, BC2 and BC3 end in two colours of 5:6:5 bits, which their pixels are mixtures of
                for colour in struct.unpack_from("<HH", level, at + size - 8):
                    yield (colour >> 5 & 63) * 255 // 63, colour & 31
