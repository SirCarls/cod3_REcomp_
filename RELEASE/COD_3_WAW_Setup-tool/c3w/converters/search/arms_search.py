"""Finds the first-person arms in the player's files."""
from __future__ import annotations

import re
from typing import Callable, Iterator, List, Optional, Tuple

from ..models.found_model import FoundModel
from ..models.model_finder import ModelFinder
from ..sources.source_index import SourceIndex
from .arm_bones import ArmBones


class ArmsSearch:
    """By their names, as the games and those who export from them call them. A mod can call its arms anything, so
    where the files are no game's own, a model with the bones of two arms is found too, and put before the player."""
    EXPORTED_ARMS = re.compile(r"arm|hand|glove", re.IGNORECASE)
    ARMS_OF_A_GAME = re.compile(r"view.*(arm|hand|glove)", re.IGNORECASE)
    DOUBT = "Has two arms with fingers, but isn't named like a player's own arms."

    def __init__(self) -> None:
        self._finder = ModelFinder(self.EXPORTED_ARMS.search, self.ARMS_OF_A_GAME.search, ArmBones.are_among)

    @property
    def zone_pictures(self) -> Optional[dict]:
        return self._finder.zone_pictures

    @zone_pictures.setter
    def zone_pictures(self, value: Optional[dict]) -> None:
        self._finder.zone_pictures = value

    def find(self, index: SourceIndex, progress: Optional[Callable[[int, int], None]] = None) -> Iterator[FoundModel]:
        """See ModelFinder.find."""
        for model in self._finder.find(index, progress):
            if model.is_known_by_its_bones:
                model.doubt = self.DOUBT
            yield model

    @property
    def refused(self) -> List[Tuple[str, str]]:
        return self._finder.refused

    @property
    def notes(self) -> List[str]:
        return self._finder.notes
