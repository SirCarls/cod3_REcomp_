"""Reads .png pictures with Python's own zlib, so the setup tool needs nothing installed for it.

8 or 16 bits a channel, grey, colour or palette, with or without alpha; interlaced files are refused. A large .png
takes a while here (a 4096 x 4096 one about a minute): a .dds of the same picture is read at once."""
from __future__ import annotations

import struct
import zlib
from itertools import accumulate
from typing import List, Tuple

from .. import pixel_format
from ...errors import ConversionError
from ..picture import Picture, check_side
from ..plain_pixels import PlainPixels
from ...safety_limits import SafetyLimits


class PngReader:
    """Reads a .png picture with Python's own zlib."""
    MAGIC = b"\x89PNG\r\n\x1a\n"
    GREY, COLOUR, PALETTE, GREY_ALPHA, COLOUR_ALPHA = 0, 2, 3, 4, 6
    CHANNELS = {GREY: 1, COLOUR: 3, PALETTE: 1, GREY_ALPHA: 2, COLOUR_ALPHA: 4}

    @classmethod
    def can_read(cls, data: bytes) -> bool:
        return data[:8] == cls.MAGIC

    def read(self, data: bytes) -> Picture:
        if not self.can_read(data):
            raise ConversionError("not a .png file")
        header, palette, transparency, packed = self._chunks(data)
        if len(header) != 13:
            raise ConversionError("a damaged .png header")
        width, height, bits, kind, _compression, _filter, interlaced = struct.unpack(">IIBBBBB", header)
        check_side(width, height)
        if kind not in self.CHANNELS or bits not in (8, 16) or (kind == self.PALETTE and bits != 8):
            raise ConversionError(f"a .png of {bits} bits and colour type {kind}, which this reader doesn't take")
        if interlaced:
            raise ConversionError("an interlaced .png (save it without interlacing)")
        sample_bytes = bits // 8
        pixel_bytes = self.CHANNELS[kind] * sample_bytes
        row_bytes = width * pixel_bytes
        expected = (row_bytes + 1) * height
        if expected > SafetyLimits.LARGEST_MAP_BYTES * 2:
            raise ConversionError("too large to read as a .png")
        try:
            unpacker = zlib.decompressobj()
            filtered = unpacker.decompress(packed, expected)
        except zlib.error:
            raise ConversionError("its packed pixels are damaged")
        if len(filtered) != expected:
            raise ConversionError("cut off inside its pixels")
        rows = self._unfilter(filtered, height, row_bytes, pixel_bytes)
        samples = b"".join(rows)
        if sample_bytes == 2:
            samples = samples[0::2]        # the high byte of each 16-bit sample
        rgba = self._to_rgba8(samples, width, height, kind, palette, transparency)
        return Picture(pixel_format.RGBA8, width, height, [rgba], read_as=f"png, {bits} bits")

    def _chunks(self, data: bytes) -> Tuple[bytes, bytes, bytes, bytes]:
        """The header, palette, palette transparency and joined pixel chunks of the file."""
        header = palette = transparency = b""
        packed: List[bytes] = []
        position = 8
        while position + 8 <= len(data):
            length, name = struct.unpack_from(">I4s", data, position)
            body = data[position + 8:position + 8 + length]
            if len(body) != length:
                raise ConversionError("cut off inside a .png chunk")
            if name == b"IHDR":
                header = body
            elif name == b"PLTE":
                palette = body
            elif name == b"tRNS":
                transparency = body
            elif name == b"IDAT":
                packed.append(body)
            elif name == b"IEND":
                break
            position += 12 + length
        return header, palette, transparency, b"".join(packed)

    @staticmethod
    def _unfilter(filtered: bytes, height: int, row_bytes: int, pixel_bytes: int) -> List[bytes]:
        """Undoes PNG's per-row filters. `left` is the same channel of the pixel before, `up` the row above."""
        rows: List[bytes] = []
        above = bytes(row_bytes)
        low_bits = int.from_bytes(b"\x7f" * row_bytes, "big")
        high_bits = int.from_bytes(b"\x80" * row_bytes, "big")
        position = 0
        for _ in range(height):
            kind = filtered[position]
            raw = filtered[position + 1:position + 1 + row_bytes]
            position += row_bytes + 1
            if kind == 0:
                row = raw
            elif kind == 1:        # left: a running sum per channel, kept to a byte
                out = bytearray(row_bytes)
                for channel in range(pixel_bytes):
                    out[channel::pixel_bytes] = bytes(map((255).__and__, accumulate(raw[channel::pixel_bytes])))
                row = bytes(out)
            elif kind == 2:        # up: add the two rows byte by byte, as two big numbers without carries
                a, b = int.from_bytes(raw, "big"), int.from_bytes(above, "big")
                total = ((a & low_bits) + (b & low_bits)) ^ ((a ^ b) & high_bits)
                row = total.to_bytes(row_bytes, "big")
            elif kind in (3, 4):
                out = bytearray(raw)
                for i in range(row_bytes):
                    left = out[i - pixel_bytes] if i >= pixel_bytes else 0
                    up = above[i]
                    if kind == 3:
                        guess = (left + up) >> 1
                    else:          # Paeth: whichever of left, up and upper-left is nearest to left + up - upper-left
                        corner = above[i - pixel_bytes] if i >= pixel_bytes else 0
                        from_left, from_up = abs(up - corner), abs(left - corner)
                        from_corner = abs(left + up - 2 * corner)
                        guess = left if (from_left <= from_up and from_left <= from_corner) else \
                            (up if from_up <= from_corner else corner)
                    out[i] = (out[i] + guess) & 255
                row = bytes(out)
            else:
                raise ConversionError("a .png row filter that doesn't exist")
            rows.append(row)
            above = row
        return rows

    def _to_rgba8(self, samples: bytes, width: int, height: int, kind: int, palette: bytes,
                  transparency: bytes) -> bytes:
        if kind == self.PALETTE:
            if not palette or len(palette) % 3 or len(palette) > 3 * 256:
                raise ConversionError("a palette .png without a proper palette")
            colours = len(palette) // 3
            if max(samples, default=0) >= colours:
                raise ConversionError("a palette .png that points outside its palette")
            alpha = transparency + b"\xff" * (colours - len(transparency))
            out = bytearray(len(samples) * 4)
            for channel in range(3):
                out[channel::4] = samples.translate(palette[channel::3] + bytes(256 - colours))
            out[3::4] = samples.translate(alpha[:colours] + bytes(256 - colours))
            return bytes(out)
        order = {self.GREY: "L", self.COLOUR: "RGB", self.GREY_ALPHA: "LA", self.COLOUR_ALPHA: "RGBA"}[kind]
        return PlainPixels.to_rgba8(samples, width, height, order)
