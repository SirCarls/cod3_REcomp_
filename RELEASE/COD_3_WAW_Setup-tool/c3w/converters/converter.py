"""What every converter of the player's files does the same way: it says what to expect of the picked games, tells how
far it is, ends early when it is told to or the drive is full, and leaves the game's list right however it ends."""
from __future__ import annotations

from pathlib import Path
from typing import Callable, Iterable, List, Optional

from .asset_library import AssetLibrary
from .conversion_report import ConversionReport
from .errors import ImportEnded
from .sources.game_folders import GameFolders


class Converter:
    def __init__(self, library: AssetLibrary) -> None:
        self.library = library

    def convert(self, picked: Iterable[Path], take_everything: bool = False,
                say: Optional[Callable[[str], None]] = None,
                progress: Optional[Callable[[int, int], None]] = None,
                should_stop: Optional[Callable[[], bool]] = None) -> ConversionReport:
        """Imports what the picked folders, archives and files hold.

        take_everything: also what doesn't sound like it by its name.
        say: is given every line for the log, as it comes.
        progress: is told how much is done, and how much there is.
        should_stop: is asked now and then; True ends the import there."""
        picked = [Path(one) for one in picked]
        report = self._new_report(say)
        report.advise(GameFolders(picked).advice(report.about))

        def step(done: int, of_all: int) -> None:
            if progress:
                progress(done, of_all)
            if should_stop and should_stop():
                raise ImportEnded("it was stopped")

        try:
            self._convert_all(picked, take_everything, report, step)
        except ImportEnded as end:
            report.ended_early = str(end)
            report.tell(f"ended early: {end}")
        finally:
            self.library.save_index()
        report.tell(report.summary() + (f"; they are in {self.library.folder}" if report.stored else ""))
        return report

    def _new_report(self, say: Optional[Callable[[str], None]]) -> ConversionReport:
        raise NotImplementedError

    def _convert_all(self, picked: List[Path], take_everything: bool, report: ConversionReport,
                     step: Callable[[int, int], None]) -> None:
        """step: to be called with how many are done and how many there are, before the first and after each."""
        raise NotImplementedError
