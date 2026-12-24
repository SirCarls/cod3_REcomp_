"""Where the few numbers this reader needs sit inside one of the game's own structures."""
from __future__ import annotations

import struct
from types import SimpleNamespace
from typing import Tuple, Union

from ...byte_stream import ByteStream


class StructLayout:
    """A field is (where it starts, its layout as struct writes it), or, for a row of smaller structures, (where it
    starts, their layout, how many)."""

    def __init__(self, size: int, **fields: Union[Tuple[int, str], Tuple[int, "StructLayout", int]]) -> None:
        """size: of the whole structure, in bytes."""
        self.size = size
        self.fields = fields

    def has(self, field: str) -> bool:
        return field in self.fields

    def offset(self, field: str) -> int:
        """Where in the structure the field starts."""
        return self.fields[field][0]

    def read(self, stream: ByteStream) -> SimpleNamespace:
        """The next structure of this kind, its fields by name. A field of several numbers is a tuple, one of several
        structures a list."""
        return self._in(stream.bytes(self.size), 0)

    def _in(self, data: bytes, start: int) -> SimpleNamespace:
        values = {}
        for name, (offset, layout, *count) in self.fields.items():
            if isinstance(layout, StructLayout):
                values[name] = [layout._in(data, start + offset + number * layout.size) for number in range(*count)]
            else:
                numbers = struct.unpack_from("<" + layout, data, start + offset)
                values[name] = numbers[0] if len(numbers) == 1 else numbers
        return SimpleNamespace(**values)
