"""One file of a disc image as an open file of its own, for programs' parts that want one (zipfile does)."""
from __future__ import annotations

import io
from typing import BinaryIO

from .file_pieces import FilePieces


class FileView(io.RawIOBase):
    """One file of a disc image as an open file of its own."""

    def __init__(self, image: BinaryIO, pieces: FilePieces) -> None:
        """image: stays open, and whoever opened it closes it."""
        super().__init__()
        self._image = image
        self._pieces = pieces
        self._at = 0

    def readable(self) -> bool:
        return True

    def seekable(self) -> bool:
        return True

    def tell(self) -> int:
        return self._at

    def seek(self, offset: int, whence: int = io.SEEK_SET) -> int:
        start = {io.SEEK_SET: 0, io.SEEK_CUR: self._at, io.SEEK_END: self._pieces.size}[whence]
        self._at = max(0, start + offset)
        return self._at

    def readinto(self, buffer) -> int:
        data = self._pieces.read(self._image, self._at, len(buffer))
        buffer[:len(data)] = data
        self._at += len(data)
        return len(data)
