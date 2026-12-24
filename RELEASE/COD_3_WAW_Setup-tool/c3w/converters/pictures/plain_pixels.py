"""Turns uncompressed pixels of any common channel order into RGBA8, the one plain layout our files store."""
from __future__ import annotations

from ..errors import ConversionError


class PlainPixels:
    """Knows the channel orders the source formats use. Only slices are used, so no value in the data can steer
    how much memory is read."""

    # order name -> bytes for one pixel
    BYTES_PER_PIXEL = {"RGBA": 4, "BGRA": 4, "BGRX": 4, "RGBX": 4, "BGR": 3, "RGB": 3,
                       "LA": 2, "L": 1, "A": 1}

    @classmethod
    def source_bytes(cls, order: str, width: int, height: int) -> int:
        if order not in cls.BYTES_PER_PIXEL:
            raise ConversionError(f"pixel order {order}")
        return width * height * cls.BYTES_PER_PIXEL[order]

    @classmethod
    def to_rgba8(cls, data: bytes, width: int, height: int, order: str) -> bytes:
        count = width * height
        needed = cls.source_bytes(order, width, height)
        if len(data) < needed:
            raise ConversionError("cut off inside its pixels")
        source = bytes(data[:needed])
        out = bytearray(count * 4)
        opaque = b"\xff" * count
        if order in ("RGBA", "RGBX", "BGRA", "BGRX"):
            red, blue = (0, 2) if order.startswith("RGB") else (2, 0)
            out[0::4], out[1::4], out[2::4] = source[red::4], source[1::4], source[blue::4]
            out[3::4] = source[3::4] if order.endswith("A") else opaque
        elif order in ("RGB", "BGR"):
            red, blue = (0, 2) if order == "RGB" else (2, 0)
            out[0::4], out[1::4], out[2::4] = source[red::3], source[1::3], source[blue::3]
            out[3::4] = opaque
        elif order == "LA":
            brightness = source[0::2]
            out[0::4], out[1::4], out[2::4], out[3::4] = brightness, brightness, brightness, source[1::2]
        elif order == "L":
            out[0::4], out[1::4], out[2::4], out[3::4] = source, source, source, opaque
        else:  # "A": a mask; white, with the mask as its alpha
            out[0::4], out[1::4], out[2::4], out[3::4] = opaque, opaque, opaque, source
        return bytes(out)
