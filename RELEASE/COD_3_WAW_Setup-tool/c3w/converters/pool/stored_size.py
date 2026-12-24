"""About how much room a picture takes in the game, told by the first bytes of its file."""
from __future__ import annotations

import struct


class StoredSize:
    """Compressed pictures (.dds, .iwi) are kept as they are. All others are kept as plain pixels, four bytes each."""
    BYTES_A_PIXEL = 4
    # A .vtex_c starts with its length, so what tells it are the versions behind that.
    COMPRESSED_OF_SOURCE_2 = tuple(b"\x0c\0" + bytes((version, 0)) for version in (0, 1))

    @classmethod
    def of(cls, data: bytes) -> int:
        sides = cls.sides(data)
        return sides[0] * sides[1] * cls.BYTES_A_PIXEL if sides else len(data)

    @classmethod
    def sides(cls, data: bytes):
        """(width, height) of a picture that is stored as plain pixels; None for any other."""
        if data.startswith((b"DDS ", b"IWi")):
            return None
        if data.startswith(b"\x89PNG") and len(data) >= 24:
            return struct.unpack_from(">II", data, 16)
        if data.startswith(b"GIF8") and len(data) >= 10:
            return struct.unpack_from("<HH", data, 6)
        if data.startswith(b"BM") and len(data) >= 26:
            width, height = struct.unpack_from("<ii", data, 18)
            return abs(width), abs(height)
        if data[4:8] in cls.COMPRESSED_OF_SOURCE_2:
            return None
        if len(data) >= 18 and data[2] in (1, 2, 3, 9, 10, 11):      # a .tga has no mark of its own
            return struct.unpack_from("<HH", data, 12)
        return None
