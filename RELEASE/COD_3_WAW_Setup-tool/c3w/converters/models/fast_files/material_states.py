"""How the game draws a material of a zone: solid, cut out or see-through, and from one side or both."""
from __future__ import annotations

from collections import Counter
from typing import Sequence

from ..material import Material


class MaterialStates:
    """A material has several states, one for each pass it is drawn in: only its depth, lit by the sun, ... A table in
    the material says for each of the game's ways of drawing which state it uses. The state that most ways use is how
    the material looks when it is lit. (Checked on 2026-12-22 on the arms, foliage and guns of both games.)"""

    # Parts of a state's first number.
    BLENDING = 0x0700                             # 0: what is behind it doesn't show through
    NO_HOLES = 0x0800                             # its picture's alpha cuts nothing away
    LEFT_OUT_SIDE, NO_SIDE = 0xC000, 0x4000       # which side is not drawn

    def __init__(self, state_of_each_way: Sequence[int], states: Sequence[int]) -> None:
        """states: the first number of each. A way of drawing that the material has no use for names no state."""
        ways = Counter(state for state in state_of_each_way if state < len(states))
        self._lit = states[ways.most_common(1)[0][0]] if ways else self.NO_HOLES

    @property
    def look(self) -> str:
        if self._lit & self.BLENDING:
            return Material.SEE_THROUGH
        return Material.SOLID if self._lit & self.NO_HOLES else Material.CUT_OUT

    @property
    def both_sides(self) -> bool:
        return self._lit & self.LEFT_OUT_SIDE == self.NO_SIDE
