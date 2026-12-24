"""Reads .dds pictures (DirectDraw Surface): what texture tools export, and what several Call of Duty games and
packs keep their pictures in. Flat pictures only; cube and volume maps are refused."""
from __future__ import annotations

from typing import Dict

from .. import pixel_format
from ...errors import ConversionError
from ..picture import Picture, check_side
from ..pixel_format import full_level_count
from ..stored_pixels import KeptBlocks, PlainChannels, StoredPixels, TwoChannelBlocks
from ...byte_cursor import ByteCursor


class DdsReader:
    """Reads a .dds picture, block-compressed or not."""
    MAGIC = b"DDS "
    HEADER_BYTES = 128            # the magic and the 124-byte header
    EXTRA_HEADER_BYTES = 20       # the "DX10" header that follows it in newer files

    HAS_LEVEL_COUNT = 0x20000     # header flag: the level count field is set
    PIXELS_HAVE_ALPHA, PIXELS_ARE_FOURCC, PIXELS_ARE_RGB, PIXELS_ARE_BRIGHTNESS = 0x1, 0x4, 0x40, 0x20000
    IS_CUBE, IS_VOLUME = 0x200, 0x200000

    BC1, BC2, BC3, BC7 = map(KeptBlocks, (pixel_format.BC1, pixel_format.BC2, pixel_format.BC3, pixel_format.BC7))
    RGBA, BGRA, BGRX, L = map(PlainChannels, ("RGBA", "BGRA", "BGRX", "L"))
    BC5 = TwoChannelBlocks()
    FOURCC: Dict[bytes, StoredPixels] = {b"DXT1": BC1, b"DXT2": BC2, b"DXT3": BC2, b"DXT4": BC3, b"DXT5": BC3,
                                         b"ATI2": BC5, b"BC5U": BC5}
    # DXGI format numbers in a "DX10" header.
    DXGI: Dict[int, StoredPixels] = {71: BC1, 72: BC1, 74: BC2, 75: BC2, 77: BC3, 78: BC3, 98: BC7, 99: BC7, 83: BC5,
                                     28: RGBA, 29: RGBA, 87: BGRA, 91: BGRA, 88: BGRX, 93: BGRX, 61: L}
    ONE_CHANNEL_BLOCKS = (b"ATI1", b"BC4U", 80)

    def __init__(self, normal_maps: bool = False) -> None:
        """normal_maps: also take a picture that can only be a normal map. As a colour picture it would be nonsense."""
        self._takes_normal_maps = normal_maps

    @classmethod
    def can_read(cls, data: bytes) -> bool:
        return data[:4] == cls.MAGIC

    def read(self, data: bytes) -> Picture:
        cursor = ByteCursor(data, "its .dds header")
        if not self.can_read(data):
            raise ConversionError("not a .dds file")
        header_size, flags, height, width, _pitch, _depth, level_field = cursor.unpack("<7I", 4)
        pixel_size, pixel_flags, fourcc, bits, red, green, blue, alpha = cursor.unpack("<II4s5I", 76)
        (surface_kind,) = cursor.unpack("<I", 112)
        if header_size != 124 or pixel_size != 32:
            raise ConversionError("a damaged .dds header")
        check_side(width, height)
        if surface_kind & (self.IS_CUBE | self.IS_VOLUME):
            raise ConversionError("a cube or volume map")

        pixels_start = self.HEADER_BYTES
        if pixel_flags & self.PIXELS_ARE_FOURCC and fourcc == b"DX10":
            stored = self._from_extra_header(cursor)
            pixels_start += self.EXTRA_HEADER_BYTES
        elif pixel_flags & self.PIXELS_ARE_FOURCC:
            stored = self._known(self.FOURCC, fourcc)
        else:
            stored = PlainChannels(self._plain_order(pixel_flags, bits, (red, green, blue, alpha)))
        if stored.is_normal_map and not self._takes_normal_maps:
            raise ConversionError("a two-channel normal map (BC5)")

        level_count = level_field if (flags & self.HAS_LEVEL_COUNT and level_field >= 1) else 1
        level_count = min(level_count, full_level_count(width, height))
        levels, position = [], pixels_start
        for level in range(level_count):
            level_width, level_height = max(1, width >> level), max(1, height >> level)
            size = stored.level_bytes(level_width, level_height)
            if position + size > len(data):
                if level == 0:
                    raise ConversionError(f"cut off: {len(data) - pixels_start} bytes for a {width}x{height} picture")
                break                               # keep the levels that are whole
            levels.append(stored.level(data[position:position + size], level_width, level_height))
            position += size
        note = "" if len(levels) == level_count else f"{level_count - len(levels)} small level(s) were cut off"
        return Picture(stored.becomes, width, height, levels, read_as="dds", note=note)

    def _from_extra_header(self, cursor: ByteCursor) -> StoredPixels:
        dxgi_format, dimension, misc, array_size, _misc2 = cursor.unpack("<5I", self.HEADER_BYTES)
        if dimension != 3 or array_size != 1 or misc & 0x4:
            raise ConversionError("not a single flat picture")
        return self._known(self.DXGI, dxgi_format)

    def _known(self, table: dict, code) -> StoredPixels:
        if code in self.ONE_CHANNEL_BLOCKS:
            raise ConversionError("a one-channel map (BC4)")
        if code not in table:
            raise ConversionError(f".dds format {code!r} is not known")
        return table[code]

    def _plain_order(self, pixel_flags: int, bits: int, masks: tuple) -> str:
        """The order of the channels ("BGRA"), from the header's masks."""
        red, green, blue, alpha = masks
        has_alpha = bool(pixel_flags & self.PIXELS_HAVE_ALPHA) and alpha == 0xFF000000
        if pixel_flags & self.PIXELS_ARE_RGB and bits == 32:
            if (red, green, blue) == (0xFF0000, 0xFF00, 0xFF):
                return "BGRA" if has_alpha else "BGRX"
            if (red, green, blue) == (0xFF, 0xFF00, 0xFF0000):
                return "RGBA" if has_alpha else "RGBX"
        elif pixel_flags & self.PIXELS_ARE_RGB and bits == 24:
            if (red, green, blue) == (0xFF0000, 0xFF00, 0xFF):
                return "BGR"
            if (red, green, blue) == (0xFF, 0xFF00, 0xFF0000):
                return "RGB"
        elif pixel_flags & self.PIXELS_ARE_BRIGHTNESS and bits == 16 and red == 0xFF and alpha == 0xFF00:
            return "LA"
        elif pixel_flags & self.PIXELS_ARE_BRIGHTNESS and bits == 8:
            return "L"
        raise ConversionError("a .dds pixel layout this reader doesn't know")
