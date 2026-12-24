"""The outside of every file of Valve's second Source engine (".vtex_c", ".vmat_c", ".vcompmat_c"): a list of blocks,
each with a name of four letters."""
from __future__ import annotations

from typing import Dict, Optional, Tuple

from ...byte_cursor import ByteCursor
from ...errors import ConversionError


class ResourceFile:
    """One such file, held in memory."""
    HEADER_VERSION = 12
    MOST_BLOCKS = 64
    MAIN_BLOCK = b"DATA"

    def __init__(self, data: bytes) -> None:
        self._cursor = ByteCursor(data, "a file of the Source 2 engine")
        _file_bytes, header_version, _version, list_at, block_count = self._cursor.unpack("<IHHII", 0)
        if header_version != self.HEADER_VERSION or not 1 <= block_count <= self.MOST_BLOCKS:
            raise ConversionError("not a file of the Source 2 engine")
        self._places: Dict[bytes, Tuple[int, int]] = {}
        for number in range(block_count):
            row = 8 + list_at + 12 * number
            name, from_here, count = self._cursor.unpack("<4sII", row)
            self._cursor.check(row + 4 + from_here, count)
            self._places.setdefault(name, (row + 4 + from_here, count))

    @classmethod
    def looks_like_one(cls, data: bytes) -> bool:
        """Its first bytes say little, so the names of its blocks are looked at too."""
        try:
            return cls.MAIN_BLOCK in cls(data)._places
        except ConversionError:
            return False

    def block(self, name: bytes) -> Optional[bytes]:
        """None when it has none of that name."""
        return self._cursor.take(*self._places[name]) if name in self._places else None

    @property
    def main(self) -> bytes:
        main = self.block(self.MAIN_BLOCK)
        if main is None:
            raise ConversionError("a file of the Source 2 engine with nothing in it")
        return main

    @property
    def behind_main(self) -> bytes:
        """What follows the main block; a picture's levels lie there."""
        at, count = self._places[self.MAIN_BLOCK]
        return self._cursor.data[at + count:]
