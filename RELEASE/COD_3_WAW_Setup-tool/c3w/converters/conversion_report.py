"""What one conversion did, for the log and the setup tool's page. Every converter fills one in."""
from __future__ import annotations

from collections import Counter
from pathlib import Path
from typing import Callable, Dict, Iterable, List, Optional, Tuple
from .errors import Fault


class ConversionReport:
    """What one conversion did, for the log and the setup tool's page."""
    OWN_FAULT = Fault.OWN
    MOST_WITH_ONE_REASON = 5              # files that weren't read for the same reason and get a line each

    def __init__(self, about: str, say: Optional[Callable[[str], None]] = None) -> None:
        self.about = about                # "camos", "gloves": starts every line
        self.lines: List[str] = []
        self.advice: List[str] = []       # what to expect of the games in the picked folders
        self.found = 0
        self.stored: list = []            # what became a file of the game
        self.failed: list = []            # what could not be used
        self.not_read: List[Tuple[str, str]] = []      # (what, why): files that could not be looked into
        self.stored_from: "Counter[Path]" = Counter()   # picked folder or file -> how many of `stored` are from it
        self.doubles_from: "Counter[Path]" = Counter()  # the same for things left out because the game has the like
        self.waiting: "Counter[Path]" = Counter()       # the same for things that need something else first
        self.unsure_from: "Counter[Path]" = Counter()   # the same for things that were laid on the UnsureShelf
        self.opened_later: List[str] = []               # in a look: games that are opened only by the conversion
        self.ended_early = ""             # why the import ended before all files were done; "" when it didn't
        self._say = say

    @property
    def came_to_something(self) -> bool:
        """False when it ended early, and when the places held nothing for the game: neither new nor there already."""
        return not self.ended_early and bool(self.stored or self.doubles_from or self.unsure_from)

    def keep(self, thing, picked: Optional[Path]) -> None:
        """Notes something that became a file of the game. picked: the folder or file of the player it is from."""
        self.stored.append(thing)
        if picked is not None:
            self.stored_from[picked] += 1

    def fail(self, name: str, why: str) -> None:
        self.failed.append((name, why))
        self.tell(f"{name} not imported: {why}")

    def tell_not_read(self, files: Iterable[Tuple[str, str]]) -> None:
        """files: (what, why). An archive can hold hundreds with the same reason; those get one line together."""
        by_reason: Dict[str, List[str]] = {}
        files = list(files)
        self.not_read.extend(files)
        for what, why in files:
            by_reason.setdefault(why, []).append(what)
        for why, names in by_reason.items():
            if len(names) > self.MOST_WITH_ONE_REASON:
                self.tell(f"{names[0]} and {len(names) - 1} others not read: {why}")
            else:
                for name in names:
                    self.tell(f"{name} not read: {why}")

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
