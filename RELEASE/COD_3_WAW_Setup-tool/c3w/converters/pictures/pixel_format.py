"""The pixel formats a picture file of ours can hold, and how many bytes a picture in each takes."""
from __future__ import annotations

from typing import List, Tuple


class PixelFormat:
    """One format: its number in our files, its name, and its size rules."""

    def __init__(self, number: int, name: str, block_side: int, bytes_per_unit: int) -> None:
        self.number = number                  # as written in a .c3camo file
        self.name = name
        self.block_side = block_side          # 4 for block-compressed formats, 0 for plain pixels
        self.bytes_per_unit = bytes_per_unit  # bytes for one block, or for one pixel

    @property
    def is_compressed(self) -> bool:
        return self.block_side != 0

    def level_bytes(self, width: int, height: int) -> int:
        """The bytes of one level of width x height."""
        if self.is_compressed:
            return max(1, (width + 3) // 4) * max(1, (height + 3) // 4) * self.bytes_per_unit
        return width * height * self.bytes_per_unit

    def chain(self, width: int, height: int, level_count: int) -> List[Tuple[int, int, int]]:
        """(width, height, bytes) of each level, largest first."""
        sizes = []
        for level in range(level_count):
            level_width, level_height = max(1, width >> level), max(1, height >> level)
            sizes.append((level_width, level_height, self.level_bytes(level_width, level_height)))
        return sizes

    def __repr__(self) -> str:
        return self.name


def full_level_count(width: int, height: int) -> int:
    """How many levels a full mip chain has, from width x height down to 1 x 1."""
    return max(width, height).bit_length()


RGBA8 = PixelFormat(1, "RGBA8", 0, 4)
BC1 = PixelFormat(2, "BC1", 4, 8)
BC2 = PixelFormat(3, "BC2", 4, 16)
BC3 = PixelFormat(4, "BC3", 4, 16)
BC7 = PixelFormat(5, "BC7", 4, 16)

ALL_FORMATS = (RGBA8, BC1, BC2, BC3, BC7)
BY_NUMBER = {pixel_format.number: pixel_format for pixel_format in ALL_FORMATS}
BY_NAME = {pixel_format.name: pixel_format for pixel_format in ALL_FORMATS}
