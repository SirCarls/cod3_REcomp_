"""Reads materials/<material> of Call of Duty 2: which pictures a material uses. (The first game has no such files: a
material is the picture's name.)"""
from __future__ import annotations

from typing import Dict

from ...byte_stream import ByteStream
from ...errors import ConversionError
from ..material import Material


class MaterialFile:
    """Reads materials/<material> of Call of Duty 2: which pictures it uses."""
    PICTURE_COUNT_AT, PICTURES_AT = 0x34, 0x3C        # how many, and where in the file they start
    MOST_PICTURES = 64
    USES = {"colormap": Material.COLOUR, "normalmap": Material.NORMAL, "specularmap": Material.SPECULAR}

    def __init__(self, data: bytes) -> None:
        self._data = data
        count = self._stream(self.PICTURE_COUNT_AT).number("H")
        if count > self.MOST_PICTURES:
            raise ConversionError(f"a material with {count} pictures")
        rows = self._stream(self._stream(self.PICTURES_AT).number("I"))
        self.pictures: Dict[str, str] = {}            # use -> the picture's name in images/
        for _ in range(count):
            use_at, _filter, name_at = rows.take("3I")
            use = self.USES.get(self._stream(use_at).text().lower())
            if use is not None:
                self.pictures[use] = self._stream(name_at).text()

    def _stream(self, at: int) -> ByteStream:
        return ByteStream(self._data, "a material file", at)
