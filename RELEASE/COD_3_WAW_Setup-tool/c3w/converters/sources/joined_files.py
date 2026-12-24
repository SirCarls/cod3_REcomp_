"""Several files, one behind the other, as one open file."""
from __future__ import annotations

import io
from itertools import accumulate
from pathlib import Path
from typing import BinaryIO, List, Sequence


class JoinedFiles(io.RawIOBase):
    """For archives that were only cut, "game.iso.001" and "game.iso.002": nothing is copied, and only what is asked for
    is read."""

    def __init__(self, paths: Sequence[Path]) -> None:
        super().__init__()
        self._files: List[BinaryIO] = []
        try:
            for path in paths:
                self._files.append(open(path, "rb"))
            self._ends = list(accumulate(file.seek(0, io.SEEK_END) for file in self._files))
        except BaseException:
            self.close()
            raise
        self._at = 0

    @classmethod
    def opened(cls, paths: Sequence[Path]) -> BinaryIO:
        """As an open file that gives all that it is asked for in one go; closing it closes the files."""
        return open(paths[0], "rb") if len(paths) == 1 else io.BufferedReader(cls(paths))

    def readable(self) -> bool:
        return True

    def seekable(self) -> bool:
        return True

    def tell(self) -> int:
        return self._at

    def seek(self, offset: int, whence: int = io.SEEK_SET) -> int:
        start = {io.SEEK_SET: 0, io.SEEK_CUR: self._at, io.SEEK_END: self._ends[-1]}[whence]
        self._at = max(0, start + offset)
        return self._at

    def readinto(self, buffer) -> int:
        """Up to the end of the file that this place is in."""
        for file, end in zip(self._files, self._ends):
            if self._at < end:
                file.seek(self._at - end, io.SEEK_END)
                count = file.readinto(memoryview(buffer)[:end - self._at])
                self._at += count
                return count
        return 0

    def close(self) -> None:
        for file in self._files:
            file.close()
        super().close()
