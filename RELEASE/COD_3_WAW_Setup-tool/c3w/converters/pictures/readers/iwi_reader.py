"""Reads .iwi pictures: the texture format of Call of Duty 2 up to Black Ops II.

One layout per file version. Each row: header bytes, where the format byte, the size fields and the "file size per
quality step" table are, and how many entries that table has. The table's first entry is the whole file's size.

    version 5   Call of Duty 2                        28 bytes
    version 6   Call of Duty 4, World at War          28 bytes
    version 8   Modern Warfare 2 and 3                32 bytes (its flags are four bytes, so the rest sits later)
    version 13  Black Ops                             48 bytes (adds a gamma value and a longer table)
    version 27  Black Ops II                          64 bytes (adds 16 gloss values before the table)

After the header come the levels, smallest first, so the full-size level is the file's last bytes.
Where each layout was checked is in docs/formats/camos_and_arms.md ("What each reader was checked on").
"""
from __future__ import annotations

from typing import Dict

from .. import pixel_format
from ...errors import ConversionError
from ..picture import Picture, check_side
from ..pixel_format import full_level_count
from ..stored_pixels import KeptBlocks, PlainChannels, StoredPixels, TwoChannelBlocks
from ...byte_cursor import ByteCursor


class IwiLayout:
    """Where things are in one version's header."""

    def __init__(self, header_bytes: int, format_at: int, size_at: int, table_at: int) -> None:
        self.header_bytes = header_bytes
        self.format_at = format_at
        self.size_at = size_at      # three 16-bit numbers: width, height, depth
        self.table_at = table_at    # 32-bit file sizes; the first is the whole file


class IwiReader:
    MAGIC = b"IWi"

    LAYOUTS: Dict[int, IwiLayout] = {
        5: IwiLayout(header_bytes=28, format_at=4, size_at=6, table_at=12),
        6: IwiLayout(header_bytes=28, format_at=4, size_at=6, table_at=12),
        8: IwiLayout(header_bytes=32, format_at=8, size_at=10, table_at=16),
        13: IwiLayout(header_bytes=48, format_at=4, size_at=6, table_at=16),
        27: IwiLayout(header_bytes=64, format_at=4, size_at=6, table_at=32),
    }

    # format number -> how the pixels are kept
    FORMATS: Dict[int, StoredPixels] = {
        1: PlainChannels("BGRA"), 2: PlainChannels("BGR"), 3: PlainChannels("LA"), 4: PlainChannels("L"),
        5: PlainChannels("A"), 11: KeptBlocks(pixel_format.BC1), 12: KeptBlocks(pixel_format.BC2),
        13: KeptBlocks(pixel_format.BC3), 14: TwoChannelBlocks(),
    }

    def __init__(self, normal_maps: bool = False) -> None:
        """normal_maps: also take a picture that can only be a normal map. As a colour picture it would be nonsense."""
        self._takes_normal_maps = normal_maps

    @classmethod
    def can_read(cls, data: bytes) -> bool:
        return data[:3] == cls.MAGIC

    def read(self, data: bytes) -> Picture:
        cursor = ByteCursor(data, "its .iwi header")
        if not self.can_read(data) or len(data) < 4:
            raise ConversionError("not an .iwi file")
        version = data[3]
        layout = self.LAYOUTS.get(version)
        if layout is None:
            raise ConversionError(f".iwi version {version} is not known")
        if len(data) < layout.header_bytes:
            raise ConversionError("cut off in its .iwi header")
        if cursor.unpack("<I", layout.table_at)[0] != len(data):
            raise ConversionError("its size doesn't match its header")
        format_number = data[layout.format_at]
        width, height, depth = cursor.unpack("<HHH", layout.size_at)
        check_side(width, height)
        if depth != 1:
            raise ConversionError("a volume picture, not a flat one")
        stored = self.FORMATS.get(format_number)
        if stored is None:
            raise ConversionError(f".iwi format {format_number} is not known")
        if stored.is_normal_map and not self._takes_normal_maps:
            raise ConversionError("a two-channel normal map (DXN)")

        body = data[layout.header_bytes:]
        level_sizes = [stored.level_bytes(max(1, width >> level), max(1, height >> level))
                       for level in range(full_level_count(width, height))]
        level_count = self._levels_held(level_sizes, len(body))
        if level_count == 0:
            raise ConversionError(f"{len(body)} bytes of pixels don't fit a {width}x{height} picture "
                            "(a cube map, or a damaged file)")
        levels = []
        end = len(body)
        for level in range(level_count):            # the largest level is last in the file
            size = level_sizes[level]
            chunk = body[end - size:end]
            end -= size
            level_width, level_height = max(1, width >> level), max(1, height >> level)
            levels.append(stored.level(chunk, level_width, level_height))
        return Picture(stored.becomes, width, height, levels, read_as=f"iwi {version}, format {format_number}")

    @staticmethod
    def _levels_held(level_sizes, body_bytes: int) -> int:
        """How many of the largest levels the file holds: its pixels are exactly the largest k levels, for some k.
        This is read from the sizes alone, so no flag in the header has to be trusted. 0: no k fits."""
        total = 0
        for count, size in enumerate(level_sizes, 1):
            total += size
            if total == body_bytes:
                return count
            if total > body_bytes:
                break
        return 0
