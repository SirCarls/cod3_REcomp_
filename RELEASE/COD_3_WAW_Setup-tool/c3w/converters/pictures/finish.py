"""How a weapon finish of Counter-Strike puts its pattern on a gun. Many of them aren't pictures of what is seen: the
pattern only says where which of four colours goes, so one pattern serves many finishes. The pattern is kept as it is,
in full size, and the game mixes the colours when it draws (camo_paint.glsl does the same sums as `shown`)."""
from __future__ import annotations

from typing import Dict, Optional, Sequence, Tuple

from .colour_block import Colour

FourColours = Tuple[Colour, Colour, Colour, Colour]


class Finish:
    """What has to be known of a pattern besides its pixels."""

    def __init__(self, colours: Optional[Sequence[Colour]] = None, metal: float = 0.0, blur: float = 0.0) -> None:
        """colours: four, each 0 to 255. The first lies under everything; the pattern's red, green and blue say how
        much of the other three is laid over it, one after another. None: the pattern's own colours are what is seen.
        metal: how much of its colour is a metal's reflection, 0 to 1. blur: of that reflection, 0 for a mirror."""
        self.colours: Optional[FourColours] = tuple(tuple(colour) for colour in colours) if colours else None
        self.metal = metal
        self.blur = blur
        self._known: Dict[Colour, Colour] = {}        # a pattern has far fewer colours than pixels

    def __eq__(self, other: object) -> bool:
        return isinstance(other, Finish) and self.numbers == other.numbers

    def __hash__(self) -> int:
        return hash(self.numbers)

    @property
    def numbers(self) -> tuple:
        return self.colours, self.metal, self.blur

    @property
    def changes_nothing(self) -> bool:
        """True when the pattern is simply shown as it is."""
        return self.colours is None and self.metal == 0.0

    def shown(self, pixel: Colour) -> Colour:
        """The colour that is seen where the pattern has this one."""
        if self.colours is None:
            return pixel
        if pixel not in self._known:
            self._known[pixel] = self._mixed(pixel)
        return self._known[pixel]

    def _mixed(self, pixel: Colour) -> Colour:
        mixed = self.colours[0]
        for share, colour in zip(pixel, self.colours[1:]):
            mixed = tuple(under + (over - under) * share / 255.0 for under, over in zip(mixed, colour))
        return tuple(round(channel) for channel in mixed)
