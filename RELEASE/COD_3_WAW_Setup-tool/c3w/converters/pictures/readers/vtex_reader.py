"""Reads .vtex_c pictures: the texture format of Valve's second Source engine (Counter-Strike 2). The levels lie behind
the header, smallest first, and each may be packed with LZ4. Layout: docs/SOURCES.md."""
from __future__ import annotations

from typing import Dict, List

from ...byte_cursor import ByteCursor
from ...errors import ConversionError
from ...format_tables import FormatTables
from ...safety_limits import SafetyLimits
from ...sources.valve.resource_file import ResourceFile
from ..packs.lz4_block import Lz4Block
from ..picture import Picture, check_side
from ..pixel_format import full_level_count
from ..stored_pixels import StoredPixels


class VtexReader:
    """Reads a .vtex_c picture."""
    IS_NOT_FLAT = 0x10 | 0x20 | 0x40              # flags: a cube, a volume, a row of pictures
    PACKED_SIZES = 4                              # the extra that says how large each packed level is
    MOST_EXTRAS = 64
    FORMATS: Dict[int, StoredPixels] = {int(number): StoredPixels.named(name) for number, name
                                        in FormatTables.read("pictures")["vtex"]["formats"].items()}

    def __init__(self, normal_maps: bool = False) -> None:
        """normal_maps: also take a picture that can only be a normal map. As a colour picture it would be nonsense."""
        self._takes_normal_maps = normal_maps

    @staticmethod
    def can_read(data: bytes) -> bool:
        return ResourceFile.looks_like_one(data)

    def read(self, data: bytes, side: int = SafetyLimits.LARGEST_SIDE) -> Picture:
        """side: only as large as it takes to have that many pixels; the levels above that are left alone."""
        file = ResourceFile(data)
        header = ByteCursor(file.main, "its .vtex_c header")
        _version, flags = header.unpack("<HH", 0)
        width, height, depth, format_number, level_count, _first, extras_at, extra_count = header.unpack(
            "<HHHBBIII", 20)
        check_side(width, height)
        if flags & self.IS_NOT_FLAT or depth > 1:
            raise ConversionError("a cube or volume map")
        stored = self.FORMATS.get(format_number)
        if stored is None:
            raise ConversionError(f".vtex_c format {format_number} is not read")
        if stored.is_normal_map and not self._takes_normal_maps:
            raise ConversionError("a two-channel normal map (BC5)")
        if not 1 <= level_count <= full_level_count(width, height) or extra_count > self.MOST_EXTRAS:
            raise ConversionError("a damaged .vtex_c header")
        packed_sizes = self._packed_sizes(header, 32 + extras_at, extra_count)
        if packed_sizes and len(packed_sizes) != level_count:
            raise ConversionError("a damaged .vtex_c header")
        first = max((level for level in range(level_count) if max(width, height) >> level >= side), default=0)
        levels: List[bytes] = [b""] * (level_count - first)
        pixels, at = ByteCursor(file.behind_main, "its pixels"), 0
        for level in reversed(range(first, level_count)):
            level_width, level_height = max(1, width >> level), max(1, height >> level)
            size = stored.level_bytes(level_width, level_height)
            held = packed_sizes[level] if packed_sizes else size
            kept = pixels.take(at, held)
            at += held
            levels[level - first] = stored.level(kept if held == size else Lz4Block.unpack(kept, size),
                                                 level_width, level_height)
        return Picture(stored.becomes, max(1, width >> first), max(1, height >> first), levels,
                       read_as=f"vtex_c, format {format_number}")

    @classmethod
    def _packed_sizes(cls, header: ByteCursor, extras_at: int, extra_count: int) -> List[int]:
        """The bytes each level takes in the file, the full-size one first; none when they aren't packed."""
        for number in range(extra_count):
            row = extras_at + 12 * number
            kind, from_here, _size = header.unpack("<III", row)
            if kind == cls.PACKED_SIZES:
                at = row + 4 + from_here
                is_packed, sizes_from_here, count = header.unpack("<III", at)
                if not is_packed:
                    return []
                return list(header.unpack(f"<{min(count, cls.MOST_EXTRAS)}I", at + 4 + sizes_from_here))
        return []
