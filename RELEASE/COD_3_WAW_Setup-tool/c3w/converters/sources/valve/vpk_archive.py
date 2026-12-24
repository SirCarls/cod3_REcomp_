"""Files inside .vpk archives, which the games made with Valve's engines keep theirs in. A large one is a list
("pak01_dir.vpk") with numbered parts beside it ("pak01_000.vpk"); a mod's is mostly one file with everything in it."""
from __future__ import annotations

import re
import zlib
from pathlib import Path
from typing import BinaryIO, Dict, Iterator, Optional

from ...errors import ConversionError
from ...safety_limits import SafetyLimits
from ..archive import Archive, ArchiveEntry
from ..source_file import SourceFile
from .vpk_tree import VpkPlace, VpkTree


class VpkFiles:
    """The open files of one archive: its list, and those of its parts that were asked for."""
    LIST_NAME = re.compile(r"_dir(?=\.vpk$)", re.IGNORECASE)

    def __init__(self, list_file: BinaryIO, list_path: Optional[Path]) -> None:
        """list_path: where the list lies, for its parts are beside it; None when it lies in another archive."""
        self._list_file = list_file
        self._list_path = list_path
        self._parts: Dict[int, BinaryIO] = {}
        try:
            self.tree = VpkTree.read(list_file)
        except BaseException:
            list_file.close()
            raise

    @classmethod
    def on_disk(cls, path: Path) -> "VpkFiles":
        return cls(open(path, "rb"), path)

    def read(self, place: VpkPlace, start: int, count: int) -> bytes:
        """So many of a file's bytes from there on, or as many as it has."""
        first = place.first_bytes[start:start + count]
        start, count = max(0, start - len(place.first_bytes)), count - len(first)
        count = min(count, place.count - start)
        if count <= 0:
            return first
        in_list = place.part == VpkTree.IN_THE_LIST_FILE
        file = self._list_file if in_list else self._part(place.part)
        file.seek(place.start + start + (self.tree.files_start if in_list else 0))
        rest = file.read(count)
        if len(rest) < count:
            raise ConversionError("its .vpk archive ends before it does: a damaged or unfinished download")
        return first + rest

    def _part(self, number: int) -> BinaryIO:
        if number not in self._parts:
            if self._list_path is None:
                raise ConversionError("lies in another part of its .vpk archive: unpack the archive around them "
                                      "yourself and pick the folder")
            name = self.LIST_NAME.sub(f"_{number:03d}", self._list_path.name)
            if name == self._list_path.name:
                raise ConversionError(f"lies in part {number} of its .vpk archive, and that has no parts")
            try:
                self._parts[number] = open(self._list_path.with_name(name), "rb")
            except FileNotFoundError:
                raise ConversionError(f"lies in {name}, and that isn't here") from None
        return self._parts[number]

    @property
    def folder(self) -> Optional[Path]:
        """Where the archive lies; None when that is in another archive."""
        return self._list_path.parent if self._list_path is not None else None

    def close(self) -> None:
        for file in (self._list_file, *self._parts.values()):
            file.close()
        self._parts.clear()


class VpkArchive(Archive):
    """The files in one .vpk archive."""
    ENDINGS = (".vpk",)
    READS_ANYWHERE = True

    def __init__(self, shown_as: str, get_files, lies_in: Optional[SourceFile] = None) -> None:
        """get_files: gives the opened VpkFiles, each time a file is read (see kept_open.py)."""
        super().__init__(shown_as, lies_in)
        self._get_files = get_files

    @property
    def lies_in_folder(self) -> Optional[Path]:
        return self._get_files().folder

    def _most_entries(self) -> int:
        return SafetyLimits.MOST_VPK_ENTRIES

    def _entries(self) -> Iterator[ArchiveEntry]:
        try:
            for path, place in self._get_files().tree.files():
                yield ArchiveEntry(path, place.size, place)
        except OSError as error:
            raise ConversionError(f"can't be read ({error.strerror})") from None

    def _source_file(self, path: str, entry: ArchiveEntry) -> SourceFile:
        file = super()._source_file(path, entry)
        file.archive = self.shown_as               # the game's own, so a picture's name is one that the game gave
        return file

    def _read_whole(self, entry: ArchiveEntry) -> bytes:
        data = super()._read_whole(entry)
        if zlib.crc32(data) != entry.own.checksum:
            raise ConversionError("damaged in its .vpk archive (let Steam check the game's files)")
        return data

    def _pieces(self, entry: ArchiveEntry) -> Iterator[bytes]:
        for start in range(0, entry.size, self.PIECE):
            yield self._read_part(entry, start, self.PIECE)

    def _read(self, entry: ArchiveEntry, count: int) -> bytes:
        return self._read_part(entry, 0, count)

    def _read_part(self, entry: ArchiveEntry, start: int, count: int) -> bytes:
        try:
            return self._get_files().read(entry.own, start, count)
        except OSError as error:
            raise ConversionError(f"can't be read ({error.strerror})") from None
