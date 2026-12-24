"""Reads numbers out of untrusted bytes without ever stepping past their end."""
from __future__ import annotations

import struct

from .errors import ConversionError


class ByteCursor:
    """A view on a file's bytes. Every read is checked against the length first."""

    def __init__(self, data: bytes, what: str) -> None:
        self.data = data
        self.what = what   # for the error text: "a .dds header"

    def check(self, offset: int, count: int) -> None:
        if offset < 0 or count < 0 or offset + count > len(self.data):
            raise ConversionError(f"cut off in {self.what}")

    def unpack(self, layout: str, offset: int) -> tuple:
        self.check(offset, struct.calcsize(layout))
        return struct.unpack_from(layout, self.data, offset)

    def take(self, offset: int, count: int) -> bytes:
        self.check(offset, count)
        return self.data[offset:offset + count]
