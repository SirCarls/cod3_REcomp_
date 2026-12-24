"""The full-size level of a picture as plain pixels, whatever it is stored as."""
from __future__ import annotations

from typing import Callable, List

from . import pixel_format
from .bc7_decoder import Bc7Decoder
from .colour_block import ColourBlock
from .number_block import NumberBlock
from .picture import Picture


class PlainCopy:
    """Pictures are stored the way they come wherever that is possible. This is for the few that have to be changed:
    in plain Python it takes about a second for each 250,000 pixels."""

    @classmethod
    def of(cls, picture: Picture) -> bytes:
        """Red, green, blue and alpha of each pixel, row by row."""
        level, stored = picture.levels[0], picture.pixel_format
        if stored is pixel_format.RGBA8:
            return level
        if stored is pixel_format.BC7:
            return Bc7Decoder().decode_level(level, picture.width, picture.height)[0]
        decode = {pixel_format.BC1: cls._bc1, pixel_format.BC2: cls._bc2, pixel_format.BC3: cls._bc3}[stored]
        return cls.of_blocks(level, picture.width, picture.height, stored.bytes_per_unit, decode)

    @staticmethod
    def of_blocks(level: bytes, width: int, height: int, block_bytes: int,
                  decode: Callable[[bytes], bytes]) -> bytes:
        """A level made of blocks of 4 x 4 pixels. decode: a block's bytes in, its 16 pixels as 64 bytes out."""
        out, row_bytes = bytearray(), (width + 3) // 4 * block_bytes
        for top in range(0, height, 4):
            at = top // 4 * row_bytes
            blocks = [decode(level[start:start + block_bytes]) for start in range(at, at + row_bytes, block_bytes)]
            for row in range(min(4, height - top)):
                out += b"".join([block[16 * row:16 * row + 16] for block in blocks])[:4 * width]
        return bytes(out)

    @classmethod
    def _bc1(cls, block: bytes) -> bytes:
        return cls._pixels(ColourBlock.colours(block, four_colours_always=False), [255] * 16)

    @classmethod
    def _bc2(cls, block: bytes) -> bytes:
        alphas = [17 * (byte >> shift & 15) for byte in block[:8] for shift in (0, 4)]
        return cls._pixels(ColourBlock.colours(block[8:], four_colours_always=True), alphas)

    @classmethod
    def _bc3(cls, block: bytes) -> bytes:
        return cls._pixels(ColourBlock.colours(block[8:], four_colours_always=True), NumberBlock.numbers(block[:8]))

    @staticmethod
    def _pixels(colours: List[tuple], alphas: List[int]) -> bytes:
        return bytes([number for colour, alpha in zip(colours, alphas) for number in (*colour, alpha)])
