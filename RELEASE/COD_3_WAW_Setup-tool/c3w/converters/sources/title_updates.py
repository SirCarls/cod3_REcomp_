"""A game's update on an Xbox 360 brings files that replace some of its disc's."""
from __future__ import annotations

import re
from collections import defaultdict
from pathlib import Path
from typing import DefaultDict, Dict, Iterable, List, Tuple

from .archive import Archive
from .disc_images.xbox_package import PackageLabel
from .file_kinds import FileKinds
from .folder_source import FolderSource
from .source_file import SourceFile


class TitleUpdates:
    """What is in an update and on the disc is taken from the update alone. That holds for the disc that the update was
    made for; another edition's files are read as well. One is used for a whole import, so the disc and its update may
    be places of their own."""
    # Some games keep an update's files in a folder of their own, "tu00000000/patch.ff" for the disc's "patch.ff".
    FOLDER = re.compile(r"^tu[0-9a-f]{8}/")
    DEEPEST_LOOK = 4                    # as far as Content/<profile>/<title>/000B0000/<package>

    def __init__(self) -> None:
        # (game, edition) -> {path on the disc: the newest update that brought it}
        self._replaced: DefaultDict[Tuple[str, str], Dict[str, int]] = defaultdict(dict)

    @staticmethod
    def place_in_line(file: SourceFile) -> int:
        """To sort by: updates come before everything else, the newest first."""
        title = PackageLabel.title_of(file) if file.has_quick_head else None
        return -1 - title.version if title is not None and title.is_update else 0

    @classmethod
    def in_line(cls, places: Iterable[Path]) -> List[Path]:
        """The places the player picked: those with an update first, the newest first; else in their order."""
        places = list(places)
        return sorted(places, key=cls._place_of_picked) if len(places) > 1 else places

    @classmethod
    def is_in(cls, place: Path) -> bool:
        """True for an update, and for a folder that holds one."""
        return cls._place_of_picked(place) < 0

    @classmethod
    def _place_of_picked(cls, place: Path) -> int:
        """Only files that can be a package by their names are opened: a game has thousands of others."""
        try:
            files = FolderSource(place, cls.DEEPEST_LOOK).files()
            return min((cls.place_in_line(file) for _path, file in files if FileKinds.may_be_a_package(file.ending)),
                       default=0)
        except OSError:                             # the sweep will say what is wrong with it
            return 0

    def without_replaced(self, archive: Archive, files: List[SourceFile]) -> List[SourceFile]:
        """The files of this archive that no newer update has brought before."""
        title = archive.title
        if title is None:
            return files
        replaced = self._replaced[title.game, title.edition]
        version = title.version if title.is_update else -1              # any update is newer than the disc
        kept = [file for file in files if replaced.get(self._path_on_disc(archive, file), -2) < version]
        if title.is_update:
            replaced.update((self._path_on_disc(archive, file), version) for file in kept)
        return kept

    @classmethod
    def _path_on_disc(cls, archive: Archive, file: SourceFile) -> str:
        path = file.path[len(archive.shown_as) + 1:] if archive.shown_as else file.path
        return cls.FOLDER.sub("", path.lower())
