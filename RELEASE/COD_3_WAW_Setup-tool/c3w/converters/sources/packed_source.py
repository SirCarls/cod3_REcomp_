"""Files inside .rar and .7z archives, which 7-Zip reads for this tool (see unpacked_files.py)."""
from __future__ import annotations

from contextlib import closing
from pathlib import Path
from typing import Callable, Dict, Iterator, List, Optional

from ...seven_zip import PackedEntry, SevenZip, SevenZipError, SevenZipStopped
from ..errors import ConversionError, ImportEnded
from ..safety_limits import SafetyLimits
from .archive import Archive, ArchiveEntry
from .archive_parts import ArchiveParts
from .source_file import SourceFile
from .unpacked_files import UnpackedFiles


class EntryOrder:
    """Files of an archive in the order they will probably be read in."""

    def __init__(self) -> None:
        self._names: List[str] = []
        self._places: Dict[str, int] = {}

    def add(self, entry: PackedEntry) -> None:
        """At the end. A file that is in it already will be read once more, so its new place counts."""
        self._places[entry.name] = len(self._names)
        self._names.append(entry.name)

    def __contains__(self, entry: PackedEntry) -> bool:
        return entry.name in self._places

    def names_from(self, entry: PackedEntry) -> List[str]:
        """This file and all behind it."""
        return self._names[self._places[entry.name]:]


class PackedSource(Archive):
    """The files inside an archive, each to be read like a file on the disk."""
    ENDINGS = SevenZip.ENDINGS
    HAS_QUICK_HEADS = False

    def __init__(self, shown_as: str, get_files: Callable[[], UnpackedFiles],
                 lies_in: Optional[SourceFile] = None) -> None:
        """get_files: gives the opened archive, each time a file of it is read (see kept_open.py)."""
        super().__init__(shown_as, lies_in)
        self._get_files = get_files
        self._listed = EntryOrder()                # the files that were wanted, in the archive's order
        self._expected = EntryOrder()              # those that will be read, as far as that has been told

    @classmethod
    def is_archive(cls, path: Path) -> bool:
        return path.suffix.lower() in cls.ENDINGS and not ArchiveParts.is_a_later_one(path.name)

    def _entries(self) -> Iterator[ArchiveEntry]:
        try:
            entries = self._get_files().entries
        except SevenZipError as error:
            raise ConversionError(str(error))
        except SevenZipStopped:
            raise ImportEnded("it was stopped")
        for entry in entries:
            yield ArchiveEntry(entry.name, entry.size, entry)

    def _source_file(self, path: str, entry: ArchiveEntry) -> SourceFile:
        self._listed.add(entry.own)
        return super()._source_file(path, entry)

    def _expect(self, entry: ArchiveEntry) -> None:
        self._expected.add(entry.own)
        super()._expect(entry)

    def _pieces(self, entry: ArchiveEntry) -> Iterator[bytes]:
        if entry.own.is_locked:
            raise ConversionError(self.LOCKED)
        try:
            yield from self._get_files().pieces_of(entry.own, self.PIECE)
        except SevenZipError as error:
            raise ConversionError(str(error))
        except SevenZipStopped:
            raise ImportEnded("it was stopped")

    def _read(self, entry: ArchiveEntry, count: int) -> bytes:
        if entry.own.is_locked:
            raise ConversionError(self.LOCKED)
        if entry.size > SafetyLimits.LARGEST_SOURCE_BYTES:                  # too large to be held in memory
            return self._first_bytes(entry, count)
        order = self._expected if entry.own in self._expected else self._listed
        try:
            data = self._get_files().read(entry.own, order.names_from(entry.own))
        except SevenZipError as error:
            raise ConversionError(str(error))
        except SevenZipStopped:
            raise ImportEnded("it was stopped")
        if data is None:
            raise ConversionError("can't be unpacked (its archive is damaged there)")
        return data[:count]

    def _first_bytes(self, entry: ArchiveEntry, count: int) -> bytes:
        found = b""
        with closing(self._pieces(entry)) as pieces:                # 7-Zip ends as soon as there are enough
            for piece in pieces:
                found += piece
                if len(found) >= count:
                    break
        return found[:count]
