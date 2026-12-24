"""Reads xmodel/<model>: the names of the files a model is made of."""
from __future__ import annotations

from typing import List

from ...byte_stream import ByteStream
from ...errors import ConversionError
from ...safety_limits import SafetyLimits
from .file_version import FileVersion


class ModelFile:
    """Reads xmodel/<model>: the names of the files a model is made of."""
    # A model is kept once for every distance it is seen from.
    DETAIL_LEVELS = {FileVersion.FIRST_GAME: 3, FileVersion.SECOND_GAME: 4}
    SIZE_BYTES = 24                                   # two corners of the box around the model
    BYTES_PER_HIT_TRIANGLE, HIT_SURFACE_END = 48, 36  # what bullets hit; not needed here

    def __init__(self, data: bytes) -> None:
        stream = ByteStream(data, "an xmodel file")
        self.version: int = FileVersion.read(stream, "an xmodel file")
        stream.skip(self.SIZE_BYTES if self.version == FileVersion.FIRST_GAME else 1 + self.SIZE_BYTES)
        levels = []
        for _ in range(self.DETAIL_LEVELS[self.version]):
            stream.skip(4)                            # the distance it is shown up to
            levels.append(stream.text())
        self._skip_hit_surfaces(stream)
        if not levels[0]:
            raise ConversionError("a model without surfaces")
        # The finest level is the first one. Its bones and its surfaces are files of the same name.
        self.part_name: str = levels[0]
        self.materials: List[str] = [stream.text() for _ in range(stream.number("H"))]

    def _skip_hit_surfaces(self, stream: ByteStream) -> None:
        stream.skip(4)                                # which level they were made from
        count = stream.number("I")
        if count > SafetyLimits.MOST_MODEL_CORNERS:
            raise ConversionError(f"{count} surfaces for bullets")
        for _ in range(count):
            stream.skip(stream.number("I") * self.BYTES_PER_HIT_TRIANGLE + self.HIT_SURFACE_END)
