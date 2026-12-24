"""The games that only a ripper opens, for one import: their folder is looked through like any other, and what the
ripper wrote of it counts as files in it."""
from __future__ import annotations

from pathlib import Path
from typing import Callable, Dict, Iterator, List, Optional, Set, Tuple

from ..errors import ConversionError
from ..safety_limits import SafetyLimits
from ..sources.folder_source import FolderSource
from ..sources.known_games import KnownGame
from ..sources.source_file import SourceFile
from .level_lists import LevelLists
from .ripped_game import RippedGame
from .ripper import Ripper
from .ripper_list import KnownRipper, RipperList
from .wanted_names import WantedNames


class LockedGames:
    """Closed after the import; what the rippers wrote is gone then."""

    def __init__(self, about: str, work_in: Path, get_ripper: Optional[Callable[[KnownRipper], Optional[Path]]] = None,
                 should_stop: Optional[Callable[[], bool]] = None, levels: Optional[LevelLists] = None) -> None:
        """about: "camos" or "gloves", what the import is after. work_in: where the rippers may write.
        levels: what is known already of the games' level files (see OpenedPlaces).
        get_ripper: gives the folder with this ripper's program; None when it isn't there and mustn't be fetched. It
        is asked when the first game that needs it is met."""
        self._about = about
        self._work_in = work_in
        self._get_ripper = get_ripper
        self._should_stop = should_stop
        self._levels = levels or LevelLists()
        self._opened: Dict[Path, RippedGame] = {}
        self.to_try_again: Set[Path] = set()                # no ripper, or it failed: not done with these
        self.refused: List[Tuple[str, str]] = []            # (what, why), for the log
        self.left_closed: List[str] = []                    # see UnopenedGames

    def opens(self, game: KnownGame) -> bool:
        return (self._get_ripper is not None and game.is_locked_for(self._about)
                and RipperList.for_game(game.title) is not None)

    @staticmethod
    def gets_from(folder: Path, path: Path) -> bool:
        """True for the level files in the folder of a game that is opened here: the ripper has them all, and nothing
        else could read them."""
        return path.suffix.lower() == Ripper.LEVEL_ENDING and folder in path.parents

    def advice(self, game: KnownGame) -> str:
        """For a game that is opened here; "" for any other."""
        if not self.opens(game):
            return ""
        ripper = RipperList.for_game(game.title).title
        return (f"{game.title}: this tool doesn't open its files itself. {ripper}, a program other people make for "
                "that, does it here. It can take many minutes.")

    def files_of(self, folder: Path, game: KnownGame) -> List[SourceFile]:
        """What the ripper writes of the game in this folder, by paths that are the same each time. That can take many
        minutes. Raises ConversionError when the ripper isn't there or gave nothing at all."""
        known = RipperList.for_game(game.title)
        programs = self._get_ripper(known)
        if programs is None:
            self.to_try_again.add(folder)
            raise ConversionError(game.advice(self._about))
        ripped = self._opened[folder] = RippedGame(
            self._work_in,
            lambda work: known.start_on(game.title, folder, work, SafetyLimits.LEAST_FREE_ON_DISK, [programs],
                                        self._should_stop),
            WantedNames(camos=self._about == "camos", arms=self._about == "gloves"),
            lambda ripper: self._levels.of(folder, ripper))
        try:
            written = ripped.write()
        except BaseException:
            self.to_try_again.add(folder)
            raise
        if written is None:
            self.to_try_again.add(folder)
            raise ConversionError(f"{known.title} can't be started on this computer. {game.advice(self._about)}")
        for level, why in ripped.refused:
            self.refused.append((f"{folder.name}/{level}", why))
        if ripped.failed_at_everything:
            self.to_try_again.add(folder)
        return list(self._each_once(written))

    @staticmethod
    def _each_once(written: Path) -> Iterator[SourceFile]:
        """A ripper makes a folder for each level. Which level a thing was found in first says nothing about it, and
        may be another one after the game's next update: so it isn't part of the path."""
        seen: Set[str] = set()
        for _path, file in FolderSource(written).files():
            _level, _slash, file.path = file.path.partition("/")
            if file.path and file.path.lower() not in seen:
                seen.add(file.path.lower())
                yield file

    def close(self) -> None:
        for ripped in self._opened.values():
            ripped.close()
        self._opened.clear()

    def __enter__(self) -> "LockedGames":
        return self

    def __exit__(self, *_) -> None:
        self.close()


class UnopenedGames(LockedGames):
    """The locked games during a look at what is there: none is opened, for that takes many minutes and may need a
    download. The player has been told that the conversion does it (see LockedGames.advice)."""

    def files_of(self, folder: Path, game: KnownGame) -> List[SourceFile]:
        self.left_closed.append(folder.name)
        return []
