"""The blocks that a game's memory is divided into, and what a fast file's pointers say about them."""
from __future__ import annotations

from typing import Optional, Tuple


class MemoryBlocks:
    """The blocks a game's memory is divided into, and which of them a pointer means."""
    ELSEWHERE = -1                    # stands for an address in a block where it isn't expected

    def __init__(self, count: int, address_bits: int, lists: int, corners: Optional[int] = None,
                 triangles: Optional[int] = None, late: Optional[int] = None) -> None:
        """count: how many the game has. address_bits: how much of a pointer is the address; above it is the block's
        number. lists, corners, triangles: the blocks that these parts of a model go to. late: the one for what comes
        at the end of a zone; None in a game that has none."""
        self.count = count
        self.lists = lists
        self.corners = lists if corners is None else corners
        self.triangles = lists if triangles is None else triangles
        self.late = late
        self._address_bits = address_bits

    @property
    def of_a_model(self) -> Tuple[int, ...]:
        """Every block that holds a part of a model."""
        return tuple(dict.fromkeys((self.lists, self.corners, self.triangles)))

    def address(self, pointer: int, block: int) -> int:
        """Where in the block something written earlier is."""
        its_block, address = divmod(pointer - 1, 1 << self._address_bits)
        return address if its_block == block else self.ELSEWHERE
