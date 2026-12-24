"""Made-up pictures the way the Xbox 360's graphics chip keeps them. Nothing in here comes from a game."""
from __future__ import annotations

from typing import List

from c3w.converters.pictures.xbox_360.byte_swap import ByteSwap
from c3w.converters.pictures.xbox_360.texture_head import TextureHead


class MadeUpTexture:
    """A made-up picture laid out by the console maker's rule, written out here in full and on its own."""

    def __init__(self, width: int, height: int, block_side: int, block_bytes: int, first: int = 0) -> None:
        """first: makes its colours different from another one's."""
        self.size = (width, height)
        self.across, self.down = -(-width // block_side), -(-height // block_side)
        self.block_bytes = block_bytes
        self.blocks = [bytes((number * 7 + byte * 31 + first) & 255 for byte in range(block_bytes))
                       for number in range(self.across * self.down)]

    @property
    def in_rows(self) -> bytes:
        return b"".join(self.blocks)

    def tiled(self, start=(0, 0)) -> bytes:
        wide, tall = -(-(self.across + start[0]) // 32) * 32, -(-(self.down + start[1]) // 32) * 32
        memory = bytearray(wide * tall * self.block_bytes)
        for number, block in enumerate(self.blocks):
            x, y = number % self.across + start[0], number // self.across + start[1]
            at = self._offset(x, y, wide)
            memory[at:at + self.block_bytes] = ByteSwap.undo(ByteSwap.IN_PAIRS, block)
        return bytes(memory)

    def _offset(self, x: int, y: int, wide: int) -> int:
        shift = {4: 2, 8: 3, 16: 4}[self.block_bytes]
        macro = ((x >> 5) + (y >> 5) * (wide >> 5)) << (shift + 7)
        micro = ((x & 7) + ((y & 6) << 2)) << shift
        offset = macro + ((micro & ~15) << 1) + (micro & 15) + ((y & 8) << (3 + shift)) + ((y & 1) << 4)
        return (((offset & ~511) << 3) + ((offset & 448) << 2) + (offset & 63) + ((y & 16) << 7)
                + (((((y & 8) >> 2) + (x >> 3)) & 3) << 6))

    def head(self, number: int, packed: bool = False, channels: int = 0o3210, kind: int = 1) -> TextureHead:
        return TextureHead.read(self.words(number, packed, channels, kind))

    def words(self, number: int, packed: bool = False, channels: int = 0o3210, kind: int = 1) -> List[int]:
        """The chip's six numbers for it."""
        width, height = self.size
        return [1 << 31 | 2 | -(-max(width, 32) // 32) << 22, number | ByteSwap.IN_PAIRS << 6,
                width - 1 | (height - 1) << 13, channels << 1, 0, kind << 9 | packed << 11]
