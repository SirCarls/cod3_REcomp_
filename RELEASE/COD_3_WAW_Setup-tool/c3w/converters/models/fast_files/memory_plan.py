"""What one model puts into one block of the game's memory.

A pointer to something written earlier in a zone is an address in memory. The game fills its memory in the order of
the file, so once the start of a model is known, everything in it has a known address. Two things keep that from being
a plain count of bytes: the structures of models, materials and pictures go elsewhere, and a list starts on a round
address, so there are gaps."""
from __future__ import annotations

from typing import List, Tuple


class MemoryPlan:
    """What one model puts into one block of the game's memory, and how far apart its things lie."""
    ROUND = 16                        # the roundest address any list starts on

    def __init__(self) -> None:
        self._steps: List[Tuple[int, int]] = []

    def place(self, size: int, multiple_of: int = 1) -> int:
        """Puts the next thing down, on an address that is a multiple of `multiple_of`. Returns its number."""
        self._steps.append((size, multiple_of))
        return len(self._steps) - 1

    def addresses(self, start: int) -> List[int]:
        """Where everything lies when the first thing is at `start`; the last number is where it all ends."""
        found = []
        for size, multiple_of in self._steps:
            start = -(-start // multiple_of) * multiple_of
            found.append(start)
            start += size
        return found + [start]

    def starts_in_a_round(self) -> range:
        """The first thing's possible places between two of the roundest addresses."""
        return range(0, self.ROUND, self._steps[0][1] if self._steps else self.ROUND)
