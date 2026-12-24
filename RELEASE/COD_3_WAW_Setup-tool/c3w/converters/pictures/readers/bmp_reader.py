"""Reads a .bmp picture: 24 or 32 bits a pixel, not packed, which is what texture tools write."""
from __future__ import annotations

from .. import pixel_format
from ...errors import ConversionError
from ..picture import Picture, check_side
from ..plain_pixels import PlainPixels
from ...byte_cursor import ByteCursor


class BmpReader:
    """Reads a .bmp picture of 24 or 32 bits a pixel."""
    MAGIC = b"BM"
    PLAIN, WITH_CHANNEL_MASKS = 0, 3
    # The channel masks of blue, green, red, alpha pixels: the one order written with masks in practice.
    USUAL_MASKS = (0x00FF0000, 0x0000FF00, 0x000000FF)

    @classmethod
    def can_read(cls, data: bytes) -> bool:
        return data[:2] == cls.MAGIC and len(data) >= 54

    def read(self, data: bytes) -> Picture:
        cursor = ByteCursor(data, "a .bmp file")
        pixels_at, header_bytes, width, stored_height = cursor.unpack("<IIii", 10)
        _planes, bits, packing = cursor.unpack("<HHI", 26)
        height = abs(stored_height)
        check_side(width, height)
        order = self._order(cursor, header_bytes, bits, packing)
        row_bytes = width * bits // 8
        stored_row_bytes = (row_bytes + 3) & ~3         # rows are filled up to a multiple of 4 bytes
        stored = cursor.take(pixels_at, stored_row_bytes * height)
        rows = [stored[at:at + row_bytes] for at in range(0, len(stored), stored_row_bytes)]
        if stored_height > 0:                           # the bottom row comes first, unless the height is negative
            rows.reverse()
        rgba = PlainPixels.to_rgba8(b"".join(rows), width, height, order)
        return Picture(pixel_format.RGBA8, width, height, [rgba], read_as=f"bmp, {bits} bits")

    def _order(self, cursor: ByteCursor, header_bytes: int, bits: int, packing: int) -> str:
        if bits == 24 and packing == self.PLAIN:
            return "BGR"
        if bits == 32 and packing == self.PLAIN:
            return "BGRX"
        if bits == 32 and packing == self.WITH_CHANNEL_MASKS and cursor.unpack("<III", 54) == self.USUAL_MASKS:
            has_alpha = header_bytes >= 56 and cursor.unpack("<I", 66)[0] == 0xFF000000
            return "BGRA" if has_alpha else "BGRX"
        raise ConversionError(f"a .bmp with {bits}-bit pixels, packing {packing} (save it as .png)")
