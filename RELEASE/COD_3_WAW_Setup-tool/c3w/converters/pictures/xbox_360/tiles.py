"""How the Xbox 360's graphics chip lays a picture out in memory.

It keeps blocks that are neighbours in the picture near each other in memory: 32 x 32 blocks make a tile, the tiles
follow each other row by row, and in a tile the blocks have a fixed pattern that also spreads them over the memory
chips. The pattern is the console maker's XGAddress2DTiledOffset; the project's own reader of Call of Duty 3's pictures
(engine/crates/xenos) uses the same."""
from __future__ import annotations

from array import array
from functools import lru_cache
from operator import itemgetter
from typing import Tuple


class Tiles:
    """Puts the blocks of a picture back in rows from the order the Xbox 360's graphics chip keeps them in."""
    SIDE = 32                                     # blocks
    BLOCK_BYTES = (4, 8, 16)                      # for smaller blocks the pattern goes on over several tiles

    @classmethod
    def in_rows(cls, data: bytes, width: int, height: int, pitch: int, block_bytes: int,
                start: Tuple[int, int] = (0, 0)) -> bytes:
        """The picture's blocks row by row. All sizes are in blocks. pitch: how wide the picture is kept; start: where
        it begins in its first tile. Raises ValueError when the data is too short for it."""
        pattern, side = cls._pattern(block_bytes), cls.SIDE
        tiles_across = (pitch + side - 1) // side
        first_column, first_row = start
        unit = "I" if block_bytes == 4 else "Q" if block_bytes in (8, 16) else ""
        unit_bytes = 4 if block_bytes == 4 else 8
        if (unit and width > 0 and height > 0 and first_column % side == 0 and width % side == 0
                and len(data) % unit_bytes == 0):
            scale = block_bytes // unit_bytes
            tile_units = side * side * scale
            tile_start = first_column // side
            tile_end = (first_column + width) // side
            need_units = (((first_row + height - 1) // side) * tiles_across + tile_end) * tile_units
            if len(data) // unit_bytes >= need_units:
                src = array(unit)
                src.frombytes(data)
                getters = cls._row_getters(block_bytes)
                out = array(unit)
                for y in range(first_row, first_row + height):
                    row_of_tiles = (y // side) * tiles_across
                    gather = getters[y % side]
                    for tile_x in range(tile_start, tile_end):
                        offset = (row_of_tiles + tile_x) * tile_units
                        out.extend(gather(src[offset:offset + tile_units]))
                return out.tobytes()
        rows = []
        for y in range(first_row, first_row + height):
            row_of_tiles, row_in_tile = y // side * tiles_across, pattern[y % side]
            for x in range(first_column, first_column + width):
                at = ((row_of_tiles + x // side) * side * side + row_in_tile[x % side]) * block_bytes
                rows.append(data[at:at + block_bytes])
        found = b"".join(rows)
        if len(found) != width * height * block_bytes:
            raise ValueError("a picture that is cut short")
        return found

    @classmethod
    @lru_cache(maxsize=None)
    def _row_getters(cls, block_bytes: int) -> Tuple:
        """itemgetter functions picking one tile row of 4- or 8-byte units in C."""
        pattern = cls._pattern(block_bytes)
        if block_bytes == 16:
            return tuple(itemgetter(*(j for i in row for j in (i * 2, i * 2 + 1))) for row in pattern)
        return tuple(itemgetter(*row) for row in pattern)

    @classmethod
    @lru_cache(maxsize=None)
    def _pattern(cls, block_bytes: int) -> Tuple[Tuple[int, ...], ...]:
        """For each row of a tile, the numbers of its blocks."""
        if block_bytes not in cls.BLOCK_BYTES:
            raise ValueError(f"tiles of {block_bytes}-byte blocks")
        return tuple(tuple(cls._number(x, y, block_bytes) for x in range(cls.SIDE)) for y in range(cls.SIDE))

    @staticmethod
    def _number(x: int, y: int, block_bytes: int) -> int:
        """Which block of a tile the one at (x, y) is: the console's rule, for the first tile."""
        shift = block_bytes.bit_length() - 1                      # 2 for 4 bytes, 3 for 8, 4 for 16
        near = ((x & 7) + ((y & 6) << 2)) << shift
        offset = ((near & ~15) << 1) + (near & 15) + ((y & 8) << (3 + shift)) + ((y & 1) << 4)
        chip = (((y & 8) >> 2) + (x >> 3)) & 3
        return (((offset & ~511) << 3) + ((offset & 448) << 2) + (offset & 63) + ((y & 16) << 7) + (chip << 6)) >> shift
