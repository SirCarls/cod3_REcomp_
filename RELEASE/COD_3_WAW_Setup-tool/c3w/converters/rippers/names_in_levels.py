"""Which of a locked game's level files have a thing in them."""
from __future__ import annotations

import sys
from typing import Callable, Dict, Iterable, List, Set

from .level_content import LevelContent


class NamesInLevels:
    """Opening a level file takes up to some minutes, and most things of a game are in many of them. So as few as
    possible are opened: always the one next that has the most of what is still missing."""
    TRIES = 2                      # a thing that a level file can't give is asked of one more: only one may be damaged

    def __init__(self, contents: Iterable[LevelContent], kinds: Iterable[str]) -> None:
        """kinds: of what the names are kept, in the ripper's words; a level lists sounds, scripts and more."""
        kinds = tuple(kinds)
        self._levels: Dict[str, Dict[str, List[str]]] = {
            content.level: {kind: [sys.intern(name) for name in content.of(kind)] for kind in kinds}
            for content in contents}

    def __len__(self) -> int:
        """How many level files could be opened."""
        return len(self._levels)

    def all_of(self, kind: str) -> Set[str]:
        return {name for names in self._levels.values() for name in names[kind]}

    def collect(self, kind: str, wanted: Iterable[str], write: Callable[[str, List[str]], Set[str]]) -> None:
        """write: gets a level and names of things in it, and gives back the names that went wrong. Names that no
        level has are passed over."""
        missing = {name.lower(): self.TRIES for name in wanted}
        levels = {level: [name for name in names[kind] if name.lower() in missing]
                  for level, names in self._levels.items()}
        while missing:
            levels = {level: [name for name in names if name.lower() in missing] for level, names in levels.items()}
            level = max(sorted(levels), key=lambda each: len(levels[each]), default="")
            names = levels.pop(level, [])
            if not names:
                return
            failed = {name.lower() for name in write(level, names)}
            for name in {name.lower() for name in names}:
                missing[name] -= 1
                if name not in failed or not missing[name]:
                    del missing[name]
