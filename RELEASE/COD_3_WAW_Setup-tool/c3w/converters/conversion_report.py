"""What one conversion did, for the log and the setup tool's page. Every converter fills one in."""
from __future__ import annotations

from typing import Callable, Iterable, List, Optional


class ConversionReport:
    def __init__(self, about: str, say: Optional[Callable[[str], None]] = None) -> None:
        self.about = about                # "camos", "gloves": starts every line
        self.lines: List[str] = []
        self.advice: List[str] = []       # what to expect of the games in the picked folders
        self.found = 0
        self.stored: list = []            # what became a file of the game
        self.failed: list = []            # what could not be used
        self.ended_early = ""             # why the import ended before all files were done; "" when it didn't
        self._say = say

    def tell(self, line: str) -> None:
        line = f"{self.about}: {line}"
        self.lines.append(line)
        if self._say:
            self._say(line)

    def advise(self, advice: Iterable[str]) -> None:
        for line in advice:
            self.advice.append(line)
            self.tell(line)

    def summary(self) -> str:
        """The whole import in one line."""
        raise NotImplementedError
