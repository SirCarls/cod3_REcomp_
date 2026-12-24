"""What is read of the player's places only once, though the gloves and the camos are each looked for in all of them:
an archive's list and what was unpacked of it, and what a ripper says is in a game's level files."""
from __future__ import annotations

from pathlib import Path
from typing import Callable, Optional

from ..seven_zip import SevenZip
from .import_lock import ImportLock
from .rippers.level_lists import LevelLists
from .sources.archive_opener import ArchiveOpener
from .sources.pack_names import PackNames


class OpenedPlaces:
    """Made for one press or one look, and closed after it. A converter that is given none makes its own."""

    def __init__(self, get_seven_zip: Callable[[], Optional[SevenZip]], should_stop: Optional[Callable[[], bool]],
                 work_in: Path, pack_names: Optional[PackNames] = None) -> None:
        """get_seven_zip: see Converter. work_in: where archives are unpacked, if they have to lie on the disk.
        pack_names: what the places are called, where two could have the same name."""
        self.archives = ArchiveOpener(get_seven_zip, should_stop, work_in)
        self.archives.pack_names = pack_names or PackNames()
        self.levels = LevelLists()
        # Immutable picture metadata per (picked, fastfile_path.lower()) so camos skip re-inflating zones gloves read.
        self.zone_pictures: dict = {}
        self._work_in = work_in
        self._lock: Optional[ImportLock] = None

    def lock_game(self) -> None:
        """Keeps other imports out of the game until this is closed. It is one lock for all converters that share
        this, for whoever takes it anew clears away what an import has unpacked. Raises ImportEnded when another
        import runs."""
        if self._lock is None:
            lock = ImportLock(self._work_in)
            lock.__enter__()
            self._lock = lock

    def close(self) -> None:
        self.archives.close()
        lock, self._lock = self._lock, None
        if lock is not None:
            lock.__exit__()

    def __enter__(self) -> "OpenedPlaces":
        return self

    def __exit__(self, *_error) -> None:
        self.close()
