"""Reads .tga pictures (Truevision Targa): what the Call of Duty mod tools and most exporters write."""
from __future__ import annotations

from .. import pixel_format
from ...errors import ConversionError
from ..picture import Picture, check_side
from ..plain_pixels import PlainPixels
from ...byte_cursor import ByteCursor


class TgaReader:
    """Reads a .tga picture, packed or not."""
    HEADER_BYTES = 18
    COLOUR, GREY, PACKED_COLOUR, PACKED_GREY = 2, 3, 10, 11   # the picture kinds taken (no palettes)
    TOP_ROW_FIRST = 0x20

    @classmethod
    def can_read(cls, data: bytes) -> bool:
        """A .tga has no magic at its start; this checks the header's fields make sense together."""
        if len(data) < cls.HEADER_BYTES:
            return False
        has_palette, kind, bits = data[1], data[2], data[16]
        return has_palette == 0 and ((kind in (cls.COLOUR, cls.PACKED_COLOUR) and bits in (24, 32)) or
                                     (kind in (cls.GREY, cls.PACKED_GREY) and bits == 8))

    def read(self, data: bytes) -> Picture:
        if not self.can_read(data):
            raise ConversionError("not a .tga picture this reader takes (colour or grey, no palette)")
        cursor = ByteCursor(data, "its .tga header")
        id_bytes, kind = data[0], data[2]
        width, height, bits, descriptor = cursor.unpack("<HHBB", 12)
        check_side(width, height)
        pixel_bytes = bits // 8
        start = self.HEADER_BYTES + id_bytes
        wanted = width * height * pixel_bytes
        if kind in (self.PACKED_COLOUR, self.PACKED_GREY):
            pixels = self._unpack_runs(data, start, wanted, pixel_bytes)
        else:
            pixels = cursor.take(start, wanted)
        if not descriptor & self.TOP_ROW_FIRST:        # stored bottom row first: turn it over
            row = width * pixel_bytes
            pixels = b"".join(pixels[at:at + row] for at in range(wanted - row, -1, -row))
        order = {4: "BGRA", 3: "BGR", 1: "L"}[pixel_bytes]
        rgba = PlainPixels.to_rgba8(pixels, width, height, order)
        return Picture(pixel_format.RGBA8, width, height, [rgba], read_as=f"tga, {bits} bits")

    @staticmethod
    def _unpack_runs(data: bytes, start: int, wanted: int, pixel_bytes: int) -> bytes:
        """Run-length packets: a count byte, then one pixel to repeat (top bit set) or that many pixels as they are."""
        out = bytearray()
        position = start
        while len(out) < wanted:
            if position >= len(data):
                raise ConversionError("cut off inside its packed pixels")
            packet = data[position]
            count = (packet & 0x7F) + 1
            position += 1
            if packet & 0x80:
                pixel = data[position:position + pixel_bytes]
                if len(pixel) != pixel_bytes:
                    raise ConversionError("cut off inside its packed pixels")
                out += pixel * count
                position += pixel_bytes
            else:
                chunk = data[position:position + count * pixel_bytes]
                if len(chunk) != count * pixel_bytes:
                    raise ConversionError("cut off inside its packed pixels")
                out += chunk
                position += count * pixel_bytes
        return bytes(out[:wanted])
