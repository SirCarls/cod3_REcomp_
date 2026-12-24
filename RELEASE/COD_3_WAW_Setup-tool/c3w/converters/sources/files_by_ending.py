"""Finds files by their ending, whether it is written in small letters or in capitals."""
from __future__ import annotations

import os
from pathlib import Path
from typing import List


class FilesByEnding:
    """The files with one ending in a folder and in all folders in it. To Linux "common.FF" and "common.ff" are two
    names, and a game that was copied there from a disc or from Windows can have either. No link to a folder is
    followed."""

    def __init__(self, folder: Path, ending: str) -> None:
        """ending: in small letters, with its dot."""
        self._folder = Path(folder)
        self._ending = ending

    def all(self) -> List[Path]:
        """In the order of their names."""
        return sorted(Path(folder) / name for folder, _folders, names in os.walk(self._folder) for name in names
                      if name.lower().endswith(self._ending))

    def without_ending(self, name: str) -> Path:
        """The file whose path in the folder is `name` and this ending. Where there is none, the path it would have."""
        path = self._folder / (name + self._ending)
        if not path.is_file() and path.parent.is_dir():
            for other in sorted(path.parent.iterdir()):
                if other.stem == path.stem and other.suffix.lower() == self._ending:
                    return other
        return path
