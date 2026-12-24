"""How a built Call of Duty 3 shows the Nazi flags and insignia: one choice out of three, read from the two things that
make it up, the drawn covers (censor_builtin.py) and the German release's pictures (censored.py)."""
from __future__ import annotations

from dataclasses import dataclass
from enum import Enum
from pathlib import Path
from typing import Optional, Tuple

from . import censor_builtin, censored, disc_needs
from .common import SetupError


class SymbolChoice(Enum):
    """The three ways to show the Nazi flags and insignia."""
    SHOWN = "shown"                         # as on the original disc
    COVERED = "covered"                     # drawn over, in the campaign and in multiplayer
    GERMAN_PICTURES = "german pictures"     # the campaign's files of the German disc, which has none of the symbols


@dataclass(frozen=True)
class SymbolState:
    """What a built game has now: which covers are on and which pictures are in place."""
    output: Optional[Path]                  # where the game is built, or None when there is none yet
    cover: censor_builtin.Settings
    files: Optional[censored.Status] = None
    problem: str = ""                       # why the German pictures can't be used with this game

    @classmethod
    def of_game(cls, output: Optional[Path]) -> "SymbolState":
        if output is None or not cls._is_built(output):
            return cls(None, censor_builtin.Settings())
        cover = censor_builtin.load_settings(cls.data_folder(output))
        try:
            return cls(output, cover, censored.status(output))
        except (SetupError, OSError) as error:
            return cls(output, cover, problem=str(error))

    @staticmethod
    def data_folder(output: Path) -> Path:
        return output / "data" / "cod3"

    @staticmethod
    def _is_built(output: Path) -> bool:
        return any((output / place).is_file() for place in ("assets/default.xex", "default.xex"))

    @property
    def is_built(self) -> bool:
        return self.output is not None

    @property
    def choice(self) -> SymbolChoice:
        if self.has_german_pictures:
            return SymbolChoice.GERMAN_PICTURES
        return SymbolChoice.COVERED if self.cover.on else SymbolChoice.SHOWN

    @property
    def has_german_pictures(self) -> bool:
        return self.files is not None and self.files.censored

    @property
    def built_from_german_disc(self) -> bool:
        return self.files is not None and self.files.own == censored.GERMAN

    def discs_needed(self, choice: SymbolChoice) -> Tuple[str, ...]:
        """The discs (disc_needs' release keys, any of them) whose files the choice still lacks; none when the game
        has everything."""
        if self.files is None:
            return ()
        if choice is SymbolChoice.GERMAN_PICTURES:
            return () if self.files.ready(censored.GERMAN) else (disc_needs.GERMANY,)
        return () if self.files.ready(censored.UNCUT) else (disc_needs.USA, disc_needs.FR_ES_IT)

    def why_not(self, choice: SymbolChoice) -> str:
        """Why this game can't have the choice, or ""."""
        if not self.is_built:
            return "Build the game first, on Set up."
        if choice is SymbolChoice.COVERED and self.built_from_german_disc:
            # The covers are drawn on the pictures of the disc the game was built from, and the German ones have no
            # symbols to draw on.
            return "Not with a game built from the German disc."
        if choice is SymbolChoice.GERMAN_PICTURES:
            return self.problem
        return ""
