"""How long an archive stays open once it has been read from."""
from __future__ import annotations

from typing import Any, Callable, Optional


class KeptOpen:
    """An archive on the disk: opened when it is first read from, and then kept, for reading its list takes time."""

    def __init__(self, open_archive: Callable[[], Any]) -> None:
        self._open_archive = open_archive
        self._opened: Any = None

    def get(self) -> Any:
        if self._opened is None:
            self._opened = self._open_archive()
        return self._opened

    def close(self) -> None:
        opened, self._opened = self._opened, None
        if opened is not None:
            opened.close()


class LastOpened:
    """Archives that lie in other archives. Each is held whole, so only the one that was read from last is kept."""

    def __init__(self) -> None:
        self._whose: Optional[object] = None
        self._opened: Any = None

    def get(self, whose: object, open_archive: Callable[[], Any]) -> Any:
        """whose: what tells this archive from the others."""
        if whose is not self._whose:
            self.close()                    # its memory is needed
            opened = open_archive()
            self.close()                    # reading it can have opened the archive around it
            self._whose, self._opened = whose, opened
        return self._opened

    def close(self) -> None:
        opened, self._whose, self._opened = self._opened, None, None
        if opened is not None:
            opened.close()
