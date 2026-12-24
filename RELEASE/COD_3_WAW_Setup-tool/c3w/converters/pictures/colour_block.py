"""One 8-byte colour block of a BC1, BC2 or BC3 picture: two 5:6:5 colours and a 2-bit choice for each of 16 pixels.

Decoded the way the game decodes it (recomp/src/game/camo/block_decoder.cpp), so numbers worked out here match the
game's to the last bit."""
from __future__ import annotations

import struct
from typing import List, Tuple

Colour = Tuple[int, int, int]


class ColourBlock:
    """Decodes one 8-byte colour block of a BC1, BC2 or BC3 picture the way the game does."""

    @staticmethod
    def colours(block: bytes, four_colours_always: bool) -> List[Colour]:
        """The block's 16 colours, top row first. four_colours_always is true for BC2 and BC3, whose colour blocks
        never use BC1's three-colour form (two colours, their middle, and see-through black)."""
        first, second, choices = struct.unpack("<HHI", block)
        a, b = ColourBlock._from_565(first), ColourBlock._from_565(second)
        if four_colours_always or first > second:
            palette = [a, b, tuple((2 * a[i] + b[i]) // 3 for i in range(3)),
                       tuple((a[i] + 2 * b[i]) // 3 for i in range(3))]
        else:
            palette = [a, b, tuple((a[i] + b[i]) // 2 for i in range(3)), (0, 0, 0)]
        return [palette[(choices >> (2 * pixel)) & 3] for pixel in range(16)]

    @staticmethod
    def _from_565(packed: int) -> Colour:
        return ((packed >> 11) & 31) * 255 // 31, ((packed >> 5) & 63) * 255 // 63, (packed & 31) * 255 // 31
