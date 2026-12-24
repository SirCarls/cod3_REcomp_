"""Reads a file from front to back, with ByteCursor's check on every step."""
from __future__ import annotations

import struct
from typing import List, Union

from .byte_cursor import ByteCursor
from .errors import ConversionError


class ByteStream:
    """Reads a file from front to back and refuses every step past its end."""
    LONGEST_TEXT = 1024

    LOWEST_BYTE_FIRST, HIGHEST_BYTE_FIRST = "<", ">"       # as struct writes them; PCs, and the PS3 and Xbox 360

    def __init__(self, data: bytes, what: str, start: int = 0, byte_order: str = LOWEST_BYTE_FIRST) -> None:
        """what: for the error text, "a .semodel file"."""
        self.byte_order = byte_order
        self._cursor = ByteCursor(data, what)
        self.at = start

    @property
    def left(self) -> int:
        """Bytes not read yet."""
        return len(self._cursor.data) - self.at

    def take(self, layout: str) -> tuple:
        """The next numbers, as struct writes a layout ("H3f"), in the stream's byte order."""
        values = self._cursor.unpack(self.byte_order + layout, self.at)
        self.at += struct.calcsize(self.byte_order + layout)
        return values

    def rows(self, layout: str, count: int) -> List[tuple]:
        """The next `count` rows of numbers, each of the same layout."""
        layout = self.byte_order + layout
        return list(struct.iter_unpack(layout, self.bytes(struct.calcsize(layout) * count)))

    def number(self, layout: str) -> Union[int, float]:
        """The next single number."""
        return self.take(layout)[0]

    def text(self) -> str:
        """The next text, which ends with a 0 byte."""
        data = self._cursor.data
        end = data.find(b"\0", self.at, self.at + self.LONGEST_TEXT)
        if end < 0:
            raise ConversionError(f"a name without an end in {self._cursor.what}")
        text = data[self.at:end].decode("utf-8", errors="replace")
        self.at = end + 1
        return text

    def bytes(self, count: int) -> bytes:
        """The next bytes as they are."""
        data = self._cursor.take(self.at, count)
        self.at += count
        return data

    def skip(self, count: int) -> None:
        self._cursor.check(self.at, count)
        self.at += count
