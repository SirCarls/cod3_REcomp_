"""Finds the rippers in folders that the player names, or that the setup tool unpacked them to."""
from __future__ import annotations

from pathlib import Path
from typing import Iterable, Iterator, Optional

from .ripper_list import KnownRipper
from .ripper_program import RipperProgram


class RipperFolders:
    """Finds the rippers in folders that the player names, or that the setup tool unpacked them to."""
    DEEPEST = 2                 # makers pack their program in a folder of the ripper's name, some in "bin" in that

    def __init__(self, folders: Iterable[Path]) -> None:
        self._folders = [Path(folder) for folder in folders]

    def folder_of(self, ripper: KnownRipper) -> Optional[Path]:
        """The folder with this ripper's program; None when it is in none of them. (See LockedGames' get_ripper.)"""
        program = RipperProgram.find(ripper.programs, (inner for folder in self._folders for inner in self._in(folder)))
        return program.path.parent if program else None

    @classmethod
    def _in(cls, folder: Path, depth: int = 0) -> Iterator[Path]:
        yield folder
        if depth < cls.DEEPEST and folder.is_dir():
            for inner in sorted(folder.iterdir()):
                if inner.is_dir() and not inner.is_symlink():
                    yield from cls._in(inner, depth + 1)
