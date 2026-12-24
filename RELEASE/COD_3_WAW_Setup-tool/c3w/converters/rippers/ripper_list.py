"""The rippers in tables/rippers.json, and which of them opens a game."""
from __future__ import annotations

from pathlib import Path
from typing import Callable, Dict, Iterable, List, NamedTuple, Optional, Tuple, Type

from ..format_tables import FormatTables
from .open_asset_tools import OpenAssetTools
from .ripper import Ripper
from .ripper_program import RipperProgram


class KnownRipper(NamedTuple):
    """One line of the table: a program, where it comes from, and the games it opens."""
    title: str
    kind: Type[Ripper]
    page: str                           # where it comes from, for the player
    download: str                       # its name among the programs in data/dependencies.json
    programs: Tuple[str, ...]
    games: Dict[str, str]               # the game's title in games.json, and the ripper's word for it

    def start_on(self, title: str, game_folder: Path, work: Path, keep_free: int, folders: Iterable[Path],
                 should_stop: Optional[Callable[[], bool]] = None) -> Optional[Ripper]:
        """The ripper, ready for the game with this title; None when its program isn't in one of the folders.
        folders: where the setup tool keeps the programs it fetched, and the player's own input folder."""
        program = RipperProgram.find(self.programs, folders)
        if program is None:
            return None
        return self.kind(program, self.games[title], game_folder, work, keep_free, should_stop)


class RipperList:
    """The whole table, and the right line for a game."""
    KINDS: Dict[str, Type[Ripper]] = {"open_asset_tools": OpenAssetTools}

    @classmethod
    def all(cls) -> List[KnownRipper]:
        return [KnownRipper(row["title"], cls.KINDS[row["kind"]], row["page"], row["download"], tuple(row["programs"]),
                            row["games"])
                for row in FormatTables.read("rippers")["rippers"]]

    @classmethod
    def for_game(cls, title: str) -> Optional[KnownRipper]:
        """The first that opens the game with this title in games.json; None when none does."""
        return next((ripper for ripper in cls.all() if title in ripper.games), None)
