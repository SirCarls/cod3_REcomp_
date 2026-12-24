"""Finds the parts that a model has in common with an earlier model of its zone, where the zone only has an address.

The file doesn't say where in the game's memory a model is. But a model's plan says how far apart its things lie, and
every address inside it that a later pointer has must be the address of one of them. Of all places where a model could
start, the right one makes them all fit. The models also lie in memory in the order of the file, so each one that is
found narrows down where its neighbours can be. All this goes for each block of the memory by itself."""
from __future__ import annotations

from typing import Dict, List, Optional, Sequence

from .model_in_memory import Choice, ModelInMemory
from .model_reader import ZoneModelReader
from .shared_part import SharedPart
from .wanted_addresses import WantedAddresses
from .zone import Zone


class SharedPartFinder:
    """Finds the parts a model has in common with an earlier one, where the zone only has an address."""
    CLEAR_LEAD = 3                    # so many more addresses than the next best choice explains leave no doubt
    LEADS = (2 * CLEAR_LEAD, CLEAR_LEAD, 1)           # the clearest first; they narrow down the others

    def __init__(self, zone: Zone, models: Sequence[ZoneModelReader], block: int) -> None:
        """models: all that could be read, in the file's order. block: the one it looks for parts in."""
        self._block = block
        self._structure_bytes = zone.format.model.size - 1    # 1: a list may start one byte behind the model's name
        self._wanted = WantedAddresses(models, block)
        self._models = [ModelInMemory(number, model, block) for number, model in enumerate(models)]
        # What the game leaves out of this block of its memory only gets more on the way through the file.
        size = zone.block_sizes[block]
        most_left_out = len(zone.data) - size
        for model in self._models:
            model.lowest = max(0, model.reader.ends_at - most_left_out - model.longest)
            model.highest = min(model.reader.starts_at, size - model.shortest)
        self._meant: Dict[int, SharedPart] = {}       # address -> what is there

    @classmethod
    def fill_in_all(cls, zone: Zone, models: Sequence[ZoneModelReader]) -> None:
        """Looks through every block that holds parts of models."""
        for block in zone.format.blocks.of_a_model:
            cls(zone, models, block).fill_in()

    def fill_in(self) -> None:
        """Gives the models' parts the values that are found. Those that aren't stay None."""
        self._place_models(self.CLEAR_LEAD, lists_only=True)
        for lead in self.LEADS:
            while self._place_models(lead):
                pass
        while self._place_unique_lists():
            while self._place_models(1):
                pass
        for model in self._models:
            for part in model.reader.parts:
                if part.block == self._block and part.points_at in self._meant:
                    part.value = self._meant[part.points_at].value

    def _place_unique_lists(self) -> bool:
        """When only one unplaced model in the whole block can supply a sized list at an exact address (and that model
        has no other valid placement), place it. This resolves isolated shared lists whose slack window is slightly
        wider than _is_inside requires."""
        self._set_limits()
        suppliers: Dict[int, List[tuple]] = {}
        only_choice: Dict[int, Choice] = {}
        for model in self._models:
            if model.is_placed:
                continue
            choices = model.choices(self._wanted, lists_only=True)
            if len(choices) == 1:
                only_choice[id(model)] = choices[0]
            for choice in choices:
                for address, part in choice.meant.items():
                    if isinstance(part.kind, tuple) and len(part.kind) == 2 and isinstance(part.kind[1], int) and part.kind[1] >= 64:
                        suppliers.setdefault(address, []).append((model, choice))
        placed_any = False
        for address, matches in suppliers.items():
            if len(matches) != 1:
                continue
            model, choice = matches[0]
            if model.is_placed or only_choice.get(id(model)) is not choice:
                continue
            if choice.lowest != choice.highest:
                continue
            model.is_placed = placed_any = True
            model.lowest, model.highest = choice.lowest, choice.highest
            self._meant.update(choice.meant)
            self._set_limits()
        return placed_any

    def _place_models(self, lead: int, lists_only: bool = False) -> bool:
        """Goes through the models that have no place yet. Returns whether one got it."""
        placed_any = False
        self._set_limits()
        for model in self._models:
            if model.is_placed:
                continue
            choice = self._clear_choice(model.choices(self._wanted, lists_only), lead)
            if choice:
                model.is_placed = placed_any = True
                model.lowest, model.highest = choice.lowest, choice.highest
                self._meant.update(choice.meant)
                self._set_limits()
        return placed_any

    def _clear_choice(self, choices: List[Choice], lead: int) -> Optional[Choice]:
        if not choices:
            return None
        best, next_best = choices[0], len(choices[1].meant) if len(choices) > 1 else 0
        # Only waive best.certain when the match is overwhelming (2 * CLEAR_LEAD); otherwise an identical early
        # model (such as a 1-bone prop) can steal a later model's address and poison every neighbor in the block.
        if (len(best.meant) - next_best >= lead
                and (best.certain or lead >= 2 * self.CLEAR_LEAD)):
            return best
        return None if lead >= self.CLEAR_LEAD else self._one_that_explains_itself(choices)

    @staticmethod
    def _one_that_explains_itself(choices: List[Choice]) -> Optional[Choice]:
        """The choice that gives the model's own addresses a meaning, if it outweighs each other one."""
        best, *others = sorted(choices, key=lambda choice: choice.weight, reverse=True)
        return best if best.own and (not others or best.weight > others[0].weight) else None

    def _set_limits(self) -> None:
        """Works out between which addresses each model can start, from what is known about the ones around it."""
        for before, after in zip(self._models, self._models[1:]):
            self._narrow(after, before.lowest + before.shortest, before.highest + self._farthest(before, after))
            after.earlier_ones_end = before.highest + before.longest
        for before, after in reversed(list(zip(self._models, self._models[1:]))):
            self._narrow(before, after.lowest - self._farthest(before, after), after.highest - before.shortest)

    def _farthest(self, before: ModelInMemory, after: ModelInMemory) -> int:
        """How far apart two models that follow each other can start in memory: as far as they are in the file, without
        the second one's own structure, which the game puts elsewhere. Whatever else is between them takes up no more
        in memory than in the file."""
        between = after.reader.starts_at - before.reader.ends_at
        return before.longest + between - self._structure_bytes

    @staticmethod
    def _narrow(model: ModelInMemory, lowest: int, highest: int) -> None:
        if not model.is_placed:
            model.lowest, model.highest = max(model.lowest, lowest), min(model.highest, highest)
