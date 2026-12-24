"""What a look through the player's files can turn up."""
from __future__ import annotations

from dataclasses import dataclass
from pathlib import Path
from typing import Tuple

from .catalog import Game


@dataclass(frozen=True)
class Finding:
    """Anything a look can turn up, and the file it was found in."""
    path: Path                   # the file or folder the player has


@dataclass(frozen=True)
class FoundDisc(Finding):
    """A game's disc, and whether the tool can build from it."""
    game: Game
    program: str                 # the checksum of its default.xex or default.xbe, which names the release
    release: str                 # "USA/Europe", "Germany", ... or "" when the game has a single one
    rank: int = 0                # among this game's releases, the lowest is built first
    problem: str = ""            # why the tool can't build from it, or ""
    languages: Tuple[str, ...] = ()      # codes (languages.py); () when the disc doesn't show them
    note: str = ""               # what a game built from it has or lacks
    unpacks_to: int = 0          # bytes it takes once unpacked; 0 when it isn't packed

    @property
    def usable(self) -> bool:
        return not self.problem


@dataclass(frozen=True)
class FoundPack(Finding):
    """A map pack of one game."""
    game: Game
    content_id: str
    name: str
    known: bool                  # it is in the catalog, so it can be added
    language: str = ""           # a code (languages.py); "" when it has no language or doesn't show it
    unpacks_to: int = 0          # its size in a .7z or .rar, which is unpacked first; 0 for others, .zip too


@dataclass(frozen=True)
class FoundUpdate(Finding):
    """A title update of one game."""
    game: Game


@dataclass(frozen=True)
class FoundPcPatch(Finding):
    """One of World at War's PC patches, whose map packs the Content page takes maps from."""
    title: str


@dataclass(frozen=True)
class NotUsable(Finding):
    """A file that is no use here, and why."""
    what: str                    # "A disc of another game", ...
    why: str
