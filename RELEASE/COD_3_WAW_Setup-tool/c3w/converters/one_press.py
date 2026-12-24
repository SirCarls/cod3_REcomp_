"""Everything the player's places hold, in one go: arms and gloves first, camos after, nothing to choose.

    sources = SourceList.in_game_folder(game_folder)
    sources.add([Path("Black Ops"), Path("Camo pack.rar"), Path("a mod")])
    report = OnePress(game_folder).run(sources, say=print)

Gloves come first because a pack's skins are new pictures for arms, and the arms may be in another of the places."""
from __future__ import annotations

import os
from pathlib import Path
from typing import Callable, Dict, List, Optional

from ..seven_zip import SevenZip
from .camos.camo_converter import CamoConverter
from .camos.camo_library import CamoLibrary
from .camos.picture_name import PictureName
from .conversion_report import ConversionReport
from .converter import Take
from .gloves.arms_library import ArmsLibrary
from .gloves.glove_converter import GloveConverter
from .opened_places import OpenedPlaces
from .pictures.readers.picture_reader import PictureReader
from .rippers.ripper_list import KnownRipper
from .sources.source_list import SourceList, SourceStamp
from .sources.title_updates import TitleUpdates
from .wording import Wording


class OnePressReport:
    """What came of each place, in the order of the list."""

    def __init__(self) -> None:
        self.gone: List[Path] = []                    # not there now: a drive that isn't connected, a moved folder
        self.unchanged: List[Path] = []               # done before
        self.tried: List[Path] = []
        self.parts: List[ConversionReport] = []       # the gloves' and the camos'

    @property
    def ended_early(self) -> str:
        return next((part.ended_early for part in self.parts if part.ended_early), "")

    @property
    def added(self) -> int:
        return sum(len(part.stored) for part in self.parts)

    @property
    def unsure(self) -> int:
        """How many things the player should look at."""
        return sum(sum(part.unsure_from.values()) for part in self.parts)

    @property
    def came_to_something(self) -> bool:
        """See ConversionReport."""
        return not self.ended_early and any(part.came_to_something for part in self.parts)

    @property
    def advice(self) -> List[str]:
        return list(dict.fromkeys(line for part in self.parts for line in part.advice))

    @property
    def has_failures(self) -> bool:
        return any(part.failed for part in self.parts)

    def of(self, place: Path) -> str:
        """What came of one place, in a few words."""
        if place in self.gone:
            return "not there now"
        if place in self.unchanged:
            return "nothing new since last time"
        stored = {part.about: part.stored_from[place] for part in self.parts}
        words = self.count(stored.get("camos", 0), stored.get("gloves", 0))
        doubles = sum(part.doubles_from[place] for part in self.parts)
        if doubles:
            words += f"{', ' if words else ''}{doubles} the game has already"
        unsure = sum(part.unsure_from[place] for part in self.parts)
        if unsure:
            words += f"{', ' if words else ''}{unsure} to look at yourself"
        return words or ("not finished" if self.ended_early else "nothing found that can be used")

    @staticmethod
    def count(camos: int, gloves: int) -> str:
        """ "3 camos and 1 pair of gloves"; "" for none of both """
        words = [Wording.count(camos, "camo", "camos")] if camos else []
        words += [Wording.count(gloves, "pair of gloves", "pairs of gloves")] if gloves else []
        return " and ".join(words)


class OnePress:
    """The page's one button: everything the player's places hold, arms first and camos after."""

    def __init__(self, game_folder: Path,
                 get_seven_zip: Callable[[], Optional[SevenZip]] = SevenZip.installed,
                 get_ripper: Optional[Callable[[KnownRipper], Optional[Path]]] = None) -> None:
        """get_seven_zip, get_ripper: see Converter."""
        self._game_folder = Path(game_folder)
        self._ask_for_seven_zip = get_seven_zip
        self._get_ripper = get_ripper
        self._lacked_seven_zip = False

    def run(self, sources: SourceList, say: Optional[Callable[[str], None]] = None,
            progress: Optional[Callable[[float], None]] = None,
            should_stop: Optional[Callable[[], bool]] = None) -> OnePressReport:
        """say, should_stop: see Converter.convert. progress: is told how much of all is done, from 0 to 1."""
        report = OnePressReport()
        stamps = self._places_to_do(sources, report)
        # A disc that is read now mustn't give what an update from an earlier press has replaced.
        known_updates = [place for place in report.unchanged if stamps and TitleUpdates.is_in(place)]
        jobs = ((GloveConverter(ArmsLibrary.in_game_folder(self._game_folder), self._get_seven_zip, self._get_ripper),
                 self.for_gloves(report.tried), Take.NAMED),
                (CamoConverter(CamoLibrary.in_game_folder(self._game_folder), self._get_seven_zip, self._get_ripper),
                 self.for_camos(report.tried), Take.FITTING))
        with OpenedPlaces(self._get_seven_zip, should_stop, jobs[0][0].work_in, sources.pack_names()) as opened:
            for number, (converter, places, take) in enumerate(jobs):
                if places and not report.ended_early:
                    report.parts.append(converter.convert(
                        places, take, say, self._share(progress, number, len(jobs)), should_stop, known_updates,
                        opened))
        if not report.ended_early and not self._lacked_seven_zip:
            for place, stamp in stamps.items():
                # (What waits for something else, as a skin does for its arms, is tried again the next time.)
                if not any(part.waiting[place] for part in report.parts):
                    self._set_done(sources, place, stamp, say)
        return report

    @staticmethod
    def _set_done(sources: SourceList, place: Path, stamp: str, say: Optional[Callable[[str], None]]) -> None:
        try:
            sources.set_done(place, stamp)
        except OSError as error:                      # everything is made; it only costs time the next time
            if say:
                say(f"{place} will be gone through again the next time: the list can't be written ({error.strerror})")

    @staticmethod
    def _places_to_do(sources: SourceList, report: OnePressReport) -> Dict[Path, str]:
        """Those that are new or have changed, with their stamps from before they are read."""
        stamps = {}
        for place in sources.places():
            if not os.path.exists(place):
                report.gone.append(place)
                continue
            try:
                stamp = SourceStamp.of(place)
            except Exception:                        # the import says why it can't be read
                report.tried.append(place)
                continue
            if sources.is_done(place, stamp):
                report.unchanged.append(place)
            else:
                stamps[place] = stamp
                report.tried.append(place)
        return stamps

    @classmethod
    def for_gloves(cls, places: List[Path]) -> List[Path]:
        """Of the pictures that were picked themselves, only what arms wear; of one folder one is enough, for the others
        of the skin are found beside it."""
        skins: Dict[Path, Path] = {}
        for place in filter(cls._is_a_picture_for_arms, places):
            skins.setdefault(place.parent, place)
        return [place for place in places if not cls._is_a_picture(place) or place in skins.values()]

    @classmethod
    def for_camos(cls, places: List[Path]) -> List[Path]:
        return [place for place in places if not cls._is_a_picture_for_arms(place)]

    @staticmethod
    def _is_a_picture(place: Path) -> bool:
        return place.suffix.lower() in PictureReader.ENDINGS and place.is_file()

    @classmethod
    def _is_a_picture_for_arms(cls, place: Path) -> bool:
        return cls._is_a_picture(place) and PictureName(place.stem).is_worn_by_arms

    def _get_seven_zip(self) -> Optional[SevenZip]:
        seven_zip = self._ask_for_seven_zip()
        self._lacked_seven_zip = seven_zip is None or not seven_zip.unpacks_rar
        return seven_zip

    @staticmethod
    def _share(progress: Optional[Callable[[float], None]], number: int,
               of_all: int) -> Optional[Callable[[int, int], None]]:
        """Turns "3 of 10 done" of one job into the share of all jobs."""
        if progress is None:
            return None
        return lambda done, there_are: progress((number + (done / there_are if there_are else 1.0)) / of_all)
