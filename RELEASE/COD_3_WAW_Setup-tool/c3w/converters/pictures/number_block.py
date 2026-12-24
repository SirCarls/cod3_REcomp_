"""One 8-byte number block of a block-compressed picture: one number (0 to 255) for each of 16 pixels.

A BC3 block keeps its alpha in one, a BC5 block each of its two channels. Decoded the way the game decodes it
(recomp/src/game/camo/block_decoder.cpp)."""
from __future__ import annotations

from typing import List


class NumberBlock:
    """Decodes one 8-byte number block of a BC3 or BC5 picture the way the game does."""

    @staticmethod
    def numbers(block: bytes) -> List[int]:
        """The block's 16 numbers, top row first: each is one of its two end numbers or a step between them."""
        first, second = block[0], block[1]
        choices = int.from_bytes(block[2:8], "little")
        if first > second:
            steps = [first, second, *(((7 - step) * first + step * second) // 7 for step in range(1, 7))]
        else:
            steps = [first, second, *(((5 - step) * first + step * second) // 5 for step in range(1, 5)), 0, 255]
        return [steps[(choices >> (3 * pixel)) & 7] for pixel in range(16)]
