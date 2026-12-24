"""Every wanted file in the folders the player picked, found again by its place or by its name. A model says which
pictures it wears; this finds them, whether they lie beside the model or in one of the game's archives."""
from __future__ import annotations

import posixpath
from pathlib import Path
from typing import TYPE_CHECKING, Callable, Dict, Iterable, List, Optional, Tuple

from ..errors import Fault
from .archive_opener import ArchiveOpener
from .nearest_file import NearestFile
from .source_file import SourceFile
from .source_finder import SourceFinder

if TYPE_CHECKING:
    from ..rippers.locked_games import LockedGames


class SourceIndex:
    """Every wanted file in the folders the player picked, found again by its place or its name."""

    def __init__(self, picked: Iterable[Path], wants: Callable[[str], bool],
                 wants_beside: Optional[Callable[[str], bool]] = None,
                 archives: Optional[ArchiveOpener] = None, locked_games: Optional["LockedGames"] = None) -> None:
        """wants, wants_beside, archives, locked_games: see SourceFinder."""
        self.files: List[SourceFile] = []
        self.refused: List[Tuple[str, str]] = []     # (what, why), for the log
        self.cut_short = False                       # True when the file limit stopped the search
        self._by_path: Dict[tuple, SourceFile] = {}
        self._by_stem: Dict[str, List[SourceFile]] = {}
        self._by_folder: Dict[str, List[SourceFile]] = {}            # by the name of the folder they are in
        self._order: Dict[int, int] = {}                             # id of a file -> its place in self.files
        for folder in picked:
            finder = SourceFinder(folder, wants, wants_beside, archives=archives, locked_games=locked_games)
            for file in Fault.guard(finder.files(), lambda why: self.refused.append((folder.name, why))):
                self.add(file)
            self.refused.extend(finder.refused)
            self.cut_short = self.cut_short or finder.cut_short

    def add(self, file: SourceFile) -> None:
        """Takes in a file that was only found in one of the others."""
        self._order[id(file)] = len(self.files)
        self.files.append(file)
        self._by_path[file.picked, file.path.lower()] = file
        self._by_stem.setdefault(file.stem.lower(), []).append(file)
        self._by_folder.setdefault(posixpath.basename(file.folder).lower(), []).append(file)

    def beside(self, file: SourceFile, path: str) -> Optional[SourceFile]:
        """The file at `path`, seen from the folder `file` is in. A path that leads out of the picked folder, or from
        the top of a disk, finds nothing."""
        path = posixpath.normpath(posixpath.join(file.folder, path.replace("\\", "/")))
        return self._by_path.get((file.picked, path.lower()))

    def named(self, stem: str) -> List[SourceFile]:
        """Every file with this name, whatever its folder, ending and capitals."""
        return self._by_stem.get(stem.lower(), [])

    def of_game(self, near: SourceFile, folder: str, name: str) -> List[SourceFile]:
        """The files called `name` (with or without its ending) in a game's own folder of this kind ("xmodelparts"),
        whatever archive they are in. The one that the game `near` belongs to would use comes first: a later archive
        replaces the files of an earlier one."""
        name = name.lower()
        candidates = [file for stem in {name, posixpath.splitext(name)[0]} for file in self.named(stem)
                      if posixpath.basename(file.folder).lower() == folder
                      and name in (file.name.lower(), file.stem.lower())]
        return sorted(candidates, key=lambda file: (NearestFile.distance(near, file), -self._order[id(file)]))

    def nearest(self, near: SourceFile, name: str) -> Optional[SourceFile]:
        """See NearestFile."""
        return NearestFile.of(self.named(posixpath.splitext(name)[0]), near, name)

    def folder_of_game(self, near: SourceFile, folder: str) -> List[SourceFile]:
        """Every file in the folders of this kind of the game that `near` belongs to."""
        files = self._by_folder.get(folder, [])
        nearest = min((NearestFile.distance(near, file) for file in files), default=None)
        return [file for file in files if NearestFile.distance(near, file) == nearest]
