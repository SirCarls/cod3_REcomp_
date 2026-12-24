"""Files inside the zip archives Call of Duty games keep their loose files in: .iwd (Call of Duty 2 to Black Ops,
Modern Warfare 2 and 3), .pk3 (Call of Duty and United Offensive), and plain .zip packs."""
from __future__ import annotations

import zipfile
from pathlib import Path
from typing import Callable, Iterator, Optional

from ..errors import ConversionError
from ..safety_limits import SafetyLimits
from .source_file import SourceFile


class ArchiveSource:
    ENDINGS = (".iwd", ".pk3", ".zip")

    def __init__(self, path: Path, shown_as: str) -> None:
        self.path = Path(path)
        self.shown_as = shown_as      # the archive's own path under the folder the player picked
        self._opened: Optional[zipfile.ZipFile] = None

    @classmethod
    def is_archive(cls, path: Path) -> bool:
        return path.suffix.lower() in cls.ENDINGS and zipfile.is_zipfile(path)

    def files(self, wants: Callable[[str], bool]) -> Iterator[SourceFile]:
        """The archive's entries that are wanted, by their path in small letters. Only the list is read here."""
        try:
            entries = self._archive().infolist()[:SafetyLimits.MOST_ARCHIVE_ENTRIES]
        except (zipfile.BadZipFile, OSError):
            return
        for entry in entries:
            name = entry.filename.replace("\\", "/")
            if entry.is_dir() or not wants(name.lower()):
                continue
            if name.startswith("/") or ".." in name.split("/"):
                continue                               # an entry that tries to name a place outside the archive
            file = SourceFile(f"{self.shown_as}/{name}", entry.file_size,
                              lambda entry=entry: self._read_entry(entry),
                              lambda count, entry=entry: self._read_head(entry, count))
            file.archive = self.shown_as
            yield file

    def _archive(self) -> zipfile.ZipFile:
        """The archive, opened once: its list of entries can be long, and reading it for every entry is slow."""
        if self._opened is None:
            self._opened = zipfile.ZipFile(self.path)
        return self._opened

    def _read_entry(self, entry: zipfile.ZipInfo) -> bytes:
        """One entry's bytes. Its unpacked size is capped while reading, whatever the archive's list claims."""
        if entry.file_size > SafetyLimits.LARGEST_SOURCE_BYTES:
            raise ConversionError(f"{entry.file_size} bytes, over {SafetyLimits.LARGEST_SOURCE_BYTES >> 20} MB")
        data = self._read_head(entry, SafetyLimits.LARGEST_SOURCE_BYTES + 1)
        if len(data) > SafetyLimits.LARGEST_SOURCE_BYTES:
            raise ConversionError("unpacks to more than its archive says")
        return data

    def _read_head(self, entry: zipfile.ZipInfo, count: int) -> bytes:
        """An entry's first bytes: `count` of them, or as many as it has."""
        try:
            with self._archive().open(entry) as handle:
                return handle.read(count)
        except (zipfile.BadZipFile, OSError, RuntimeError, NotImplementedError) as error:
            raise ConversionError(f"can't be unpacked ({type(error).__name__})")
