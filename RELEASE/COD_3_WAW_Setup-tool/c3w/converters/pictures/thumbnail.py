"""A small .png of a picture, for the setup tool's page to show."""
from __future__ import annotations

import struct
import zlib
from typing import Dict, List, Tuple

from . import pixel_format
from .bc7_decoder import Bc7Decoder
from .colour_block import Colour, ColourBlock
from .picture import Picture


class Thumbnail:
    """Makes a small .png of a picture, for the setup tool's page."""
    LONGEST_SIDE = 64

    def png_of(self, picture: Picture) -> bytes:
        """The picture whole, its longer side LONGEST_SIDE. How see-through it is is left out: in a camo that number
        says something else."""
        longest = max(picture.width, picture.height)
        wide, high = (max(1, side * self.LONGEST_SIDE // longest) for side in (picture.width, picture.height))
        pixels = LevelPixels(picture, self._level_for(picture))
        rows = [bytes(value for column in range(wide)
                      for value in pixels.at((2 * column + 1) * pixels.width // (2 * wide),
                                             (2 * row + 1) * pixels.height // (2 * high)))
                for row in range(high)]
        return self._png(wide, high, rows)

    @classmethod
    def _level_for(cls, picture: Picture) -> int:
        """The smallest level that still has a pixel for each of the thumbnail's."""
        sizes = picture.pixel_format.chain(picture.width, picture.height, len(picture.levels))
        big_enough = [level for level, size in enumerate(sizes) if max(size[:2]) >= cls.LONGEST_SIDE]
        return big_enough[-1] if big_enough else 0

    @staticmethod
    def _png(width: int, height: int, rows: List[bytes]) -> bytes:
        def part(name: bytes, data: bytes) -> bytes:
            return struct.pack(">I", len(data)) + name + data + struct.pack(">I", zlib.crc32(name + data))

        colours_only = 2
        return (b"\x89PNG\r\n\x1a\n" + part(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, colours_only, 0, 0, 0))
                + part(b"IDAT", zlib.compress(b"".join(b"\0" + row for row in rows))) + part(b"IEND", b""))


class LevelPixels:
    """Single pixels of one level of a picture. Of a compressed one only the blocks asked for are decoded."""

    def __init__(self, picture: Picture, level: int) -> None:
        self._format = picture.pixel_format
        self._finish = picture.finish
        self._data = picture.levels[level]
        self.width, self.height, _bytes = self._format.chain(picture.width, picture.height, level + 1)[level]
        self._blocks: Dict[Tuple[int, int], List[Colour]] = {}

    def at(self, x: int, y: int) -> Colour:
        """The colour that is seen there."""
        kept = self._kept_at(x, y)
        return kept if self._finish is None else self._finish.shown(kept)

    def _kept_at(self, x: int, y: int) -> Colour:
        if self._format is pixel_format.RGBA8:
            start = 4 * (y * self.width + x)
            return tuple(self._data[start:start + 3])
        place = x // 4, y // 4
        if place not in self._blocks:
            self._blocks[place] = self._block(*place)
        return self._blocks[place][4 * (y % 4) + x % 4]

    def _block(self, column: int, row: int) -> List[Colour]:
        size = self._format.bytes_per_unit
        start = size * (row * ((self.width + 3) // 4) + column)
        block = self._data[start:start + size]
        if self._format is pixel_format.BC7:
            values, _is_reserved = Bc7Decoder().decode_block(block)
            return [tuple(values[at:at + 3]) for at in range(0, 64, 4)]
        is_bc1 = self._format is pixel_format.BC1      # the others keep their colour in the last 8 bytes
        return ColourBlock.colours(block[-8:], four_colours_always=not is_bc1)
