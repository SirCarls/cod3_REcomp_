"""What the setup tool's page "Camos & gloves" offers, without its window (gui_camos_gloves.py): the places to take
camos and gloves from, the one job that puts everything they hold into the game, and what the game has. The converting
itself is done in converters/; the guide is docs/CONVERTERS.md."""
from __future__ import annotations

import os
import shutil
import threading
from pathlib import Path
from typing import Any, Callable, Iterable, List, Optional, Tuple, Type

from .common import Cancelled, Log, SetupError
from .converters.asset_library import AssetLibrary, LibraryEntry
from .converters.camos.camo_library import CamoLibrary
from .converters.errors import ImportEnded
from .converters.gloves.arms_library import ArmsLibrary
from .converters.models.readers.model_reader import ModelReader
from .converters.one_press import OnePress, OnePressReport
from .converters.pool.found_thing import FoundThing
from .converters.pool.pool_contents import PlaceContents, PoolContents
from .converters.pool.pool_look import PoolLook
from .converters.rippers.ripper_list import KnownRipper
from .converters.pictures.readers.picture_reader import PictureReader
from .converters.sources.archive_opener import ArchiveOpener
from .converters.sources.archive_parts import ArchiveParts
from .converters.sources.dropped_place import DroppedPlace
from .converters.sources.source_list import SourceList
from .converters.sources.xpak_source import XpakSource
from .converters.tested_packs import TestedPack
from .converters.unsure_shelf import UnsureShelf, UnsureThing
from .converters.wording import Wording
from .seven_zip import SevenZip


class GameInFolder:
    """The game in the output folder, which everything on the page belongs to."""

    def __init__(self, output_folder: Optional[Path]) -> None:
        self.output_folder = output_folder       # None: the player hasn't chosen one yet

    def why_not(self) -> str:
        """Why nothing can be added yet, for the player; "" when it can."""
        if self.output_folder is None:
            return "Choose the output folder on Set up first."
        if not (self.output_folder / "data" / "cod3").is_dir():
            return "Build the game first (Set up)."
        if not os.access(self.output_folder / "data" / "cod3", os.W_OK):
            return "The output folder can't be written to."
        return ""


class Sources(GameInFolder):
    """The pool of places the player put together, and the jobs behind its buttons."""
    TITLE = "Where to take them from"
    ABOUT = ("Put in as many as you like, of any kind: a game's folder (or the folder all your games are in), a mod, a "
             "camo pack as you downloaded it (.zip, .rar, .7z), a disc image, exported models, single pictures. Each is "
             "looked into and shows what it would give. Nothing is converted until you press the button.")
    BUTTON = "Put the camos and gloves in the game"
    WHERE_THEY_ARE = "Choose them in the game: F2 > GAME > Camos. If it is running, press \"Look again\" there."
    MOST_LINES = 8                               # about single places in the note at the end; the log has all
    # What single files can be picked: (what they are called, their endings).
    FILES: Tuple[Tuple[str, Tuple[str, ...]], ...] = (
        ("Packs and disc images", ArchiveOpener.ENDINGS + (XpakSource.ENDING,) + ArchiveParts.ENDINGS_OF_A_FIRST),
        ("Pictures", PictureReader.ENDINGS),
        ("Exported models", ModelReader.ENDINGS),
    )

    @classmethod
    def files_to_pick(cls) -> List[Tuple[str, str]]:
        """For a window that asks for files: what each kind is called, and the names it shows of it. The last one shows
        every file, for a console's packages have no ending at all."""
        together = tuple(ending for _name, endings in cls.FILES for ending in endings)
        return [(name, " ".join(f"*{ending} *{ending.upper()}" for ending in endings))
                for name, endings in (("All of these", together), *cls.FILES)] + [("Every file", "*")]

    def places(self) -> List[Path]:
        return self._list().places() if self.output_folder else []

    def add(self, places: Iterable[Path]) -> None:
        self._change(lambda: self._list().add(places))

    def take_in(self, places: Iterable[Path]) -> Tuple[List[Path], str]:
        """For what was dropped or picked: a shortcut or a link stands for what it points to. Returns what the pool now
        holds of it and a line about what needs saying, "" when all of it went in as new."""
        found, lost = [], []
        for place in places:
            real = DroppedPlace(place).real()
            if real is None:
                lost.append(Path(place).name or str(place))
            elif real not in found:
                found.append(real)
        listed = set(self.places())
        again = [place.name or str(place) for place in found if place in listed]
        if found:
            self.add(found)
        notes = []
        if again:
            notes.append(f"Already in the pool: {self._named(again)}.")
        if lost:
            notes.append(f"Left out, because nothing is there (a shortcut or link that leads nowhere?): "
                         f"{self._named(lost)}.")
        return found, " ".join(notes)

    def _named(self, names: List[str]) -> str:
        return ", ".join(names[:self.MOST_LINES]) + (" and more" if len(names) > self.MOST_LINES else "")

    def remove(self, places: Iterable[Path]) -> None:
        self._change(lambda: self._list().remove(places))

    @staticmethod
    def _change(change: Callable[[], None]) -> None:
        try:
            change()
        except OSError as error:
            raise SetupError(f"The list of places couldn't be changed: {error.strerror}.") from error

    def why_no_job(self, pool: Optional[PoolContents] = None, free_bytes: Optional[int] = None) -> str:
        """Why the big button is off; "" when it is on. pool: what the look into the places found."""
        has_places = bool(pool.places) if pool is not None else bool(self.places())
        why = self.why_not() or ("" if has_places else "Add a folder or a file first.")
        if why or pool is None:
            return why
        if not pool.is_all_looked_at:
            return "Press \"Look inside\" first."
        if all(place.state != PlaceContents.LOOKED for place in pool.places):
            return "Nothing new is in there."
        available = self.free_bytes() if free_bytes is None else free_bytes
        lacking = pool.bytes_needed - available
        return f"Make {Wording.size(lacking)} of room on the output folder's drive first." if lacking > 0 else ""

    def free_bytes(self) -> int:
        """On the drive of the output folder."""
        try:
            return shutil.disk_usage(self.output_folder).free
        except OSError:
            return 0

    def look(self, pool: PoolLook, log: Log, cancel: threading.Event,
             get_seven_zip: Callable[[], Optional[SevenZip]] = SevenZip.installed,
             get_ripper: Optional[Callable[[KnownRipper], Optional[Path]]] = None,
             place_done: Optional[Callable[[], None]] = None,
             status: Optional[Callable[[str], None]] = None) -> None:
        """Looks into every place that is new or has changed. Nothing is converted. place_done: see PoolLook.run."""
        pool.use(get_seven_zip, get_ripper)
        pool.run(log.info, log.progress, cancel.is_set, place_done, status=status)
        if cancel.is_set():
            raise Cancelled()

    def convert(self, log: Log, cancel: threading.Event,
                get_seven_zip: Callable[[], Optional[SevenZip]] = SevenZip.installed,
                get_ripper: Optional[Callable[[KnownRipper], Optional[Path]]] = None) -> str:
        """Puts everything the places hold into the game and says what came of it.
        get_seven_zip, get_ripper: see Converter."""
        report = OnePress(self.output_folder, get_seven_zip, get_ripper).run(self._list(), log.info, log.progress,
                                                                             cancel.is_set)
        if not report.added and cancel.is_set():
            raise Cancelled()
        about_places = self._about_places(report)
        for line in about_places:
            log.info(line)
        text = self._what_came_of(report, about_places)
        if not report.added and not report.unchanged and not report.unsure:
            raise SetupError(text)
        return text

    @classmethod
    def _what_came_of(cls, report: OnePressReport, about_places: List[str]) -> str:
        stored = {part.about: len(part.stored) for part in report.parts}
        if report.added:
            lines = [f"Added {report.count(stored.get('camos', 0), stored.get('gloves', 0))}."]
        else:
            lines = ["Nothing new: the game has what these places hold." if report.unchanged and not report.tried
                     else "No camos or gloves added."]
        if report.unsure:
            lines.append(f"{report.unsure} more may be something else: look at them under \"{Unsure.TITLE}\".")
        if report.ended_early:
            lines.append(f"Not all were tried: {report.ended_early}. What was made is kept; press the button again to "
                         "go on.")
        if len(about_places) > 1 or not report.added:
            lines += about_places[:cls.MOST_LINES]
        if report.has_failures:
            lines.append("Why some can't be used is on the Log page.")
        if report.added:
            lines.append(cls.WHERE_THEY_ARE)
        room = max(0, cls.MOST_LINES - len(about_places))
        lines += report.advice[:room]
        if len(about_places) > cls.MOST_LINES or len(report.advice) > room:
            lines.append("The rest is on the Log page.")
        return "\n".join(lines)

    @staticmethod
    def _about_places(report: OnePressReport) -> List[str]:
        return [f"{place.name or place}: {report.of(place)}"
                for place in report.tried + report.unchanged + report.gone]

    def _list(self) -> SourceList:
        return SourceList.in_game_folder(self.output_folder)


class PoolText:
    """The words of the pool: what stands beside each row, and under all of them."""
    MOVES = "moving"

    @staticmethod
    def place(contents: PlaceContents) -> str:
        """Beside a place."""
        if contents.state == PlaceContents.GONE:
            return "not there now (a drive that isn't connected?)"
        if contents.state == PlaceContents.CONVERTED:
            return "converted already"
        if contents.state == PlaceContents.NOT_LOOKED:
            return "not looked into yet"
        words = OnePressReport.count(contents.count(FoundThing.CAMO), contents.count(FoundThing.ARMS))
        parts = [f"{words} to add"] if words else []
        for state, text in ((FoundThing.IN_GAME, "in the game already"), (FoundThing.SAME, "there twice"),
                            (FoundThing.UNSURE, "to look at yourself")):
            if contents.number_in(state):
                parts.append(f"{contents.number_in(state)} {text}")
        unreadable = contents.number_in(FoundThing.UNREADABLE) + len(contents.problems)
        if unreadable:
            parts.append(f"{unreadable} can't be read")
        if contents.opened_later:
            parts.append("opened when you put things in the game" if not parts else "more when it is opened")
        return ", ".join(parts) or "nothing found that can be used"

    @classmethod
    def thing(cls, thing: FoundThing) -> str:
        """Beside a camo or a pair of arms."""
        kind = "camo" if thing.kind == FoundThing.CAMO else "gloves"
        if thing.moves:
            kind = f"{cls.MOVES} {kind}"
        return {FoundThing.NEW: f"new {kind}",
                FoundThing.IN_GAME: f"{kind}, in the game already",
                FoundThing.SAME: f"{kind}, the same as {thing.why}",
                FoundThing.UNSURE: f"may be something else. {thing.why}",
                FoundThing.UNREADABLE: f"can't be used: {thing.why}"}[thing.state]

    @staticmethod
    def totals(pool: PoolContents, free_bytes: int) -> str:
        """Under the pool."""
        if not pool.places:
            return ""
        if not pool.is_all_looked_at:
            return "Not all has been looked into."
        words = OnePressReport.count(pool.count(FoundThing.CAMO), pool.count(FoundThing.ARMS)) or "nothing new"
        text = f"To be added: {words}."
        if pool.number_in(FoundThing.UNSURE):
            text += f" {pool.number_in(FoundThing.UNSURE)} more are laid aside for you to look at."
        if pool.bytes_needed:
            text += f" Needs about {Wording.size(pool.bytes_needed)}; {Wording.size(free_bytes)} is free."
        return text


class Collection(GameInFolder):
    """What the game in the output folder has of one kind of thing."""
    NAME = ""                                    # "camos", as it stands in a sentence
    ONE, MANY = "", ""                           # "camo", "camos": after a number
    TITLE = ""                                   # over its part of the page
    ABOUT = ""
    LIBRARY: Type[AssetLibrary] = AssetLibrary

    def entries(self) -> List[LibraryEntry]:
        return self.library().entries() if self.output_folder else []

    def count(self, number: int) -> str:
        """ "1 camo", "2 camos" """
        return Wording.count(number, self.ONE, self.MANY)

    def list_state(self) -> tuple:
        """Changes whenever the game's list does, so the page reads the list again only then."""
        if self.output_folder is None:
            return ()
        return AssetLibrary.state_of(self.output_folder.joinpath(*self.LIBRARY.FOLDER_PARTS))

    def remove(self, asset_ids: Iterable[str]) -> str:
        wanted, removed = list(asset_ids), 0
        try:
            with self.library().alone() as library:
                try:
                    for asset_id in wanted:
                        library.remove(asset_id)
                        removed += 1
                finally:
                    library.save_index()               # also when one of them can't be deleted
        except (OSError, ImportEnded) as error:
            raise SetupError(f"{self.count(removed)} of {len(wanted)} removed: {error}.") from error
        return f"Removed {self.count(removed)}."

    def library(self) -> AssetLibrary:
        return self.LIBRARY.in_game_folder(self.output_folder)


class Camos(Collection):
    """The game's camos."""
    NAME, ONE, MANY = "camos", "camo", "camos"
    TITLE = "Camos in the game"
    ABOUT = "In the game, F2 > GAME > Camos chooses them for each player and each gun. Moving ones move there."
    LIBRARY = CamoLibrary


class Gloves(Collection):
    """The game's first-person arms and gloves."""
    NAME, ONE, MANY = "gloves", "pair of gloves", "pairs of gloves"
    TITLE = "Arms and gloves in the game"
    ABOUT = "Worn in place of the soldier's own arms. They are chosen in the same menu."
    LIBRARY = ArmsLibrary


class Unsure(GameInFolder):
    """What was found and may not be wanted: the player looks at it and adds it, or not. Nothing waits for that."""
    TITLE = "Not sure about these"
    ABOUT = ("Found too, but they may be something else, a uniform for one. They aren't in the game. Choose the ones "
             "you want and press Add.")

    def things(self) -> List[UnsureThing]:
        return [thing for shelf in self._shelves() for thing in shelf.things()]

    @staticmethod
    def fitting(things: List[UnsureThing], words: str) -> List[UnsureThing]:
        """Those that have all these words, or parts of words, in what is shown of them."""
        wanted = words.casefold().split()
        return [thing for thing in things
                if all(word in f"{thing.name} {thing.about} {thing.why}".casefold() for word in wanted)]

    def count(self) -> int:
        return sum(len(shelf.library) for shelf in self._shelves())

    def list_state(self) -> tuple:
        """See Collection.list_state."""
        if self.output_folder is None:
            return ()
        return tuple(AssetLibrary.state_of(UnsureShelf.folder_for(self.output_folder.joinpath(
            *kind.LIBRARY.FOLDER_PARTS))) for kind in KINDS)

    def add(self, asset_ids: Iterable[str]) -> str:
        wanted = list(asset_ids)
        try:
            return f"Added {sum(self._change_shelves(lambda shelf: shelf.add_to_game(wanted)))}. {Sources.WHERE_THEY_ARE}"
        except (OSError, ImportEnded) as error:
            raise SetupError(f"Not all could be added: {error}. The rest is still on the list.") from error

    def drop(self, asset_ids: Iterable[str]) -> str:
        wanted = list(asset_ids)

        def drop(shelf: UnsureShelf) -> None:
            try:
                shelf.drop(wanted)
            finally:
                shelf.save()

        try:
            self._change_shelves(drop)
        except (OSError, ImportEnded) as error:
            raise SetupError(f"The list couldn't be changed: {error}.") from error
        return f"Taken off the list: {len(wanted)}."

    def _change_shelves(self, change: Callable[[UnsureShelf], Any]) -> list:
        """What `change` gives for each kind's shelf, while no import can write into the game."""
        results = []
        for kind in KINDS:
            with kind(self.output_folder).library().alone() as library:
                results.append(change(UnsureShelf(library)))
        return results

    def _shelves(self) -> List[UnsureShelf]:
        return [UnsureShelf(kind(self.output_folder).library()) for kind in KINDS] if self.output_folder else []


class TestedPacks:
    """The packs that were tried with this tool, for the player who wants some to begin with."""
    TITLE = "Packs we tested"
    ABOUT = ("Made by others and not part of this tool. The links open in your browser. Download the pack there, then "
             "add the file above, as it is.")
    MOVED = "May move. If it doesn't open, see the pack's page."

    @staticmethod
    def all() -> List[TestedPack]:
        return TestedPack.all()


KINDS: Tuple[Type[Collection], ...] = (Camos, Gloves)
