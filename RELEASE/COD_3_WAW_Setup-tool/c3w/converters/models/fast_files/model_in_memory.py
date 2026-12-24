"""One model of a zone, and where in one block of the game's memory it may lie."""
from __future__ import annotations

from collections import defaultdict
from typing import Dict, List, NamedTuple, Set

from .memory_plan import MemoryPlan
from .model_reader import ZoneModelReader
from .shared_part import SharedPart
from .wanted_addresses import WantedAddresses


class Choice(NamedTuple):
    """One way to lay a model into memory so that every wanted address inside it is the address of something there."""
    meant: Dict[int, SharedPart]      # address -> what is there
    certain: int                      # how many of these addresses can't be inside any other model
    own: int                          # how many the model has itself, where no earlier model can reach them
    lowest: int                       # the starts, from this one ...
    highest: int                      # ... to this one, that all give the addresses the same meaning

    @property
    def weight(self) -> int:
        """An address of the model's own counts twice: a later model's address may be explained by that model."""
        return len(self.meant) + self.own


class ModelInMemory:
    """One model of a zone, and where in one block of the game's memory it may lie."""

    def __init__(self, number: int, reader: ZoneModelReader, block: int) -> None:
        self.number = number                          # in the file's order
        self.reader = reader
        self.lowest = self.highest = 0                # the limits for its start
        self.earlier_ones_end = 0                     # no earlier model reaches this address
        self.is_placed = False
        plan = reader.plans[block]
        self._plans = {start: plan.addresses(start) for start in plan.starts_in_a_round()}
        self.shortest = min(addresses[-1] - start for start, addresses in self._plans.items())
        self.longest = max(addresses[-1] - start for start, addresses in self._plans.items())
        # Only what is written out here is ever pointed at, never a pointer that itself means something earlier.
        parts = [part for part in reader.parts if part.block == block]
        self._written_out = [part for part in parts if part.step is not None and part.points_at is None]
        self._own_addresses = {part.points_at for part in parts if part.points_at is not None}

    def choices(self, wanted: WantedAddresses, lists_only: bool) -> List[Choice]:
        """What fits between the limits, the most addresses first. lists_only: go by the lists of numbers alone; they
        have a size, which makes them hard to mistake for each other."""
        parts = defaultdict(list)
        for part in self._written_out:
            if not lists_only or (isinstance(part.kind, tuple) and part.kind[0] != "surface_set"):
                parts[part.kind].append(part)
        starts: Set[int] = set()
        for kind, of_kind in parts.items():
            addresses = [one.address for one in wanted.of_kind(kind, self.lowest, self.highest + self.longest)
                         if one.model >= self.number]
            for first, plan in self._plans.items():
                for part in of_kind:
                    into_model = plan[part.step] + part.offset - first
                    starts.update(address - into_model for address in addresses
                                  if (address - into_model) % MemoryPlan.ROUND == first)
        found: Dict[tuple, Choice] = {}
        for start in sorted(starts):
            if self.lowest <= start <= self.highest:
                self._try(start, wanted, found)
        return sorted(found.values(), key=lambda choice: len(choice.meant), reverse=True)

    def _try(self, start: int, wanted: WantedAddresses, found: Dict[tuple, Choice]) -> None:
        """Adds what the addresses mean if the model starts at `start`, unless one of them doesn't fit."""
        first = start % MemoryPlan.ROUND
        plan, base = self._plans[first], start - first
        there = {base + plan[part.step] + part.offset: part for part in self._written_out}
        meant = {}
        for one in wanted.between(start, base + plan[-1]):
            part = there.get(one.address)
            if part is None or part.kind != one.kind or one.model < self.number:
                return
            meant[one.address] = part
        key = tuple((address, id(part)) for address, part in meant.items())
        lowest = found[key].lowest if key in found else start
        found[key] = Choice(meant, sum(map(self._is_inside, meant)), sum(map(self._is_own, meant)), lowest, start)

    def _is_inside(self, address: int) -> bool:
        """Whether the address can't be before or behind this model, wherever between its limits it starts. The
        addresses that this model has itself are never behind it: they mean something earlier."""
        return self.highest <= address and (address < self.lowest + self.shortest or address in self._own_addresses)

    def _is_own(self, address: int) -> bool:
        """Whether this model has the address itself and no earlier model can be there. Then it almost always means
        something of this very model: two of its materials with the same picture, for one."""
        return address in self._own_addresses and address >= self.earlier_ones_end
