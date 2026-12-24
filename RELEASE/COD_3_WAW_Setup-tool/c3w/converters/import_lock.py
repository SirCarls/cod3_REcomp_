"""Keeps two imports out of each other's way: the setup tool open twice, or its page and the command line at once."""
from __future__ import annotations

import os
import shutil
from pathlib import Path
from typing import IO, Optional

from .errors import ImportEnded


class ImportLock:
    """Held for as long as an import writes into a game's folder. Without it, the import that ends last would write a
    list that lacks what the other one made. It is the system's own lock on a small file, so it is free again as soon as
    the program that holds it ends, however that happens; the file itself stays and means nothing."""
    FILE = "import.lock"
    HELD_BY_ANOTHER = "another import into this game is still running; start this one again when that one is done"
    # What an import makes for as long as it runs: folders in the game's data folder, and files that are still being
    # written, there and in the lists' folders.
    OWN_FOLDERS = ("unpacking-*", "ripped-*")
    UNFINISHED_FILES = ("*.tmp", "camos/*.tmp", "arms/*.tmp", "arms/*/*.tmp", "unsure/*.tmp", "unsure/*/*.tmp")

    def __init__(self, folder: Path) -> None:
        """folder: the one with the game's lists."""
        self._path = Path(folder) / self.FILE
        self._file: Optional[IO[bytes]] = None

    def __enter__(self) -> "ImportLock":
        try:
            self._path.parent.mkdir(parents=True, exist_ok=True)
            self._file = open(self._path, "ab")
        except OSError:                               # a folder that can't be written to: the import finds out itself
            return self
        try:
            self._take(self._file)
        except (BlockingIOError, PermissionError):
            self._file.close()
            self._file = None
            raise ImportEnded(self.HELD_BY_ANOTHER) from None
        except OSError:                               # a drive without locks, as some in a network are
            return self
        self._remove_what_was_left_behind()
        return self

    def _remove_what_was_left_behind(self) -> None:
        """An import that was cut off, by a power cut say, couldn't tidy up. None is running now: the lock is ours.
        Only what carries the names of our own temporary things is removed, and no link is followed."""
        folder = self._path.parent
        for pattern in self.OWN_FOLDERS:
            for left in folder.glob(pattern):
                if left.is_dir() and not left.is_symlink():
                    shutil.rmtree(left, ignore_errors=True)
        for pattern in self.UNFINISHED_FILES:
            for left in folder.glob(pattern):
                if left.is_file() and not left.is_symlink() and not any(
                        parent.is_symlink() for parent in left.parents if folder in parent.parents):
                    try:
                        left.unlink()
                    except OSError:
                        pass

    @staticmethod
    def _take(file: IO[bytes]) -> None:
        if os.name == "nt":
            import msvcrt
            file.seek(0)
            msvcrt.locking(file.fileno(), msvcrt.LK_NBLCK, 1)
        else:
            import fcntl
            fcntl.flock(file, fcntl.LOCK_EX | fcntl.LOCK_NB)

    def __exit__(self, *_error) -> None:
        if self._file is not None:
            self._file.close()                        # and the lock goes with it
