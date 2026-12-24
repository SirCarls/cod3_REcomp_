"""Of files with the same name, the one that belongs to a given file: in what the player picked together with it, the
one in the nearest folder."""
from __future__ import annotations

import posixpath
from typing import Dict, Iterable, List, Optional

from .source_file import SourceFile


class NearestFile:
    """Finds the file of a name that lies closest to another one."""

    @classmethod
    def of(cls, files: Iterable[SourceFile], near: SourceFile, name: str) -> Optional[SourceFile]:
        """name: with its ending, in any letters."""
        candidates = [file for file in files if file.picked == near.picked and file.name.lower() == name.lower()]
        return min(candidates, key=lambda file: cls.distance(near, file), default=None)

    @staticmethod
    def distance(near: SourceFile, file: SourceFile) -> tuple:
        """Sorts files by how near their game folder is to that of `near`: the more of its path they share, the
        nearer."""
        shared = posixpath.commonprefix([near.game_folder.lower().split("/"), file.game_folder.lower().split("/")])
        return file.picked != near.picked, -len(shared)


class FilesByName:
    """Files to be found again by their names."""

    def __init__(self) -> None:
        self._files: Dict[str, List[SourceFile]] = {}

    def add(self, file: SourceFile) -> None:
        self._files.setdefault(file.name.lower(), []).append(file)

    def nearest(self, near: SourceFile, name: str) -> Optional[SourceFile]:
        return NearestFile.of(self._files.get(name.lower(), []), near, name)
