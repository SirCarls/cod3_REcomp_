"""What every kind of archive does the same way: it lists the files that are wanted, by names that can't lead anywhere
but into the archive, and reads one of them when it is really needed."""
from __future__ import annotations

import re
from itertools import islice
from typing import Callable, Dict, Iterable, Iterator, NamedTuple, Optional, Tuple

from ..errors import ConversionError
from ..safety_limits import SafetyLimits
from .disc_images.xbox_360_title import Xbox360Title
from .source_file import SourceFile


class ArchiveEntry(NamedTuple):
    """One file in an archive."""
    name: str
    size: int
    own: object          # what this kind of archive knows the file by


class Archive:
    """What every kind of archive can do: list its files, and give their bytes."""
    ENDINGS: Tuple[str, ...] = ()
    DRIVE = re.compile(r"[A-Za-z]:")      # to Windows "C:evil.png" is a place on that drive
    LOCKED = "is locked with a password: unpack the archive yourself and pick the folder"
    PIECE = 4 * 1024 * 1024           # bytes at a time, of a large file
    HAS_QUICK_HEADS = True            # see SourceFile.has_quick_head
    READS_ANYWHERE = False            # whether _read_part is there, for a file's middle without all before it

    def __init__(self, shown_as: str, lies_in: Optional[SourceFile] = None) -> None:
        """lies_in: this archive as a file of the archive around it; None when it is a file on the disk."""
        self.shown_as = shown_as      # the archive's own path under the folder the player picked; "": it was picked
        self._lies_in = lies_in
        self._given: Dict[int, SourceFile] = {}                # the files by their places in the list
        self.title: Optional[Xbox360Title] = None              # known once the files are listed, for a console's

    def files(self, wants: Callable[[str], bool]) -> Iterator[SourceFile]:
        """The archive's files that are wanted, by their path in small letters. Only the list is read here."""
        for number, entry in enumerate(islice(self._entries(), self._most_entries())):
            path = entry.name.replace("\\", "/")
            if wants(path.lower()) and not self._leads_outside(path):
                # The same one each time: an archive that lies in this one is known by its file.
                if number not in self._given:
                    self._given[number] = self._source_file(path, entry)
                yield self._given[number]

    @classmethod
    def _leads_outside(cls, path: str) -> bool:
        """From the top of a disk or from another computer, on a drive of its own, or up out of the folder."""
        return path.startswith("/") or cls.DRIVE.match(path) is not None or ".." in path.split("/")

    def _source_file(self, path: str, entry: ArchiveEntry) -> SourceFile:
        file = SourceFile(f"{self.shown_as}/{path}" if self.shown_as else path, entry.size,
                          lambda: self._read_whole(entry), lambda count: self._read(entry, count),
                          lambda: self._expect(entry), lambda: self._checked_pieces(entry),
                          (lambda start, count: self._read_part(entry, start, count)) if self.READS_ANYWHERE else None)
        file.has_quick_head = self.HAS_QUICK_HEADS
        return file

    def _read_whole(self, entry: ArchiveEntry) -> bytes:
        """One file's bytes. Its size is capped while reading, whatever the archive's list claims."""
        if entry.size > SafetyLimits.LARGEST_SOURCE_BYTES:
            raise ConversionError(f"{entry.size} bytes, over {SafetyLimits.LARGEST_SOURCE_BYTES >> 20} MB")
        data = self._read(entry, SafetyLimits.LARGEST_SOURCE_BYTES + 1)
        if len(data) > SafetyLimits.LARGEST_SOURCE_BYTES:
            raise ConversionError("unpacks to more than its archive says")
        return data

    def _checked_pieces(self, entry: ArchiveEntry) -> Iterator[bytes]:
        """All of a file, however large. It ends when more comes than the archive's list says."""
        left = entry.size
        for piece in self._pieces(entry):
            left -= len(piece)
            if left < 0:
                raise ConversionError("unpacks to more than its archive says")
            yield piece
        if left:
            raise ConversionError("can't be unpacked, the archive may be damaged (it ends early)")

    def _most_entries(self) -> int:
        """How many files of its list are looked at."""
        return SafetyLimits.MOST_ARCHIVE_ENTRIES

    # What each kind of archive adds:
    def _entries(self) -> Iterable[ArchiveEntry]:
        """The files in it (no folders), in its own order; none when its list can't be read."""
        raise NotImplementedError

    def _read(self, entry: ArchiveEntry, count: int) -> bytes:
        """A file's first bytes: `count` of them, or as many as it has."""
        raise NotImplementedError

    def _read_part(self, entry: ArchiveEntry, start: int, count: int) -> bytes:
        """So many bytes from the middle of a file, or as many as it has there."""
        raise NotImplementedError

    def _pieces(self, entry: ArchiveEntry) -> Iterator[bytes]:
        """All of a file, some of it at a time."""
        raise NotImplementedError

    def _expect(self, entry: ArchiveEntry) -> None:
        """See SourceFile.expect. To read one of its files, this archive must be read from the one around it."""
        if self._lies_in is not None:
            self._lies_in.expect()
