"""A folder only one run of this tool uses at a time."""
from __future__ import annotations

import os
from pathlib import Path
from typing import BinaryIO, Optional


class FolderLock:
    """The system lets go of it when a program ends, however it ends, so it is never left behind."""

    def __init__(self, file: Path) -> None:
        self._file = Path(file)
        self._held: Optional[BinaryIO] = None

    def take(self) -> bool:
        """False when another run has it."""
        opened = open(self._file, "a+b")
        try:
            if os.name == "nt":
                import msvcrt
                opened.seek(0)
                msvcrt.locking(opened.fileno(), msvcrt.LK_NBLCK, 1)
            else:
                import fcntl
                fcntl.flock(opened.fileno(), fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError:
            opened.close()
            return False
        self._held = opened
        return True

    def let_go(self) -> None:
        if self._held is not None:
            self._held.close()
            self._held = None
