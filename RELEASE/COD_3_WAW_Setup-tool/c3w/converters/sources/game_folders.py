"""Which Calls of Duty are in the folders the player picked, for telling them what to expect."""
from __future__ import annotations

import os
from pathlib import Path
from typing import Callable, Iterable, Iterator, List, Optional, Tuple

from ..errors import ConversionError
from .disc_images.xbox_360_title import Xbox360Program
from .drive_borders import DriveBorders
from .folder_source import FolderSource
from .known_games import KnownGame, KnownGames


class GameFolders:
    """Looks at names, and into an Xbox 360's program: those in the picked folder and, when that is no game itself but
    holds some (Steam's "common" does), those in the folders in it. Never above the picked folder, never on another
    drive, and links are not followed."""
    MOST_FOLDERS = 500          # looked into in one picked folder

    def __init__(self, picked: Iterable[Path]) -> None:
        self.found: List[Tuple[Path, KnownGame]] = [game for folder in picked for game in self._games_in(Path(folder))]

    def advice(self, kind: str, say_instead: Callable[[KnownGame], str] = lambda _game: "") -> List[str]:
        """One line a game, about this kind of thing ("camos", "gloves"). The same game twice needs no two lines.
        say_instead: a better line for a game, or "" """
        return list(dict.fromkeys(say_instead(game) or game.advice(kind) for _folder, game in self.found))

    def without(self, kind: str) -> List[Path]:
        """The folders of the games that have none of this kind."""
        return [folder for folder, game in self.found if game.has_none(kind)]

    @classmethod
    def _games_in(cls, picked: Path) -> Iterator[Tuple[Path, KnownGame]]:
        files, folders = cls._names_in(picked)
        game = cls._game_of(picked, files, folders)
        if game:
            yield picked, game
            return
        borders = DriveBorders(picked)
        for folder in (picked / name for name in sorted(folders)[:cls.MOST_FOLDERS]):
            if borders.is_another_drive(folder):
                continue
            files, inner_folders = cls._names_in(folder)
            game = cls._game_of(folder, files, inner_folders)
            if game:
                yield folder, game

    @staticmethod
    def _game_of(folder: Path, files: List[str], folders: List[str]) -> Optional[KnownGame]:
        """By the names of a PC game's programs; by what an Xbox 360's program says, for all of those are called the
        same."""
        console_program = next((name for name in files if name.lower() == Xbox360Program.NAME), None)
        if console_program is not None:
            try:
                return KnownGames.with_number(
                    Xbox360Program.title(lambda count: FolderSource.read_head(folder / console_program, count)).game)
            except (ConversionError, ValueError):
                pass
        return KnownGames.with_program_among(files + folders)

    @staticmethod
    def _names_in(folder: Path) -> Tuple[List[str], List[str]]:
        """The names of the plain files and of the folders in it; none when it is no folder or can't be read."""
        files, folders = [], []
        if folder.is_symlink():
            return files, folders
        try:
            with os.scandir(folder) as entries:
                for entry in entries:
                    if entry.is_file(follow_symlinks=False):
                        files.append(entry.name)
                    elif entry.is_dir(follow_symlinks=False):
                        folders.append(entry.name)
        except OSError:
            pass
        return files, folders
