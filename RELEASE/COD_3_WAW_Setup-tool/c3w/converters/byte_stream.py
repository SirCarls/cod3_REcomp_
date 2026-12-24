"""Reads a file from front to back, with ByteCursor's check on every step."""
from __future__ import annotations

import struct
from typing import Union

from .byte_cursor import ByteCursor
from .errors import ConversionError


class ByteStream:
    LONGEST_TEXT = 1024

    def __init__(self, data: bytes, what: str, start: int = 0) -> None:
        """what: for the error text, "a .semodel file"."""
        self._cursor = ByteCursor(data, what)
        self.at = start

    @property
    def left(self) -> int:
        """Bytes not read yet."""
        return len(self._cursor.data) - self.at

    def take(self, layout: str) -> tuple:
        """The next numbers, as struct writes a layout ("H3f"), lowest byte first."""
        values = self._cursor.unpack("<" + layout, self.at)
        self.at += struct.calcsize("<" + layout)
        return values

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
