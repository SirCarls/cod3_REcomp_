"""What the player's places are called. The name is part of what tells the camos of one place from those of another, and
folders called "camos" or "main" are many."""
from __future__ import annotations

from itertools import count
from pathlib import Path
from typing import Dict, Iterable, Iterator, Optional, Set

from .archive_parts import ArchiveParts
from .file_holder import FileHolder
from .xpak_source import XpakSource


class Pack:
    """The folder or archive that a place is. A picture or a model that is picked on its own belongs to the folder it is
    in, just as when that folder is picked."""

    def __init__(self, place: Path) -> None:
        start = ArchiveParts.opened_by(Path(place))              # another file only for a later part of an archive
        if Path(place).is_dir():
            self.path, self.name = Path(place).absolute(), Path(place).name
        elif self.holds_files(start):
            self.path, self.name = start.absolute(), ArchiveParts.title_of(start)
        else:
            self.path = Path(place).absolute().parent
            self.name = self.path.name

    @staticmethod
    def holds_files(path: Path) -> bool:
        return path.suffix.lower() == XpakSource.ENDING or FileHolder.on_disk(path) is not None

    def names(self) -> Iterator[str]:
        """Its own, then longer ones for when another pack has that: "camos (Downloads)", with the folder it lies in."""
        yield self.name
        for folder in self.path.parents:
            if folder.name:
                yield f"{self.name} ({folder.name})"
        for number in count(2):
            yield f"{self.name} ({number})"


class PackNames:
    """The names of several places together. The first with a name keeps it as it is, a later one gets a longer one."""

    def __init__(self, places: Iterable[Path] = (), longer: Optional[Dict[Path, str]] = None) -> None:
        """longer: the places that got a longer name before, with it: they keep it, whichever other places went."""
        self.longer: Dict[Path, str] = {}
        self._names: Dict[Path, str] = {}                # a pack's path -> its name
        self._taken: Set[str] = set()                    # those names, in small letters
        for place, name in (longer or {}).items():
            self._give(Pack(place).path, name)
            self.longer[place] = name
        for place in places:
            self.add(place)

    def add(self, place: Path) -> None:
        if place in self.longer:
            return
        pack = Pack(place)
        if pack.path not in self._names:                 # (two pictures of one folder are of one pack)
            self._give(pack.path, next(name for name in pack.names() if name.lower() not in self._taken))
        if self._names[pack.path] != pack.name:
            self.longer[place] = self._names[pack.path]

    def of(self, place: Path) -> str:
        return self.longer.get(place) or Pack(place).name

    def _give(self, pack: Path, name: str) -> None:
        self._names[pack] = name
        self._taken.add(name.lower())
