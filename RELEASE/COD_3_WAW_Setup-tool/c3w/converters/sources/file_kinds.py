"""What a file is, by its first bytes. Downloads and mods have files whose ending is wrong or missing."""
from __future__ import annotations

from typing import NamedTuple, Optional, Tuple

from ..format_tables import FormatTables


class FileKind(NamedTuple):
    """One line of the table: a kind of file that holds files, and how it is known."""
    name: str                              # in words, for the player
    holds_files: Optional[str]             # which reader looks inside it; None: it holds no files
    endings: Tuple[str, ...]
    starts: Tuple[Tuple[int, bytes], ...]  # (where in the file, the bytes there)

    def fits(self, head: bytes) -> bool:
        return any(head.startswith(start, at) for at, start in self.starts)


class FileKinds:
    """The list in tables/file_kinds.json."""
    _TABLE = FormatTables.read("file_kinds")
    ALL: Tuple[FileKind, ...] = tuple(
        FileKind(row["name"], row["holds_files"], tuple(row["endings"]),
                 tuple((at, bytes.fromhex(start)) for at, start in row["starts"])) for row in _TABLE["kinds"])
    _PACKAGES_ARE_READ_BY = "disc_image"
    LEFT_ALONE = frozenset(_TABLE["left_alone"])
    HEAD = max(at + len(start) for kind in ALL for at, start in kind.starts)       # bytes to read for asking

    @classmethod
    def tells_nothing(cls, ending: str) -> bool:
        """True for an ending that isn't in the list, and for a name without one."""
        return ending not in cls.LEFT_ALONE and cls.by_ending(ending) is None

    @classmethod
    def may_be_a_package(cls, ending: str) -> bool:
        """Whether a file with this ending can be a package an Xbox 360 downloaded: those have no ending of their own.
        Asked before a file is opened only to see that."""
        kind = cls.by_ending(ending)
        return cls.tells_nothing(ending) or (kind is not None and kind.holds_files == cls._PACKAGES_ARE_READ_BY)

    @classmethod
    def by_start(cls, head: bytes) -> Optional[FileKind]:
        return next((kind for kind in cls.ALL if kind.fits(head)), None)

    @classmethod
    def by_ending(cls, ending: str) -> Optional[FileKind]:
        return next((kind for kind in cls.ALL if ending in kind.endings), None)
