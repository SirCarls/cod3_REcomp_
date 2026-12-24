"""Opens fast files, the next one ahead of time, and keeps the last one open: what is in a zone is often asked for more than once, and unpacking
one can take seconds and hundreds of megabytes."""
from __future__ import annotations

from collections import deque
from typing import Deque, Iterable, List, Optional

from ...sources.source_file import SourceFile
from .format_finder import FormatFinder
from .zone import Zone
from .zone_ahead import ZoneAhead


class OpenZones:
    """Opens fast files and keeps the last one open, because unpacking one again takes seconds."""

    def __init__(self, in_this_order: Iterable[SourceFile] = ()) -> None:
        """in_this_order: the files that will be asked for, one after the other. Others may be asked for in between."""
        self._coming: Deque[SourceFile] = deque(in_this_order)
        self._ahead: Optional[ZoneAhead] = None
        self._formats = FormatFinder()
        self._last_file: Optional[SourceFile] = None
        self._last: Optional[Zone] = None

    @property
    def notes(self) -> List[str]:
        """See FormatFinder."""
        return self._formats.notes

    def open(self, file: SourceFile) -> Zone:
        """Raises ConversionError when it can't be opened."""
        if file is not self._last_file or self._last is None:
            self._last_file, self._last = None, None              # before the next one takes up memory too
            try:
                self._last = self._from_ahead(file) or self._formats.open(file)
                self._last_file = file
            finally:
                self._go_ahead_of(file)
        return self._last

    def _from_ahead(self, file: SourceFile) -> Optional[Zone]:
        if self._ahead is None or self._ahead.file is not file:
            return None
        ahead, self._ahead = self._ahead, None
        return ahead.zone()

    def _go_ahead_of(self, file: SourceFile) -> None:
        """Starts with the file that will be asked for after this one."""
        if self._coming and self._coming[0] is file:
            self._coming.popleft()
            if self._coming and ZoneAhead.is_for(self._coming[0]):
                self._ahead = ZoneAhead(self._coming[0])
