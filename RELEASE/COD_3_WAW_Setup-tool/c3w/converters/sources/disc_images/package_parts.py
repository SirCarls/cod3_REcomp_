"""A console package in many parts: how an Xbox 360 keeps whole games and discs that were copied to it.

Beside the package's label, which has the name, lies a folder "<label>.data" with the files Data0000, Data0001 and so
on. Joined, and without the checksums among them, they are a disc image. Layout: Free60's page about SVOD, and Xenia's
reader of it (github.com/xenia-project/xenia, xcontent_container_device)."""
from __future__ import annotations

import io
import re
from pathlib import Path
from typing import BinaryIO, Dict, Optional

from ....xiso import MAGIC, SECTOR
from ...errors import ConversionError


class PackageParts(io.RawIOBase):
    """The parts as one open disc image. Only what is asked for is read, and a missing part costs only what is in it."""
    NAME = re.compile(r"(?:^|/)[^/]+\.data/data([0-9]{4})$", re.IGNORECASE)
    CHECKSUMS = 0x1000                             # bytes: one such block before each run of data, one before them all
    RUN = 0xCC * 0x1000                            # data between two blocks of checksums
    RUNS_IN_PART = 0xCB
    DATA_IN_PART = RUN * RUNS_IN_PART
    MAGIC_IN_DISC = 32 * SECTOR                    # where every Xbox disc has its magic

    def __init__(self, parts: Dict[int, Path], label: str) -> None:
        """parts: by their number. label: the package's name, for the player."""
        super().__init__()
        self._parts = parts
        self._label = label
        self._opened: Dict[int, BinaryIO] = {}
        self._at = 0
        self._left_out = 0                         # bytes at the disc's start that the package doesn't have
        self._left_out = self.MAGIC_IN_DISC - self._find_magic()

    @classmethod
    def opened(cls, parts: Dict[int, Path], label: str) -> BinaryIO:
        """As an open file that gives all that it is asked for in one go; closing it closes the parts."""
        return io.BufferedReader(cls(parts, label))

    # ---- which files are parts
    @classmethod
    def number_of(cls, path: str) -> Optional[int]:
        """The number of the part with this path; None when it is no part's."""
        found = cls.NAME.search(path)
        return int(found[1]) if found else None

    @classmethod
    def together_with(cls, first: Path) -> Dict[int, Path]:
        """All parts in the folder of the first."""
        found = {cls.number_of(path.as_posix()): path for path in first.parent.iterdir()
                 if path.is_file() and not path.is_symlink()}
        return {number: path for number, path in found.items() if number is not None}

    @classmethod
    def label_of(cls, path: str) -> str:
        """The package's name, by the path of one of its parts."""
        return path.replace("\\", "/").split("/")[-2][:-len(".data")]

    @classmethod
    def is_first_of_a_disc(cls, part: BinaryIO) -> bool:
        part.seek(0)
        return MAGIC in part.read(2 * cls.CHECKSUMS + cls.MAGIC_IN_DISC + len(MAGIC))

    def _find_magic(self) -> int:
        """How far into the parts' data it lies: some packages leave out the disc's empty start."""
        for sector in range(self.MAGIC_IN_DISC // SECTOR + 1):
            if self._data(sector * SECTOR, len(MAGIC)) == MAGIC:
                return sector * SECTOR
        raise ConversionError("a package in parts that is no Xbox disc")

    # ---- an open file
    def readable(self) -> bool:
        return True

    def seekable(self) -> bool:
        return True

    def tell(self) -> int:
        return self._at

    def seek(self, offset: int, whence: int = io.SEEK_SET) -> int:
        start = {io.SEEK_SET: 0, io.SEEK_CUR: self._at, io.SEEK_END: self._size()}[whence]
        self._at = max(0, start + offset)
        return self._at

    def readinto(self, buffer) -> int:
        empty = min(len(buffer), max(0, self._left_out - self._at))
        data = bytes(empty) if empty else self._data(self._at - self._left_out, len(buffer))
        buffer[:len(data)] = data
        self._at += len(data)
        return len(data)

    def _size(self) -> int:
        return self._left_out + (max(self._parts) + 1) * self.DATA_IN_PART

    def _data(self, at: int, count: int) -> bytes:
        """At most `count` bytes: fewer where a run ends. Nothing behind the last part."""
        number, in_part = divmod(at, self.DATA_IN_PART)
        run, in_run = divmod(in_part, self.RUN)
        if number > max(self._parts):
            return b""
        part = self._part(number)
        part.seek(self.CHECKSUMS + run * (self.CHECKSUMS + self.RUN) + self.CHECKSUMS + in_run)
        return part.read(min(count, self.RUN - in_run))

    def _part(self, number: int) -> BinaryIO:
        if number not in self._parts:
            raise ConversionError(f"the part Data{number:04} of {self._label} is missing: copy its whole .data folder")
        if number not in self._opened:
            self._opened[number] = open(self._parts[number], "rb")
        return self._opened[number]

    def close(self) -> None:
        for part in self._opened.values():
            part.close()
        self._opened.clear()
        super().close()
