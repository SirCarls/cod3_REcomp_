"""One camo or pair of arms that a look found."""
from __future__ import annotations

from pathlib import Path
from typing import NamedTuple, Optional


class FoundThing(NamedTuple):
    """Nothing of it is converted yet."""
    CAMO, ARMS = "camo", "arms"
    NEW, IN_GAME, UNSURE = "new", "in the game", "unsure"
    SAME, UNREADABLE = "same", "unreadable"
    WOULD_BE_MADE = (NEW, UNSURE)    # an unsure one is made too, and laid aside for the player to look at

    kind: str                        # CAMO or ARMS
    name: str
    picked: Optional[Path]           # the folder or file in the pool that it is from
    state: str
    why: str                         # for UNSURE and UNREADABLE: why; for SAME: what it is the same as
    moves: bool
    bytes_needed: int                # about how much the game's folder grows by it
    picture: Optional[Path]          # a .png or .gif to show; None when none could be made
    contents: str                    # the same for two things with the same files; "" when that isn't known
    asset_id: str = ""               # what it is, or would be, called in the game's list
    doubt: str = ""                  # why it is unsure for as long as it isn't in the game

    def marked(self, is_in_game: bool) -> "FoundThing":
        """The same thing with the state it has when the game has it now, or doesn't."""
        if is_in_game and self.state in self.WOULD_BE_MADE:
            return self._replace(state=self.IN_GAME, why="")
        if not is_in_game and self.state == self.IN_GAME:
            return self._replace(state=self.UNSURE if self.doubt else self.NEW, why=self.doubt)
        return self
