"""Something of a model that a zone writes out only once, however many models have it: a list of corners, a material,
a picture. Where it is used again there is only the address of the first one."""
from __future__ import annotations

from typing import Hashable, Optional

from ...errors import ConversionError


class SharedPart:
    """Something a zone writes out only once, however many models have it."""

    def __init__(self, block: int, kind: Hashable, what: str, value: object = None, step: Optional[int] = None,
                 offset: int = 0, points_at: Optional[int] = None) -> None:
        self.block = block            # the block of the game's memory that it is in
        self.kind = kind              # an address where something of one kind is wanted never means another kind
        self.value = value            # the thing itself; None as long as it isn't known
        self.step = step              # where it lies there: in this step of its model's plan (None: not here) ...
        self.offset = offset          # ... so many bytes from where the step starts
        self.points_at = points_at    # the address of the earlier one that is the same; None: written out here
        self._what = what             # for the error text: "corners"

    def known(self) -> object:
        """Its value, for something the model can't do without."""
        if self.value is None:
            raise ConversionError(f"its {self._what} are an earlier model's, and that one was not found")
        return self.value
