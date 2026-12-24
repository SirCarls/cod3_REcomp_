"""The lists of what a locked game's level files hold, for as long as the gloves and the camos both need them."""
from __future__ import annotations

from pathlib import Path
from typing import Dict, List, NamedTuple, Tuple

from .names_in_levels import NamesInLevels
from .ripper import Ripper


class LevelList(NamedTuple):
    """One game's."""
    names: NamesInLevels
    refused: List[Tuple[str, str]]          # (level, why): what the ripper could not open


class LevelLists:
    """A ripper has to unpack every level file of the game to say what is in it, which takes minutes. What it said is
    kept, and asked for once however many converters want something of the game."""

    def __init__(self) -> None:
        self._known: Dict[Path, LevelList] = {}

    def of(self, game_folder: Path, ripper: Ripper) -> LevelList:
        """ripper: ready to work on this folder; it is only started when its list isn't known yet."""
        if game_folder not in self._known:
            kinds = (Ripper.MODEL, Ripper.MATERIAL, Ripper.PICTURE, *filter(None, [ripper.CAMO_LIST]))
            already_refused = len(ripper.refused)
            names = NamesInLevels(ripper.contents(), kinds)
            self._known[game_folder] = LevelList(names, ripper.refused[already_refused:])
            del ripper.refused[already_refused:]
        return self._known[game_folder]
