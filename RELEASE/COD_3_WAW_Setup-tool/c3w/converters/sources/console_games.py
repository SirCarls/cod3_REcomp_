"""The Xbox 360 games whose discs and packages one import came across."""
from __future__ import annotations

from typing import Iterable, Iterator, List, Tuple

from .disc_images.xbox_360_title import Xbox360Title
from .known_games import KnownGames


class ConsoleGames:
    """Only for telling the player what a disc is and what to expect of it. The readers look at each file itself."""

    def __init__(self, titles: Iterable[Tuple[str, Xbox360Title]]) -> None:
        """titles: (the disc's or package's name, what it says about itself)."""
        self._titles = [(name, title, KnownGames.with_number(title.game)) for name, title in titles
                        if not title.is_of_the_console]

    def lines(self) -> Iterator[str]:
        """What each one is, for the log."""
        for name, title, game in self._titles:
            what = game.title if game else f"a game that isn't in this tool's list (number {title.game})"
            yield f"{name} is {what}, {title}"

    def advice(self, kind: str) -> List[str]:
        """See GameFolders.advice. The disc, its map packs and its updates need one line together."""
        return list(dict.fromkeys(game.advice(kind) for _name, _title, game in self._titles if game))
