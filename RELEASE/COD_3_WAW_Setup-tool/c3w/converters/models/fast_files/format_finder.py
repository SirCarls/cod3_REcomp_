"""Tells which layout a fast file has.

The number in its head says it, for the editions this tool knows. Another edition or a patch can have another number
and still be laid out like one of them. So a file with an unknown number is read with every layout that is known: the
right one finds models whose joints, surfaces and materials all fit together, and a wrong one finds none."""
from __future__ import annotations

from typing import Dict, List, Optional

from ...errors import ConversionError
from ...sources.source_file import SourceFile
from .fast_file import FastFile
from .model_reader import ZoneModelReader
from .zone import Zone
from .zone_format import ZoneFormat, ZoneFormats


class FormatFinder:
    """Remembers what it found, for a game has hundreds of files with the same number."""
    MOST_TRIED = 6                    # files of one number; some hold no models, which says nothing about the layout

    def __init__(self) -> None:
        self.notes: List[str] = []                    # what the player should know, a line each
        self._found: Dict[bytes, ZoneFormat] = {}     # the start of a head -> its layout
        self._tried: Dict[bytes, int] = {}            # the same -> how many files of it told nothing

    def open(self, file: SourceFile) -> Zone:
        """The file, unpacked. Raises ConversionError when it is of a game this tool can't open. That shows in its
        first bytes, so such a file isn't read whole."""
        zone = self.open_by_its_number(file)
        if zone is not None:
            return zone
        head = file.read_head(FastFile.PEEK_BYTES)
        kind = FastFile.kind_of(head)
        if kind in self._found:
            return FastFile.open(file.read(), self._found[kind])
        if self._tried.get(kind, 0) == self.MOST_TRIED or not FastFile.may_be_opened(head):
            raise ConversionError(FastFile.why_not_opened(head))
        zone = self._read_by_what_fits(file.read(), FastFile.version_of(head))
        if zone is None:
            self._tried[kind] = self._tried.get(kind, 0) + 1
            raise ConversionError(FastFile.why_not_opened(head))
        self._found[kind] = zone.format
        self.notes.append(f"{file.path}: a fast file with a number this tool doesn't know ({zone.format.version}). It "
                          f"is laid out like those of {zone.format.full_name}, so it and its likes are read that way")
        return zone

    @staticmethod
    def open_by_its_number(file: SourceFile) -> Optional[Zone]:
        """The file, unpacked; None when the number in its head is none that this tool knows."""
        form = FastFile.known_format(file.read_head(FastFile.PEEK_BYTES))
        return FastFile.open(file.read(), form) if form is not None else None

    @classmethod
    def _read_by_what_fits(cls, data: bytes, version: bytes) -> Optional[Zone]:
        """The zone, by the layout that finds more whole models in it than any other; None when there is no such."""
        best, most, is_clear = None, 0, False
        for form in ZoneFormats.all():
            try:
                zone = FastFile.open(data, form.for_version(version))
            except ConversionError:
                continue
            count = cls._whole_models(zone)
            if count >= most:
                best, most, is_clear = zone, count, count > most
        return best if is_clear else None

    @staticmethod
    def _whole_models(zone: Zone) -> int:
        count = 0
        for place in zone.models():
            try:
                ZoneModelReader(zone, place)
                count += 1
            except ConversionError:
                continue
        return count
