"""All the addresses in one block of memory that the models of a zone have instead of the thing itself."""
from __future__ import annotations

from bisect import bisect_left
from collections import defaultdict
from typing import Dict, Hashable, List, NamedTuple, Sequence

from .model_reader import ZoneModelReader


class Wanted(NamedTuple):
    """One address that a model has instead of the thing itself."""
    address: int
    model: int                        # the first model that has it (its number in the file's order): the thing itself
                                      # is in this model or in an earlier one, never in a later one
    kind: Hashable                    # what must be there


class WantedAddresses:
    """All such addresses in one block of memory, in order."""

    def __init__(self, models: Sequence[ZoneModelReader], block: int) -> None:
        first_ones: Dict[int, Wanted] = {}
        for number, model in enumerate(models):
            for part in model.parts:
                if part.block == block and part.points_at is not None:
                    first_ones.setdefault(part.points_at, Wanted(part.points_at, number, part.kind))
        self._all: List[Wanted] = sorted(first_ones.values(), key=self._address_of)
        self._of_kind: Dict[Hashable, List[Wanted]] = defaultdict(list)
        for wanted in self._all:
            self._of_kind[wanted.kind].append(wanted)

    def between(self, low: int, high: int) -> List[Wanted]:
        """Those from `low` up to but not including `high`."""
        return self._cut(self._all, low, high)

    def of_kind(self, kind: Hashable, low: int, high: int) -> List[Wanted]:
        return self._cut(self._of_kind.get(kind, []), low, high)

    @staticmethod
    def _address_of(wanted: Wanted) -> int:
        return wanted.address

    @staticmethod
    def _cut(sorted_ones: List[Wanted], low: int, high: int) -> List[Wanted]:
        return sorted_ones[bisect_left(sorted_ones, (low,)):bisect_left(sorted_ones, (high,))]
