"""Reads and unpacks the next fast file while the tool is still busy with the one before."""
from __future__ import annotations

import threading
from typing import Optional

from ...sources.source_file import SourceFile
from .format_finder import FormatFinder
from .zone import Zone


class ZoneAhead:
    """One fast file on its way. A game has gigabytes of them, and searching one leaves time to read the next: that takes
    about a tenth off a look into a game (World at War, 2.4 GB of them: 91 s instead of 100)."""
    LARGEST_FILE_BYTES = 256 * 1024 * 1024         # two are held at once

    def __init__(self, file: SourceFile) -> None:
        self.file = file
        self._zone: Optional[Zone] = None
        self._error: Optional[Exception] = None
        self._thread = threading.Thread(target=self._open, daemon=True)
        self._thread.start()

    @classmethod
    def is_for(cls, file: SourceFile) -> bool:
        """Only for a file of its own on the disk: those of one archive have to be read one after the other."""
        return file.is_on_its_own and file.size <= cls.LARGEST_FILE_BYTES

    def _open(self) -> None:
        try:
            self._zone = FormatFinder.open_by_its_number(self.file)
        except Exception as error:                 # it belongs to whoever asks for the file
            self._error = error

    def zone(self) -> Optional[Zone]:
        """Waits until it is there. None for a file with a number this tool doesn't know (see FormatFinder). Raises
        what went wrong."""
        self._thread.join()
        if self._error is not None:
            raise self._error
        return self._zone
