"""Unpacks one block that was packed with LZO1X. Written from the description of the packed form that comes with the
Linux kernel (Documentation/staging/lzo.rst); no code of the LZO library is used."""
from __future__ import annotations

from ...errors import ConversionError


class LzoBlock:
    """A block is a row of steps: "take these next bytes as they are" and "repeat what was unpacked so far, from this
    far back". The last bits of a repeat say how many bytes, up to 3, are taken as they are behind it."""
    AFTER_A_LONG_RUN = 4              # more bytes were taken as they are than a repeat's last bits can say
    FAR = 0x4000                      # a repeat of the far kind from exactly here is the end

    def __init__(self, packed: bytes, largest: int) -> None:
        """largest: how many bytes it may unpack to."""
        self._packed = packed
        self._largest = largest
        self._at = 0
        self._out = bytearray()

    @classmethod
    def unpack(cls, packed: bytes, largest: int) -> bytes:
        block = cls(packed, largest)
        try:
            block._go_through()
        except IndexError:
            raise ConversionError("a packed block that is cut short") from None
        return bytes(block._out)

    def _go_through(self) -> None:
        taken = self._first_run()
        while True:
            step = self._byte()
            if step < 16 and not taken:
                self._take(3 + self._long_count(step, 15))
                taken = self.AFTER_A_LONG_RUN
                continue
            if step >= 64:                            # 01LDDDSS and 1LLDDDSS
                count = 5 + (step >> 5 & 3) if step >= 128 else 3 + (step >> 5 & 1)
                back = (self._byte() << 3) + (step >> 2 & 7) + 1
                taken = step & 3
            elif step >= 32:                          # 001LLLLL
                count = 2 + self._long_count(step & 31, 31)
                far, taken = self._two_bytes()
                back = far + 1
            elif step >= 16:                          # 0001HLLL
                count = 2 + self._long_count(step & 7, 7)
                far, taken = self._two_bytes()
                back = self.FAR + ((step & 8) << 11) + far
                if back == self.FAR:
                    return
            elif taken == self.AFTER_A_LONG_RUN:      # 0000DDSS
                count, back = 3, (self._byte() << 2) + (step >> 2) + 2049
                taken = step & 3
            else:
                count, back = 2, (self._byte() << 2) + (step >> 2) + 1
                taken = step & 3
            self._repeat(count, back)
            self._take(taken)

    def _first_run(self) -> int:
        """A first byte above 17 is a count of bytes to take. Gives back what the next step has to know of it."""
        first = self._packed[0]
        if first <= 17:
            return 0
        self._at = 1
        self._take(first - 17)
        return min(first - 17, self.AFTER_A_LONG_RUN)

    def _byte(self) -> int:
        value = self._packed[self._at]
        self._at += 1
        return value

    def _two_bytes(self) -> tuple:
        """(how far back, how many bytes to take behind it)"""
        value = self._byte() | self._byte() << 8
        return value >> 2, value & 3

    def _long_count(self, count: int, most: int) -> int:
        """A count of 0 stands for more than fits: each byte 0 is 255 more, and the first other byte the rest."""
        if count:
            return count
        count = most
        while not (more := self._byte()):
            count += 255
            self._check_room(count)
        return count + more

    def _take(self, count: int) -> None:
        end = self._at + count
        if end > len(self._packed):
            raise ConversionError("a packed block that is cut short")
        self._check_room(count)
        self._out += self._packed[self._at:end]
        self._at = end

    def _repeat(self, count: int, back: int) -> None:
        start = len(self._out) - back
        if start < 0:
            raise ConversionError("a damaged packed block")
        self._check_room(count)
        if back >= count:
            self._out += self._out[start:start + count]
        else:                                         # it repeats what it is just writing
            piece = self._out[start:]
            self._out += (piece * (count // back + 1))[:count]

    def _check_room(self, count: int) -> None:
        if len(self._out) + count > self._largest:
            raise ConversionError("a packed block that unpacks to more than it may")
