"""Looks into the places of the pool and says what each would give. Nothing is converted and nothing is written into
the game: the small pictures, and what has to be unpacked to read them, go into a folder of their own beside the
game's data, which is emptied the next time.

    SourceList.in_game_folder(game_folder).add([Path("Camo pack.zip")])
    contents = PoolLook(game_folder).run(say=print)

A place that was looked at is remembered for as long as it doesn't change."""
from __future__ import annotations

import json
import os
import shutil
import threading
from pathlib import Path
from typing import Callable, Dict, FrozenSet, Iterable, List, NamedTuple, Optional, Set

from ...seven_zip import SevenZip
from ..camos.camo_converter import CamoConverter
from ..camos.camo_library import CamoLibrary
from ..conversion_report import ConversionReport
from ..converter import Take
from ..errors import Fault
from ..gloves.arms_library import ArmsLibrary
from ..gloves.glove_converter import GloveConverter
from ..one_press import OnePress
from ..opened_places import OpenedPlaces
from ..rippers.ripper_list import KnownRipper
from ..sources.source_list import SourceList, SourceStamp
from ..sources.title_updates import TitleUpdates
from .found_thing import FoundThing
from .pool_contents import PlaceContents, PoolContents
from .seen_things import SeenThings
from .things_in_game import ThingsInGame


class LookedAt(NamedTuple):
    """What is remembered of one place."""
    stamp: str
    contents: PlaceContents
    arms: Dict[str, Set[str]]            # arms it would add -> their pictures' names, for other places' skins
    arms_known: FrozenSet[str]           # the arms of other places that were known when it was looked at
    has_skins: bool                      # then it is looked at again when those change


class PoolLook:
    """Kept for as long as the page is, and cached portably on disk so reopening the tool doesn't re-read huge discs."""
    FOLDER = "camo_look"
    CACHE_FILE = "cache.json"
    CACHE_VERSION = 1
    MOST_ROUNDS = 8                      # places added while it runs, and skins whose arms a later place has

    def __init__(self, game_folder: Path,
                 get_seven_zip: Callable[[], Optional[SevenZip]] = SevenZip.installed,
                 get_ripper: Optional[Callable[[KnownRipper], Optional[Path]]] = None) -> None:
        """get_seven_zip, get_ripper: see Converter. No ripper is run by a look."""
        self.game_folder = Path(game_folder)
        self._get_seven_zip = get_seven_zip
        self._get_ripper = get_ripper
        self._folder = self.game_folder / self.FOLDER
        self._cache_path = self._folder / self.CACHE_FILE
        self._lock = threading.RLock()
        self._looked: Dict[Path, LookedAt] = {}
        self._stamps: Dict[Path, str] = {}   # of the places that this run has checked and not yet looked at
        self._pictures_folders = 0
        self._in_game = ThingsInGame(self.game_folder)
        work = self._folder / "work"
        if work.is_dir() and not work.is_symlink():
            shutil.rmtree(work, ignore_errors=True)
        self._load_cache()

    def clear(self) -> None:
        """Forgets every place and takes away what looking at them left on the disk."""
        with self._lock:
            self._looked.clear()
            self._pictures_folders = 0
        if self._folder.is_dir() and not self._folder.is_symlink():
            shutil.rmtree(self._folder, ignore_errors=True)

    def use(self, get_seven_zip: Callable[[], Optional[SevenZip]],
            get_ripper: Optional[Callable[[KnownRipper], Optional[Path]]]) -> None:
        """For the next run: they belong to the job that runs it."""
        self._get_seven_zip, self._get_ripper = get_seven_zip, get_ripper

    def contents(self) -> PoolContents:
        """What is known now, without reading any of the places."""
        places = self._sources().places()
        with self._lock:
            return PoolContents([self._in_game.mark(self._known(place)) for place in places])

    def note_converted(self) -> None:
        """After a conversion, however it ended: which places are done now. None is looked into."""
        sources = self._sources()
        for place in sources.places():
            if os.path.exists(place):
                self._check(sources, place)

    def forget(self, places: Iterable[Path]) -> None:
        """For places that were put into the pool anew: the next run looks at them again."""
        with self._lock:
            changed = False
            for place in places:
                if self._looked.pop(Path(place), None) is not None:
                    changed = True
            if changed:
                self._save_cache()

    def run(self, say: Optional[Callable[[str], None]] = None,
            progress: Optional[Callable[[float], None]] = None,
            should_stop: Optional[Callable[[], bool]] = None,
            place_done: Optional[Callable[[], None]] = None,
            status: Optional[Callable[[str], None]] = None) -> PoolContents:
        """Looks at every place that is new or has changed, also at one that is put into the pool while this runs.
        progress: see OnePress.run. place_done: called after each place, so that it can be shown before the rest.
        status: optional short text for the window's status line."""
        checked: Set[Path] = set()
        with self._lock:
            self._stamps.clear()
        for _round in range(self.MOST_ROUNDS):
            sources = self._sources()
            new = [place for place in sources.places() if place not in checked and os.path.exists(place)]
            for place in new:
                if should_stop and should_stop():
                    return self.contents()
                checked.add(place)
                self._check(sources, place)
            to_do = [place for place in sources.places() if self._is_to_do(sources, place)]
            if not to_do and not new:
                break
            updates = [place for place in sources.places() if place not in to_do and TitleUpdates.is_in(place)]
            for number, place in enumerate(to_do):
                if should_stop and should_stop():
                    return self.contents()
                self._look_at(sources, place, updates, say, self._share(progress, number, len(to_do)), should_stop,
                              status)
                if should_stop and should_stop():
                    return self.contents()
                if place_done:
                    place_done()
        return self.contents()

    def _sources(self) -> SourceList:
        return SourceList.in_game_folder(self.game_folder)

    def _known(self, place: Path) -> PlaceContents:
        if not os.path.exists(place):
            return PlaceContents(place, PlaceContents.GONE)
        with self._lock:
            looked = self._looked.get(place)
        return looked.contents if looked else PlaceContents(place, PlaceContents.NOT_LOOKED)

    def _check(self, sources: SourceList, place: Path) -> None:
        """Drops what is remembered of a place that has changed, and notes one that is converted already."""
        stamp = self._stamp_of(place)
        with self._lock:
            self._stamps[place] = stamp
            looked = self._looked.get(place)
            if sources.is_done(place, stamp):
                contents = PlaceContents(place, PlaceContents.CONVERTED)
                self._looked[place] = LookedAt(stamp, contents, {}, frozenset(), False)
            elif looked and (looked.stamp != stamp or looked.contents.state == PlaceContents.CONVERTED):
                del self._looked[place]

    def _is_to_do(self, sources: SourceList, place: Path) -> bool:
        if not os.path.exists(place):
            return False
        with self._lock:
            looked = self._looked.get(place)
        if looked is None:
            return True
        return looked.has_skins and looked.arms_known != frozenset(self._arms_of_others(sources, place))

    def _arms_of_others(self, sources: SourceList, place: Path) -> Dict[str, Set[str]]:
        arms: Dict[str, Set[str]] = {}
        with self._lock:
            for other in sources.places():
                if other != place and other in self._looked:
                    arms.update(self._looked[other].arms)
        return arms

    def _look_at(self, sources: SourceList, place: Path, updates: List[Path], say, progress, should_stop,
                 status: Optional[Callable[[str], None]] = None) -> None:
        # A stamp from before the look, however long ago: what changes from then on is looked at again the next time.
        with self._lock:
            stamp = self._stamps.pop(place, None)
            self._pictures_folders += 1
            pictures_dir = self._folder / "pictures" / str(self._pictures_folders)
        stamp = stamp or self._stamp_of(place)
        seen = SeenThings(pictures_dir)
        others = self._arms_of_others(sources, place)
        seen.arms_to_come.update(others)
        reports: List[ConversionReport] = []
        work = self._folder / "work"
        try:
            work.mkdir(parents=True, exist_ok=True)
        except OSError as error:
            self._remember(place, stamp, seen, others, reports,
                           [(place.name, f"the output folder can't be written to ({error.strerror})")])
            return
        jobs = []
        if OnePress.for_gloves([place]):
            jobs.append(("gloves", GloveConverter(ArmsLibrary.in_game_folder(self.game_folder), self._get_seven_zip,
                                                  self._get_ripper), Take.NAMED))
        if OnePress.for_camos([place]):
            jobs.append(("camos", CamoConverter(CamoLibrary.in_game_folder(self.game_folder), self._get_seven_zip,
                                                self._get_ripper), Take.FITTING))
        with OpenedPlaces(self._get_seven_zip, should_stop, work, sources.pack_names()) as opened:
            for number, (label, converter, take) in enumerate(jobs):
                if should_stop and should_stop():
                    return                           # don't start the next converter after Cancel
                if status:
                    status(f"Looking in {place.name or place} ({label})...")
                share = None if progress is None else (
                    lambda done, there_are, number=number: progress(
                        (number + (done / there_are if there_are else 1.0)) / len(jobs)))
                reports.append(converter.look([place], seen, work, take, say, share, should_stop, updates, opened))
        if should_stop and should_stop():
            return                           # half looked at is not looked at
        self._remember(place, stamp, seen, others, reports, [])

    def _remember(self, place: Path, stamp: str, seen: SeenThings, others: Dict[str, Set[str]],
                  reports: List[ConversionReport], problems: list) -> None:
        for report in reports:
            problems += report.failed + report.not_read
            if report.ended_early:
                problems.append((place.name or str(place), report.ended_early))
        notes = [line for report in reports for line in report.advice]
        contents = PlaceContents(place, PlaceContents.LOOKED, tuple(seen.things),
                                 tuple(dict.fromkeys(problems)), tuple(dict.fromkeys(notes)),
                                 any(report.opened_later for report in reports))
        arms = {arms_id: names for arms_id, names in seen.arms_to_come.items() if arms_id not in others}
        has_skins = seen.has_skins or any(report.waiting for report in reports)
        with self._lock:
            self._looked[place] = LookedAt(stamp, contents, arms, frozenset(others), has_skins)
            self._save_cache()

    def _load_cache(self) -> None:
        """Loads cached look results from camo_look/cache.json using relative thumbnail paths."""
        pics_root = self._folder / "pictures"
        if pics_root.is_dir() and not pics_root.is_symlink():
            for child in pics_root.iterdir():
                if child.name.isdigit():
                    self._pictures_folders = max(self._pictures_folders, int(child.name))
        if not self._cache_path.is_file():
            return
        try:
            raw = json.loads(self._cache_path.read_text(encoding="utf-8"))
        except (OSError, ValueError, TypeError):
            return
        if (not isinstance(raw, dict) or raw.get("version") != self.CACHE_VERSION
                or raw.get("converters") != SourceStamp.CONVERTERS):
            return
        folder_resolved = self._folder.resolve()
        for entry in raw.get("places", ()):
            try:
                place = Path(entry["place"])
                stamp = str(entry["stamp"])
                state = str(entry["state"])
                things = []
                for item in entry.get("things", ()):
                    pic: Optional[Path] = None
                    rel = item.get("picture")
                    if isinstance(rel, str) and rel:
                        candidate = (self._folder / rel).resolve()
                        if folder_resolved in candidate.parents and candidate.is_file():
                            pic = candidate
                    picked = Path(item["picked"]) if isinstance(item.get("picked"), str) else None
                    things.append(FoundThing(
                        str(item["kind"]), str(item["name"]), picked, str(item["state"]),
                        str(item.get("why", "")), bool(item.get("moves", False)), int(item.get("bytes_needed", 0)),
                        pic, str(item.get("contents", "")), str(item.get("asset_id", "")), str(item.get("doubt", ""))))
                problems = tuple((str(a), str(b)) for a, b in entry.get("problems", ()))
                notes = tuple(str(n) for n in entry.get("notes", ()))
                contents = PlaceContents(place, state, tuple(things), problems, notes, bool(entry.get("opened_later", False)))
                arms = {str(k): set(v) for k, v in entry.get("arms", {}).items()}
                arms_known = frozenset(str(k) for k in entry.get("arms_known", ()))
                self._looked[place] = LookedAt(stamp, contents, arms, arms_known, bool(entry.get("has_skins", False)))
            except (KeyError, TypeError, ValueError):
                continue

    def _save_cache(self) -> None:
        """Persists look results atomically with relative thumbnail paths so the game folder stays portable."""
        if not self._looked:
            self._cache_path.unlink(missing_ok=True)
            return
        places = []
        for place, looked in self._looked.items():
            c = looked.contents
            things = []
            for t in c.things:
                rel_pic = ""
                if t.picture is not None:
                    try:
                        rel_pic = t.picture.relative_to(self._folder).as_posix()
                    except ValueError:
                        rel_pic = ""
                things.append({
                    "kind": t.kind, "name": t.name, "picked": str(t.picked) if t.picked is not None else None,
                    "state": t.state, "why": t.why, "moves": t.moves, "bytes_needed": t.bytes_needed,
                    "picture": rel_pic, "contents": t.contents, "asset_id": t.asset_id, "doubt": t.doubt,
                })
            places.append({
                "place": str(place), "stamp": looked.stamp, "state": c.state,
                "things": things, "problems": [list(p) for p in c.problems],
                "notes": list(c.notes), "opened_later": c.opened_later,
                "arms": {k: sorted(v) for k, v in looked.arms.items()},
                "arms_known": sorted(looked.arms_known), "has_skins": looked.has_skins,
            })
        try:
            self._folder.mkdir(parents=True, exist_ok=True)
            tmp = self._cache_path.with_name(self._cache_path.name + ".tmp")
            tmp.write_text(json.dumps({"version": self.CACHE_VERSION, "converters": SourceStamp.CONVERTERS,
                                       "places": places}, indent=1), encoding="utf-8")
            os.replace(tmp, self._cache_path)
        except OSError:
            pass                                     # cache is best-effort; look still succeeded

    @staticmethod
    def _stamp_of(place: Path) -> str:
        try:
            return SourceStamp.of(place)
        except Exception as error:               # the look itself says why it can't be read
            return Fault.words(error)

    @staticmethod
    def _share(progress: Optional[Callable[[float], None]], number: int,
               of_all: int) -> Optional[Callable[[float], None]]:
        return None if progress is None else (lambda done: progress((number + done) / of_all))
