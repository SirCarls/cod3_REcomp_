"""Which of a locked game's things are worth writing out, by their names alone: opening them all would take hours and
fill the disk. Whether such a thing really is a camo or a pair of arms is found out when it has been written."""
from __future__ import annotations

import re
from typing import Iterable, Set

from ..camos.picture_name import PictureName


class WantedNames:
    """Which of a locked game's things are worth writing out, by their names alone."""
    ARMS = re.compile(r"view.*(arm|hand|glove)|(arm|hand|glove).*view", re.IGNORECASE)

    def __init__(self, camos: bool, arms: bool) -> None:
        self._camos = camos
        self._arms = arms

    def pictures(self, names: Iterable[str]) -> Set[str]:
        """The camos among the names of a game's pictures."""
        return {name for name in names if self._camos and PictureName(name).names_a_guns_camo}

    def camo_lists(self, names: Iterable[str]) -> Set[str]:
        """All of them: each gun can have its own."""
        return set(names) if self._camos else set()

    def models(self, names: Iterable[str]) -> Set[str]:
        """The arms among the names of a game's models."""
        return {name for name in names if self._arms and self.ARMS.search(name)}
