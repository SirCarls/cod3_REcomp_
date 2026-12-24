"""One walk over everything a model wrote into its zone."""
from __future__ import annotations

from typing import Dict, List, Optional

from ...byte_stream import ByteStream
from .memory_blocks import MemoryBlocks
from .memory_plan import MemoryPlan
from .shared_part import SharedPart
from .zone_pointer import ZonePointer


class ModelWalk:
    """One walk over everything a model wrote into its zone."""

    def __init__(self, stream: ByteStream, blocks: MemoryBlocks) -> None:
        self.stream = stream                  # where the walk is in the file
        self.blocks = blocks
        self.plans: Dict[int, MemoryPlan] = {block: MemoryPlan() for block in blocks.of_a_model}
        self.parts: List[SharedPart] = []     # what this model may have in common with others, in the file's order

    @property
    def plan(self) -> MemoryPlan:
        """What the steps so far put into the block where all but corners and triangles go."""
        return self.plans[self.blocks.lists]

    def step_over(self, size: int, multiple_of: int = 1) -> int:
        """Steps over something that starts on an address that is a multiple of `multiple_of`. Returns its step."""
        self.stream.skip(size)
        return self.plan.place(size, multiple_of)

    def text(self) -> str:
        start = self.stream.at
        text = self.stream.text()
        self.plan.place(self.stream.at - start)
        return text

    def list(self, what: str, pointer: int, size: int, multiple_of: int, block: Optional[int] = None) -> SharedPart:
        """The list of `size` bytes that `pointer` stands for: the next thing here, or one that an earlier model has.
        Its value is its place in the file. block: if it isn't the one where most things go."""
        block = self.blocks.lists if block is None else block
        kind = (what, size)
        if ZonePointer.is_earlier(pointer):
            part = SharedPart(block, kind, what, points_at=self.blocks.address(pointer, block))
        else:
            ZonePointer.must_follow(pointer, what)
            place = self.stream.at
            self.stream.skip(size)
            part = SharedPart(block, kind, what, place, self.plans[block].place(size, multiple_of))
        self.parts.append(part)
        return part

    def pointer(self, kind: object, what: str, step: int, offset: int, pointer: int) -> SharedPart:
        """A pointer in a list that this model wrote out in `step`. Later models mean its thing by its own address."""
        block = self.blocks.lists
        points_at = self.blocks.address(pointer, block) if ZonePointer.is_earlier(pointer) else None
        part = SharedPart(block, kind, what, None, step, offset, points_at)
        self.parts.append(part)
        return part
