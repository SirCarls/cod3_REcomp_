"""Files inside the zip archives Call of Duty games keep their loose files in: .iwd (Call of Duty 2 to Black Ops,
Modern Warfare 2 and 3), .pk3 (Call of Duty and United Offensive), and plain .zip packs."""
from __future__ import annotations

import lzma
import struct
import zipfile
import zlib
from pathlib import Path
from typing import BinaryIO, Callable, Iterable, Iterator, Optional

from ..errors import ConversionError
from .archive import Archive, ArchiveEntry
from .source_file import SourceFile


class ArchiveSource(Archive):
    """The files in a zip archive: the games' own .iwd and .pk3, and packs in a .zip."""
    OF_A_GAME = (".iwd", ".pk3")
    ENDINGS = OF_A_GAME + (".zip",)
    # What Python says of a damaged archive, or of one packed in a way it doesn't know. (A NotImplementedError is a
    # RuntimeError, and a name that is no text a ValueError.)
    CANT_BE_READ = (zipfile.BadZipFile, zlib.error, lzma.LZMAError, struct.error, EOFError, OSError, RuntimeError,
                    ValueError)
    IS_LOCKED = 1                 # the flag of a file that needs a password

    def __init__(self, shown_as: str, is_a_games: bool, get_archive: Callable[[], zipfile.ZipFile],
                 lies_in: Optional[SourceFile] = None) -> None:
        """get_archive: gives the opened archive, each time a file of it is read (see kept_open.py)."""
        super().__init__(shown_as, lies_in)
        self._is_a_games = is_a_games
        self._get_archive = get_archive

    @classmethod
    def is_archive(cls, path: Path) -> bool:
        return path.suffix.lower() in cls.ENDINGS and zipfile.is_zipfile(path)

    def _source_file(self, path: str, entry: ArchiveEntry) -> SourceFile:
        file = super()._source_file(path, entry)
        if self._is_a_games:
            file.archive = self.shown_as
        return file

    def _entries(self) -> Iterator[ArchiveEntry]:
        try:
            entries = self._get_archive().infolist()
        except self.CANT_BE_READ:
            raise ConversionError("a damaged archive")
        for entry in entries:
            if not entry.is_dir():
                yield ArchiveEntry(entry.filename, entry.file_size, entry)

    def _read(self, entry: ArchiveEntry, count: int) -> bytes:
        return b"".join(self._read_some(entry, lambda handle: (handle.read(count),)))

    def _pieces(self, entry: ArchiveEntry) -> Iterator[bytes]:
        return self._read_some(entry, lambda handle: iter(lambda: handle.read(self.PIECE), b""))

    def _read_some(self, entry: ArchiveEntry, reads: Callable[[BinaryIO], Iterable[bytes]]) -> Iterator[bytes]:
        if entry.own.flag_bits & self.IS_LOCKED:
            raise ConversionError(self.LOCKED)
        try:
            with self._get_archive().open(entry.own) as handle:
                yield from reads(handle)
        except self.CANT_BE_READ as error:
            raise ConversionError(f"can't be unpacked, the archive may be damaged ({error or type(error).__name__})")
