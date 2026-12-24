"""What is in the pool, place by place, as far as it has been looked at."""
from __future__ import annotations

from pathlib import Path
from typing import List, NamedTuple, Tuple

from .found_thing import FoundThing


class PlaceContents(NamedTuple):
    """One place in the pool."""
    GONE, CONVERTED, LOOKED, NOT_LOOKED = "gone", "converted", "looked", "not looked"

    place: Path
    state: str
    things: Tuple[FoundThing, ...] = ()
    problems: Tuple[Tuple[str, str], ...] = ()   # (what, why): what can't be read
    notes: Tuple[str, ...] = ()                  # what else the player should know
    opened_later: bool = False                   # it has a game whose files only the conversion opens

    def count(self, kind: str) -> int:
        """How many of this kind the conversion would add to the game."""
        return sum(1 for thing in self.things if thing.kind == kind and thing.state == FoundThing.NEW)

    def number_in(self, state: str) -> int:
        return sum(1 for thing in self.things if thing.state == state)


class PoolContents:
    """All places of the pool. A thing that two places have counts once."""

    def __init__(self, places: List[PlaceContents]) -> None:
        self.places = self._marked_twins(places)

    @property
    def is_all_looked_at(self) -> bool:
        return all(place.state != PlaceContents.NOT_LOOKED for place in self.places)

    def count(self, kind: str) -> int:
        return sum(place.count(kind) for place in self.places)

    def number_in(self, state: str) -> int:
        return sum(place.number_in(state) for place in self.places)

    @property
    def bytes_needed(self) -> int:
        """About how much the game's folder grows."""
        return sum(thing.bytes_needed for place in self.places for thing in place.things
                   if thing.state in FoundThing.WOULD_BE_MADE)

    @staticmethod
    def _marked_twins(places: List[PlaceContents]) -> List[PlaceContents]:
        """A thing with the same files as an earlier one is converted once: it is marked here."""
        first_with: dict = {}
        marked = []
        for place in places:
            things = []
            for thing in place.things:
                if thing.contents and thing.state in FoundThing.WOULD_BE_MADE:
                    first = first_with.setdefault((thing.kind, thing.contents), thing)
                    if first is not thing:
                        thing = thing._replace(state=FoundThing.SAME, why=first.name)
                things.append(thing)
            marked.append(place._replace(things=tuple(things)))
        return marked
