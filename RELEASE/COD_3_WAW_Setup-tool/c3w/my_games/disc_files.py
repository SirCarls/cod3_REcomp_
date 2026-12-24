"""A game disc as the player has it: an image, or a folder its files were copied to."""
from __future__ import annotations

import os
from dataclasses import dataclass
from pathlib import Path
from typing import Iterator, Optional, Tuple

from ..xiso import XisoImage


@dataclass(frozen=True)
class DiscProgram:
    """What a disc is known by: its program, and the names of its other files."""
    name: str                    # one of DiscFiles.PROGRAMS, which tells the console
    data: bytes
    files: Tuple[str, ...] = ()


class DiscFiles:
    """Reads the few files at a disc's top that tell which game it is. Use it in a with statement."""

    PROGRAMS = ("default.xex", "default.xbe")
    MOST_BYTES = 64 << 20            # the biggest of these programs is under 20 MB

    def __init__(self, path: Path) -> None:
        self.path = Path(path)
        self._image: Optional[XisoImage] = None if self.path.is_dir() else XisoImage(self.path)

    def __enter__(self) -> "DiscFiles":
        return self

    def __exit__(self, *_) -> None:
        if self._image is not None:
            self._image.close()

    @classmethod
    def is_disc_folder(cls, folder: Path) -> bool:
        return any(cls._in_folder(folder, name) for name in cls.PROGRAMS)

    def read(self, name: str) -> Optional[bytes]:
        """The file's bytes, or None when the disc doesn't have it."""
        if self._image is not None:
            return self._image.read(name, self.MOST_BYTES) if self._image.find(name) else None
        file = self._in_folder(self.path, name)
        if file is None:
            return None
        with open(file, "rb") as opened:
            return opened.read(self.MOST_BYTES)

    def program(self) -> Optional[DiscProgram]:
        for name in self.PROGRAMS:
            data = self.read(name)
            if data is not None:
                return DiscProgram(name, data, tuple(self.names()))
        return None

    def names(self) -> Iterator[str]:
        """Its files, below its folders too ("textures/de/menu.tex"). A packed image tells only those at its top."""
        if self._image is not None:
            yield from (entry.path for entry in self._image.files)
            return
        for folder, folders, files in os.walk(self.path):            # follows no links
            folders.sort()
            yield from ((Path(folder) / file).relative_to(self.path).as_posix() for file in files)

    @staticmethod
    def _in_folder(folder: Path, name: str) -> Optional[Path]:
        """A copied disc can have its names in capitals, which matters on Linux."""
        exact = folder / name
        if exact.is_file():
            return exact
        try:
            return next((file for file in folder.iterdir() if file.name.lower() == name and file.is_file()), None)
        except OSError:
            return None
