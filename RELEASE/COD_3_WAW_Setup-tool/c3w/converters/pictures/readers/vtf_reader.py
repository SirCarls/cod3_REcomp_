"""Reads .vtf pictures: the texture format of Valve's first Source engine (Counter-Strike: Global Offensive, Left 4 Dead,
Team Fortress 2) and of its mods. Flat pictures only, still ones and those with several frames.

Up to version 7.2 the header is followed by a tiny picture and then by the levels; from 7.3 on a list says where they
are. The levels come smallest first, and each has all its frames. Layout: Valve's own description (docs/SOURCES.md)."""
from __future__ import annotations

from typing import Dict

from ...byte_cursor import ByteCursor
from ...errors import ConversionError
from ...format_tables import FormatTables
from ...safety_limits import SafetyLimits
from .. import pixel_format
from ..frame_sequence import FrameSequence
from ..picture import Picture, check_side
from ..pixel_format import full_level_count
from ..stored_pixels import KeptBlocks, StoredPixels


class VtfReader:
    """Reads a .vtf picture."""
    MAGIC = b"VTF\0"
    MAJOR_VERSION = 7
    LISTS_ITS_PARTS = 3                       # from this minor version on
    THE_PICTURE = b"\x30\0\0"                 # the part that holds it
    MOST_PARTS = 32
    IS_NORMAL_MAP, IS_CUBE = 0x08000080, 0x4000     # header flags (a normal map is of one of two kinds)
    NO_FORMAT = 0xFFFFFFFF                    # of the tiny picture, when there is none
    TINY = KeptBlocks(pixel_format.BC1)       # what the tiny picture always is
    FORMATS: Dict[int, StoredPixels] = {int(number): StoredPixels.named(name) for number, name
                                        in FormatTables.read("pictures")["vtf"]["formats"].items()}

    def __init__(self, normal_maps: bool = False) -> None:
        """normal_maps: also take a picture that says it is a normal map. As a colour picture it would be nonsense."""
        self._takes_normal_maps = normal_maps

    @classmethod
    def can_read(cls, data: bytes) -> bool:
        return data[:4] == cls.MAGIC

    def read_frames(self, data: bytes) -> FrameSequence:
        cursor = ByteCursor(data, "its .vtf header")
        major, minor, header_bytes = cursor.unpack("<III", 4)
        width, height, flags, frame_count = cursor.unpack("<HHIH", 16)
        format_number, level_count = cursor.unpack("<IB", 52)
        if major != self.MAJOR_VERSION:
            raise ConversionError(f".vtf version {major}.{minor} is not known")
        check_side(width, height)
        if flags & self.IS_CUBE or (minor >= 2 and cursor.unpack("<H", 63)[0] > 1):
            raise ConversionError("a cube or volume map")
        if flags & self.IS_NORMAL_MAP and not self._takes_normal_maps:
            raise ConversionError("a normal map")
        stored = self.FORMATS.get(format_number)
        if stored is None:
            raise ConversionError(f".vtf format {format_number} is not read")
        if frame_count < 1 or not 1 <= level_count <= full_level_count(width, height):
            raise ConversionError("a damaged .vtf header")
        start = self._start(cursor, minor, header_bytes)
        shown = self._frames_to_show(frame_count, stored.becomes.level_bytes(width, height))
        levels = [(max(1, width >> level), max(1, height >> level)) for level in range(level_count)]
        frames = [[b""] * level_count for _frame in shown]
        pixels = ByteCursor(data, "its pixels")
        for level in reversed(range(level_count)):
            size = stored.level_bytes(*levels[level])
            for place, frame in enumerate(shown):
                frames[place][level] = stored.level(pixels.take(start + frame * size, size), *levels[level])
            start += frame_count * size
        note = f"{len(shown)} evenly spaced frames of its {frame_count} are used" if len(shown) < frame_count else ""
        # (How fast they are shown stands in the material that wears the picture, not in the picture.)
        return FrameSequence([Picture(stored.becomes, width, height, frame, read_as=f"vtf, format {format_number}")
                              for frame in frames], 0.0, note)

    def _start(self, cursor: ByteCursor, minor: int, header_bytes: int) -> int:
        """Where the levels begin."""
        if minor >= self.LISTS_ITS_PARTS:
            (part_count,) = cursor.unpack("<I", 68)
            for part in range(min(part_count, self.MOST_PARTS)):
                kind, _flags, at = cursor.unpack("<3sBI", 80 + 8 * part)
                if kind == self.THE_PICTURE:
                    return at
            raise ConversionError("a .vtf file without a picture")
        tiny_format, tiny_width, tiny_height = cursor.unpack("<IBB", 57)
        has_tiny = tiny_format != self.NO_FORMAT and tiny_width and tiny_height
        return header_bytes + (self.TINY.level_bytes(tiny_width, tiny_height) if has_tiny else 0)

    @staticmethod
    def _frames_to_show(frame_count: int, frame_bytes: int) -> list:
        """All, or as many evenly spaced ones as a camo can have."""
        if frame_count == 1:
            return [0]
        most = min(SafetyLimits.MOST_FRAMES, SafetyLimits.LARGEST_FLIP_BOOK_BYTES * 3 // (4 * frame_bytes))
        if most < 2:
            return [0]
        count = min(frame_count, most)
        return [number * frame_count // count for number in range(count)]
