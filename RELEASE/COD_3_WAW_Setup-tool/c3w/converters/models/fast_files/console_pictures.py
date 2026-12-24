"""The pictures in the level files of a console's games, as files. A game has the same picture in many of its levels;
each is given once, under the path it would have in the same game for the PC ("images/<name>")."""
from __future__ import annotations

from typing import Callable, List, Set

from ...errors import ConversionError
from ...pictures.xbox_360.texture_head import TextureHead
from ...sources.known_games import KnownGames
from ...sources.source_file import SourceFile
from .console_picture import ConsolePicture, FindBeside
from .fast_file import FastFile
from .open_zones import OpenZones
from .zone import Zone
from .zone_picture import ZonePicture
from .zone_pictures import ZonePictures


class ConsolePictures:
    """Finds and reads the pictures of a console's level file by their names."""

    def __init__(self, zones: OpenZones, find_beside: FindBeside) -> None:
        """find_beside: finds the files with the larger sizes, by a file near them and their name."""
        self.notes: List[str] = []                    # what the player should know, a line each
        self._zones = zones
        self._find_beside = find_beside
        self._given: Set[tuple] = set()               # (what was picked, the game's folder, name)

    def of_cached(self, file: SourceFile, items, note: str,
                  wants: Callable[[str], bool] = lambda _name: True) -> List[ConsolePicture]:
        """Same as of(), using previously scanned (ZonePicture, parts) metadata without re-opening the zone."""
        found = []
        for picture, parts in items:
            if wants(picture.name) and self._can_be_read(picture):
                one = ConsolePicture(file, picture, parts, self._zones, self._find_beside)
                key = (one.picked, one.game_folder.lower(), picture.name.lower())
                if key not in self._given:
                    self._given.add(key)
                    found.append(one)
        if note:
            self.notes.append(f"{file.path}: {note}")
        return found

    def of(self, file: SourceFile, zone: Zone,
           wants: Callable[[str], bool] = lambda _name: True) -> List[ConsolePicture]:
        """Those of this level file that are wanted by their names, without the ones that an earlier one had."""
        if not zone.format.is_of_a_console:
            return []
        in_zone = ZonePictures(zone)
        items = [(picture, tuple(in_zone.parts_of(picture))) for picture in map(in_zone.named, in_zone.names())]
        return self.of_cached(file, items, in_zone.note, wants)

    @staticmethod
    def _can_be_read(picture: ZonePicture) -> bool:
        return picture.head.kind == TextureHead.FLAT and (picture.pixels_at is not None or picture.larger is not None)


class PicturesInLevels:
    """Opens the level files that a search through folders and discs comes by, for the pictures in them (see
    SourceFinder). Files of the PC's games are left alone: those keep their pictures in archives."""

    def __init__(self, wants: Callable[[str], bool], kind: str, find_beside: FindBeside,
                 zone_pictures: dict = None) -> None:
        """wants: which pictures, by their names. kind: what they are for ("camos"); games that have none aren't
        opened. zone_pictures: optional shared metadata cache from OpenedPlaces."""
        self._wants = wants
        self._kind = kind
        self._zones = OpenZones()
        self._pictures = ConsolePictures(self._zones, find_beside)
        self._zone_pictures = zone_pictures

    @property
    def notes(self) -> List[str]:
        return self._pictures.notes

    @staticmethod
    def may_be_one(path: str) -> bool:
        """By its path in small letters."""
        return path.endswith(FastFile.ENDING)

    def files_of(self, file: SourceFile) -> List[SourceFile]:
        try:
            cache_key = (file.picked, file.path.lower())
            if self._zone_pictures is not None and cache_key in self._zone_pictures:
                title_number, items, note = self._zone_pictures[cache_key]
                if self._has_none(title_number):
                    return []
                return self._pictures.of_cached(file, items, note, self._wants)
            form = FastFile.known_format(file.read_head(FastFile.HEAD_BYTES))
            if form is None or not form.is_of_a_console or self._has_none(form.title_number):
                return []
            zone = self._zones.open(file)
            if self._zone_pictures is not None:
                in_zone = ZonePictures(zone)
                items = [(pic, tuple(in_zone.parts_of(pic))) for pic in map(in_zone.named, in_zone.names())]
                self._zone_pictures[cache_key] = (zone.format.title_number, items, in_zone.note)
                return self._pictures.of_cached(file, items, in_zone.note, self._wants)
            return self._pictures.of(file, zone, self._wants)
        except ConversionError:
            return []                                 # the search for gloves opens it too, and says why it can't

    def _has_none(self, title_number: str) -> bool:
        game = KnownGames.with_number(title_number)
        return game is not None and game.has_none(self._kind)
