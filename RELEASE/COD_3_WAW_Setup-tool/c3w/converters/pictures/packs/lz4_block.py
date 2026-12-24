"""Unpacks one block that was packed with LZ4. Written from the description of the packed form
(github.com/lz4/lz4, doc/lz4_Block_format.md); no code of the LZ4 library is used."""
from __future__ import annotations

from ...errors import ConversionError


class Lz4Block:
    """A block is a row of steps: "take these next bytes as they are", then "repeat what was unpacked so far, from this
    far back". The last step has only the first half."""
    MORE = 15                         # a count this high goes on in the next bytes
    SHORTEST_REPEAT = 4

    @classmethod
    def unpack(cls, packed: bytes, size: int) -> bytes:
        """size: how many bytes it has to unpack to."""
        out, at, end = bytearray(), 0, len(packed)
        try:
            while at < end:
                step = packed[at]
                count, at = cls._count(packed, at + 1, step >> 4)
                if at + count > end:
                    raise IndexError
                out += packed[at:at + count]
                at += count
                if at == end:
                    break
                back = packed[at] | packed[at + 1] << 8
                count, at = cls._count(packed, at + 2, step & cls.MORE)
                count += cls.SHORTEST_REPEAT
                if not 0 < back <= len(out):
                    raise ConversionError("a packed block that repeats what isn't there")
                if len(out) + count > size:
                    break
                cls._repeat(out, back, count)
        except IndexError:
            raise ConversionError("a packed block that is cut short") from None
        if len(out) != size or at != end:
            raise ConversionError("a packed block of another size than its file says")
        return bytes(out)

    @classmethod
    def _count(cls, packed: bytes, at: int, count: int) -> tuple:
        """(the count, where the next thing is)"""
        if count == cls.MORE:
            while True:
                more = packed[at]
                at += 1
                count += more
                if more != 255:
                    break
        return count, at

    @staticmethod
    def _repeat(out: bytearray, back: int, count: int) -> None:
        start = len(out) - back
        if back >= count:
            out += out[start:start + count]
        else:                         # it repeats itself
            piece = bytes(out[start:])
            out += (piece * (count // back + 1))[:count]
