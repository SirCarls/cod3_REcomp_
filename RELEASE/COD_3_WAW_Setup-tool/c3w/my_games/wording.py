"""Says in plain words what was found for a game."""
from __future__ import annotations

from dataclasses import dataclass
from typing import FrozenSet, List, Optional, Sequence

from ..common import human
from .catalog import Game
from .findings import Finding, FoundDisc, FoundPack, FoundPcPatch, FoundUpdate, NotUsable
from .languages import Languages
from .shelf import Shelf

GOOD, WARN, PLAIN = "good", "warn", "plain"


@dataclass(frozen=True)
class Line:
    """One line of the panel, and whether it is good news, a warning or a plain note."""
    text: str
    tone: str = PLAIN


def joined(names: Sequence[str]) -> str:
    """"Champs, Valor and Bravo"."""
    names = list(names)
    return names[0] if len(names) == 1 else ", ".join(names[:-1]) + " and " + names[-1] if names else ""


def counted(number: int, one: str, many: str) -> str:
    return f"{number} {one if number == 1 else many}"


def disc_name(disc: FoundDisc) -> str:
    """"Call of Duty 3 (USA/Europe, English)"; a release that is called after its language says it once."""
    spoken = Languages.said(disc.languages)
    about = [part for part in (disc.release, "" if spoken == disc.release else spoken) if part]
    return f"{disc.game.name} ({', '.join(about)})" if about else disc.game.name


class GameWords:
    """Writes the panel's lines for one game from what was found."""

    def __init__(self, game: Game, shelf: Shelf) -> None:
        self._game = game
        self._shelf = shelf

    def disc(self, chosen: Optional[Finding], room: Optional[int] = None) -> Line:
        """`chosen` is what the disc to build from turned out to be, or None when there is none. `room`: the bytes
        free where a packed disc is unpacked, when that is known."""
        if chosen is None:
            unusable = next(iter(self._shelf.discs(self._game)), None)
            if unusable is None:
                return Line("Not added yet.", WARN)
            chosen = unusable
        if isinstance(chosen, NotUsable):
            return Line(f"{chosen.path.name}: {chosen.what[:1].lower()}{chosen.what[1:]}. {chosen.why}", WARN)
        if isinstance(chosen, FoundDisc):
            if chosen.game.id != self._game.id:
                return Line(f"{chosen.path.name} is a {chosen.game.name} disc.", WARN)
            if chosen.problem:
                return Line(f"{disc_name(chosen)}: {chosen.problem}", WARN)
            return self._ready(chosen, room)
        return Line(f"{chosen.path.name} isn't a game disc.", WARN)

    @staticmethod
    def _ready(disc: FoundDisc, room: Optional[int]) -> Line:
        said = f"{disc_name(disc)}, ready to build. {disc.note}".strip()
        if not disc.unpacks_to:
            return Line(said, GOOD)
        size = human(disc.unpacks_to)
        if room is not None and room < disc.unpacks_to:
            return Line(f"{disc_name(disc)}. It's packed: unpacking needs {size}, and only {human(room)} is free "
                        "where the work folder is.", WARN)
        return Line(f"{said} It's packed: Build unpacks it by itself, which needs {size} until the build is done.",
                    GOOD)

    def packs(self, installed: FrozenSet[str], can_be_added: bool, waits_for: str = "") -> Line:
        """`waits_for`: what has to happen before found packs are added, or ""."""
        if not self._game.packs:
            return Line("")
        in_game = [pack.name for pack in self._game.packs if pack.content_id in installed]
        found = [pack for pack in self._one_of_each_pack() if pack.name not in in_game]
        usable = [pack.name for pack in found if pack.known]
        strange = [pack.name for pack in found if not pack.known]
        there = {pack.name for pack in found}.union(in_game)
        missing = [pack.name for pack in self._game.map_packs if pack.name not in there]
        said: List[str] = []
        if in_game:
            said.append(f"{joined(in_game)} {'is' if len(in_game) == 1 else 'are'} in the game.")
        if not can_be_added and found:
            names = usable + strange
            said.append(f"{joined(names)} found, but the game can't use {'it' if len(names) == 1 else 'them'} yet.")
        elif usable:
            said.append(f"{joined(usable)} found{', added ' + waits_for if waits_for else ''}.")
        if can_be_added and strange:
            said.append(f"{joined(strange)} found, but not in a version the tool can add.")
        if missing and (in_game or found):
            said.append(f"Not found: {joined(missing)}.")
        said += self._in_another_language(found)
        if not said:
            return Line("None added. The game works without them.")
        return Line(" ".join(said), GOOD if in_game and not found else PLAIN)

    def _one_of_each_pack(self) -> List[FoundPack]:
        """A player may have a pack in several languages: the one that goes with the disc, else the English one."""
        disc = self._shelf.best_disc(self._game)
        wanted = disc.languages if disc else ()
        packs = sorted(self._shelf.packs(self._game),
                       key=lambda pack: (not pack.known, pack.language not in wanted, pack.language != "en"))
        best = {}
        for pack in packs:
            best.setdefault(pack.name, pack)
        return [pack for pack in self._shelf.packs(self._game) if best[pack.name] is pack]

    def _in_another_language(self, packs: Sequence[FoundPack]) -> List[str]:
        """Nothing is said where the disc or the pack doesn't show its language."""
        disc = self._shelf.best_disc(self._game)
        if disc is None or not disc.languages:
            return []
        said = []
        for language in Languages.sorted(pack.language for pack in packs if pack.language not in ("", *disc.languages)):
            names = [pack.name for pack in packs if pack.language == language]
            whose = "is the {} version" if len(names) == 1 else "are the {} versions"
            said.append(f"{joined(names)} {whose.format(Languages.NAMES[language])} and your disc is "
                        f"{joined([Languages.NAMES[code] for code in disc.languages])}: what is spoken in "
                        f"{'it' if len(names) == 1 else 'them'} is only in {Languages.NAMES[language]}.")
        return said

    def update(self) -> Line:
        return Line("Found, but not needed: the game is built without it." if self._shelf.has_update(self._game)
                    else "")

    def other_discs(self, chosen: Optional[Finding]) -> List[FoundDisc]:
        return [disc for disc in self._shelf.discs(self._game)
                if not isinstance(chosen, FoundDisc) or disc.program != chosen.program]

    def found_here(self) -> str:
        """What another game's page says about this one, or "" when nothing was found for it."""
        parts = []
        discs = len(self._shelf.discs(self._game))
        if discs:
            parts.append("disc" if discs == 1 else f"{discs} discs")
        packs = len(self._shelf.packs(self._game))
        if packs:
            parts.append(counted(packs, "map pack", "map packs"))
        return f"{self._game.name} ({joined(parts)})" if parts else ""


class LookWords:
    """What the last look through the player's files gave, in a sentence."""

    @staticmethod
    def after(new: Sequence[Finding]) -> str:
        useful = [finding for finding in new if not isinstance(finding, NotUsable)]
        if not useful:
            return "Nothing new was found there."
        kinds = ((FoundDisc, "disc", "discs"), (FoundPack, "map pack", "map packs"),
                 (FoundUpdate, "title update", "title updates"), (FoundPcPatch, "PC patch", "PC patches"))
        numbers = [(sum(isinstance(finding, kind) for finding in useful), one, many) for kind, one, many in kinds]
        return f"Found {joined([counted(*number) for number in numbers if number[0]])}."
