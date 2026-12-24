"""Reads .iwi pictures: the texture format of Call of Duty 2 up to Black Ops II.

Each file version has a layout, listed in tables/pictures.json: the header's bytes, and where the format byte, the size
fields and the "file size per quality step" table are. The table's first entry is the whole file's size.

    version 5   Call of Duty 2                        28 bytes
    version 6   Call of Duty 4, World at War          28 bytes
    version 8   Modern Warfare 2 and 3                32 bytes (its flags are four bytes, so the rest sits later)
    version 13  Black Ops                             48 bytes (adds a gamma value and a longer table)
    version 27  Black Ops II                          64 bytes (adds 16 gloss values before the table)

After the header come the levels, smallest first, so the full-size level is the file's last bytes.
Where each layout was checked is in docs/formats/camos_and_arms.md ("What each reader was checked on").
"""
from __future__ import annotations

from typing import Dict, List, Optional

from ...errors import ConversionError
from ..picture import Picture, check_side
from ..pixel_format import full_level_count
from ..stored_pixels import StoredPixels
from ...byte_cursor import ByteCursor
from ...format_tables import FormatTables


class IwiLayout:
    """Where things are in the header of the versions that share it."""

    def __init__(self, versions: List[int], header_bytes: int, format_at: int, size_at: int, table_at: int) -> None:
        self.versions = versions
        self.header_bytes = header_bytes
        self.format_at = format_at
        self.size_at = size_at      # three 16-bit numbers: width, height, depth
        self.table_at = table_at    # 32-bit file sizes; the first is the whole file


class IwiReader:
    """Reads an .iwi picture, the texture format of Call of Duty 2 up to Black Ops II."""
    MAGIC = b"IWi"

    LAYOUTS = [IwiLayout(**row) for row in FormatTables.read("pictures")["iwi"]["layouts"]]

    def __init__(self, normal_maps: bool = False) -> None:
        """normal_maps: also take a picture that can only be a normal map. As a colour picture it would be nonsense."""
        self._takes_normal_maps = normal_maps
        self._formats: Dict[int, StoredPixels] = {          # format number -> how the pixels are kept
            int(number): StoredPixels.named(name)
            for number, name in FormatTables.read("pictures")["iwi"]["formats"].items()}

    @classmethod
    def can_read(cls, data: bytes) -> bool:
        return data[:3] == cls.MAGIC

    def read(self, data: bytes) -> Picture:
        if not self.can_read(data) or len(data) < 4:
            raise ConversionError("not an .iwi file")
        version = data[3]
        layout = next((layout for layout in self.LAYOUTS if version in layout.versions), None)
        if layout is not None:
            return self._read_as(layout, data)
        layout = self._layout_that_fits(data)
        if layout is None:
            raise ConversionError(f".iwi version {version} is not known, and it isn't laid out like the known ones; "
                                  "export the picture as .dds or .png")
        return self._read_as(layout, data)

    @classmethod
    def _layout_that_fits(cls, data: bytes) -> Optional[IwiLayout]:
        """For a file of a version nobody has seen: the one layout that all its numbers fit, which are its own size, its
        format, and as many bytes as its picture needs. A wrong layout doesn't get through all of that."""
        reader, fitting = cls(normal_maps=True), []
        for layout in cls.LAYOUTS:
            try:
                reader._read_as(layout, data)
            except ConversionError:
                continue
            fitting.append(layout)
        return fitting[0] if len(fitting) == 1 else None

    def _read_as(self, layout: IwiLayout, data: bytes) -> Picture:
        cursor = ByteCursor(data, "its .iwi header")
        if len(data) < layout.header_bytes:
            raise ConversionError("cut off in its .iwi header")
        if cursor.unpack("<I", layout.table_at)[0] != len(data):
            raise ConversionError("its size doesn't match its header")
        format_number = data[layout.format_at]
        width, height, depth = cursor.unpack("<HHH", layout.size_at)
        check_side(width, height)
        if depth != 1:
            raise ConversionError("a volume picture, not a flat one")
        stored = self._formats.get(format_number)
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
        return Picture(stored.becomes, width, height, levels, read_as=f"iwi {data[3]}, format {format_number}")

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
