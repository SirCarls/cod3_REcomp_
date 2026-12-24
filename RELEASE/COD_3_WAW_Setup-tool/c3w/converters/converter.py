"""What every converter of the player's files does the same way: it says what to expect of the picked games, tells how
far it is, ends early when it is told to or the drive is full, and leaves the game's list right however it ends."""
from __future__ import annotations

import enum
from pathlib import Path
from typing import Callable, Iterable, List, Optional

from ..seven_zip import SevenZip
from .asset_library import AssetLibrary
from .conversion_report import ConversionReport
from .errors import Fault, ImportEnded
from .opened_places import OpenedPlaces
from .rippers.locked_games import LockedGames, UnopenedGames
from .rippers.ripper_list import KnownRipper
from .sources.archive_opener import ArchiveOpener
from .sources.console_games import ConsoleGames
from .sources.game_folders import GameFolders
from .sources.pack_names import PackNames
from .sources.source_finder import SourceFinder
from .sources.title_updates import TitleUpdates
from .pool.seen_things import SeenThings
from .unsure_shelf import UnsureShelf


class Take(enum.Enum):
    """What is taken of all that the picked folders hold."""
    NAMED = "only what is one by its name"                          # of a game's folder, which holds much else
    NAMED_OR_ALL = "the same, or everything when no name says so"   # of a pack
    ALL = "everything, whatever its name"
    FITTING = "NAMED_OR_ALL for a folder of pictures, NAMED for one that holds a game, a mod or models"


class Import:
    """One import while it runs."""

    def __init__(self, picked: List[Path], take: Take, report: ConversionReport, archives: ArchiveOpener,
                 locked_games: LockedGames,
                 progress: Optional[Callable[[int, int], None]], should_stop: Optional[Callable[[], bool]],
                 zone_pictures: Optional[dict] = None) -> None:
        self.picked = picked
        self.take = take
        self.report = report
        self.archives = archives
        self.locked_games = locked_games
        self._progress = progress
        self._should_stop = should_stop
        self.zone_pictures = zone_pictures

    def step(self, done: int, of_all: int) -> None:
        """To be called with how many are done and how many there are, before the first and after each."""
        if self._progress:
            self._progress(done, of_all)
        if self._should_stop and self._should_stop():
            raise ImportEnded("it was stopped")


class Converter:
    """What every import does the same way: say what to expect, tell how far it is, end early, save the lists."""

    def __init__(self, library: AssetLibrary,
                 get_seven_zip: Callable[[], Optional[SevenZip]] = SevenZip.installed,
                 get_ripper: Optional[Callable[[KnownRipper], Optional[Path]]] = None) -> None:
        """get_seven_zip: gives the 7-Zip that opens .rar and .7z files; None when there is none. It is asked when the
        first such file is met.
        get_ripper: see LockedGames. Without it, the player is told how to get at the locked games' things."""
        self.library = library
        self.shelf = UnsureShelf(library)         # for what may not be what the player wants
        self._get_seven_zip = get_seven_zip
        self._get_ripper = get_ripper

    def convert(self, picked: Iterable[Path], take: Take = Take.NAMED,
                say: Optional[Callable[[str], None]] = None,
                progress: Optional[Callable[[int, int], None]] = None,
                should_stop: Optional[Callable[[], bool]] = None,
                known_updates: Iterable[Path] = (), opened: Optional[OpenedPlaces] = None) -> ConversionReport:
        """Imports what the picked folders, archives and files hold.

        say: is given every line for the log, as it comes.
        progress: is told how much is done, and how much there is.
        should_stop: is asked now and then; True ends the import there.
        known_updates: places with updates that aren't imported now; what they replace on a disc is left out.
        opened: what this converter shares with another one; whoever gives it closes it."""
        picked = TitleUpdates.in_line(Path(one) for one in picked)
        report = self._new_report(say)
        own = opened or OpenedPlaces(self._get_seven_zip, should_stop, self.work_in, PackNames(picked))
        locked_games = LockedGames(report.about, self.work_in, self._get_ripper, should_stop, own.levels)
        report.advise(GameFolders(picked).advice(report.about, locked_games.advice))
        try:
            own.lock_game()
            own.archives.start_over()
            self._read_lists_again()
            self._convert_locked(Import(picked, take, report, own.archives, locked_games, progress, should_stop,
                                        own.zone_pictures),
                                 TitleUpdates.in_line(known_updates))
        except ImportEnded as end:                    # another import runs, or a list is left alone
            self._end_early(report, end)
        except Exception as error:                    # nothing may end in a crash (see Fault)
            self._end_early(report, ImportEnded(Fault.words(error)))
        finally:
            if opened is None:
                own.close()
        report.tell(report.summary() + (f"; they are in {self.library.folder}" if report.stored else ""))
        return report

    def look(self, picked: Iterable[Path], seen: SeenThings, work_in: Path, take: Take = Take.NAMED,
             say: Optional[Callable[[str], None]] = None,
             progress: Optional[Callable[[int, int], None]] = None,
             should_stop: Optional[Callable[[], bool]] = None,
             known_updates: Iterable[Path] = (), opened: Optional[OpenedPlaces] = None) -> ConversionReport:
        """Tells `seen` what convert() would make of these places, and makes none of it. Nothing is written into the
        game: what has to be unpacked is unpacked into `work_in`, and a game that only a ripper opens isn't opened.
        The other arguments are convert()'s."""
        picked = TitleUpdates.in_line(Path(one) for one in picked)
        report = self._new_report(say)
        own = opened or OpenedPlaces(self._get_seven_zip, should_stop, work_in, PackNames(picked))
        locked_games = UnopenedGames(report.about, work_in, self._get_ripper, should_stop, own.levels)
        report.advise(GameFolders(picked).advice(report.about, locked_games.advice))
        try:
            own.archives.start_over()
            with locked_games:
                for place in TitleUpdates.in_line(known_updates):
                    self._note_update(place, own.archives)
                self._look_at_all(Import(picked, take, report, own.archives, locked_games, progress, should_stop,
                                         own.zone_pictures),
                                  seen)
            report.opened_later = locked_games.left_closed
        except ImportEnded as end:
            self._end_early(report, end)
        except Exception as error:                    # nothing may end in a crash (see Fault)
            self._end_early(report, ImportEnded(Fault.words(error)))
        finally:
            if opened is None:
                own.close()
        return report

    def _convert_locked(self, this: Import, known_updates: List[Path]) -> None:
        """The import itself, while no other one writes into this game."""
        try:
            with this.locked_games:
                for place in known_updates:
                    self._note_update(place, this.archives)
                self._convert_all(this)
                self._tell_of(ConsoleGames(this.archives.console_titles), this.report)
            this.report.tell_not_read(this.locked_games.refused)
            this.report.waiting.update(one for one in this.picked for folder in this.locked_games.to_try_again
                                       if folder == one or one in folder.parents)
        except ImportEnded as end:
            self._end_early(this.report, end)
        except Exception as error:
            self._end_early(this.report, ImportEnded(Fault.words(error)))
        finally:
            self._save_lists(this.report)

    @staticmethod
    def _end_early(report: ConversionReport, end: ImportEnded) -> None:
        report.ended_early = str(end)
        report.tell(f"ended early: {end}")

    @staticmethod
    def _note_update(place: Path, archives: ArchiveOpener) -> None:
        """Lists what is in it, which notes what it replaces, and takes nothing."""
        for _file in SourceFinder(place, lambda _path: True, archives=archives).files():
            pass

    def _read_lists_again(self) -> None:
        """Another import may have added to them since this converter was made."""
        self.library.read_again()
        self.library.check_list()                      # before anything is converted that couldn't be listed
        self.shelf = UnsureShelf(self.library)
        self.shelf.library.check_list()

    @staticmethod
    def _tell_of(games: ConsoleGames, report: ConversionReport) -> None:
        for line in games.lines():
            report.tell(line)
        report.advise(games.advice(report.about))

    @property
    def work_in(self) -> Path:
        """Where large files are unpacked for as long as they are read: on the disk that the camos go to. The system's
        own place for such files is a part of the memory on some Linux systems."""
        return self.library.folder.parent

    def _save_lists(self, report: ConversionReport) -> None:
        """If that fails, the lists are as they were; what was made since is made again the next time."""
        try:
            self.library.save_index()
            self.shelf.save()
        except (ImportEnded, OSError) as error:
            report.ended_early = str(error) if isinstance(error, ImportEnded) else (
                f"the game's folder can't be written to ({error.strerror})"
                + (". If the game is running, close it" if isinstance(error, PermissionError) else ""))
            report.tell(f"the list was not saved: {report.ended_early}")

    @staticmethod
    def _one(name: str, work: Callable[[], None], report: ConversionReport) -> None:
        """Does the work for one thing of many. A file nobody has seen before can still find a fault in this tool, or
        need more memory than there is; that costs the player this one thing and not the whole import. The log then
        has what is needed to mend it."""
        try:
            work()
        except ImportEnded:
            raise
        except Exception as error:
            report.fail(name, Fault.words(error))

    def _new_report(self, say: Optional[Callable[[str], None]]) -> ConversionReport:
        raise NotImplementedError

    def _convert_all(self, this: Import) -> None:
        raise NotImplementedError

    def _look_at_all(self, this: Import, seen: SeenThings) -> None:
        raise NotImplementedError
