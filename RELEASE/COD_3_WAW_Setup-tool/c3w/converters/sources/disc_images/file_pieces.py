"""Where the bytes of one file lie in a disc image, and reading them from there."""
from __future__ import annotations

from typing import BinaryIO, Iterable, List, Tuple

from ...errors import ConversionError


class FilePieces:
    """A file on a disc is one piece of the image, or a few; in a console package it is many small ones."""

    def __init__(self, pieces: Iterable[Tuple[int, int]]) -> None:
        """pieces: (where it starts in the image, its bytes), in the file's order. Neighbours are joined."""
        joined: List[List[int]] = []
        for start, size in pieces:
            if joined and sum(joined[-1]) == start:
                joined[-1][1] += size
            else:
                joined.append([start, size])
        self._pieces: List[Tuple[int, int]] = [(start, size) for start, size in joined]
        self.size = sum(size for _start, size in self._pieces)

    def read(self, image: BinaryIO, start: int, count: int) -> bytes:
        """`count` bytes of the file from `start` on; fewer at its end."""
        found = []
        for piece_start, size in self._pieces:
            if count <= 0:
                break
            if start >= size:
                start -= size
                continue
            image.seek(piece_start + start)
            wanted = min(count, size - start)
            data = image.read(wanted)
            if len(data) != wanted:
                raise ConversionError("the disc image is cut short")
            found.append(data)
            start, count = 0, count - wanted
        return b"".join(found)
