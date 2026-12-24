"""Finds the models in a game's fast files (.ff)."""
from __future__ import annotations

from collections import defaultdict
from typing import Callable, Dict, Iterable, Iterator, List, Optional, Set, Tuple

from ...errors import ConversionError
from ...sources.source_file import SourceFile
from ...sources.source_index import SourceIndex
from ..found_model import FoundModel
from ..material import Material
from ..model import Model
from .console_picture import ConsolePicture
from .console_pictures import ConsolePictures
from .fast_file import FastFile
from .model_reader import ZoneModelReader
from .open_zones import OpenZones
from .shared_part_finder import SharedPartFinder
from .zone_pictures import ZonePictures

WantsName = Callable[[str], bool]
WantsBones = Optional[Callable[[Iterable[str]], bool]]          # None: only names count


class FastFileModels:
    """A game has the same model in many of its fast files, and not each of them says everything about it: its picture
    may only be named in another one. So a model is taken from the first file that has all of it. The few that are
    whole in no file come at the end, with what the files say about them put together.

    A console's fast file has the pictures in it too. Those of a file with a wanted model go into the index, where they
    are found like a PC game's (ConsolePicture)."""

    def __init__(self, index: SourceIndex, zone_pictures: Optional[dict] = None) -> None:
        self.files = [file for file in index.files if self._is_one(file.path.lower())]
        self._index = index
        self._zones = OpenZones(self.files)
        self._pictures = ConsolePictures(self._zones, index.nearest)
        self._zone_pictures = zone_pictures
        self._not_read: Dict[str, List[str]] = defaultdict(list)     # why -> the files
        self._done: Set[tuple] = set()
        self._complete_names: Set[tuple] = set()                   # (picked, game, name) with has_all_numbers=True
        self._known_by_bones: Set[tuple] = set()                     # and not by their names
        self._waiting: Dict[tuple, SourceFile] = {}                  # model -> a file that has a part of it
        self._materials: Dict[tuple, List[Material]] = {}            # model -> the best known, one a surface
        self._by_name: Dict[tuple, Material] = {}                    # (game, name) -> all that is known of it

    @classmethod
    def wants(cls, path: str) -> bool:
        """The files a model or its pictures can be in, by their path in small letters."""
        return cls._is_one(path) or ConsolePicture.may_be_in(path)

    @staticmethod
    def _is_one(path: str) -> bool:
        return path.endswith(FastFile.ENDING)

    @property
    def notes(self) -> List[str]:
        """What the player should know about the files, a line each."""
        return self._zones.notes + self._pictures.notes

    @property
    def refused(self) -> List[Tuple[str, str]]:
        """(what, why) of the files that could not be opened, those with the same reason together."""
        return [(paths[0] if len(paths) == 1 else f"{paths[0]} and {len(paths) - 1} more", why)
                for why, paths in self._not_read.items()]

    def in_file(self, file: SourceFile, wants: WantsName, wants_bones: WantsBones = None) -> Iterator[FoundModel]:
        """The models in this file that are wanted for their name or their bones, whole, and not in an earlier file."""
        models = self._open(file, wants if wants_bones is None else lambda _name: True)
        for model in models:
            self._remember(file, model)
        for model in models:
            key = self._key(file, model)
            if key in self._done:
                continue
            if not wants(model.name):
                if not self._has_bones(model, wants_bones):
                    continue
                self._known_by_bones.add(key)
            if model.has_all_numbers:
                self._complete_names.add(key[:3])
            materials = self._put_together(key, model.materials)
            if model.has_all_numbers and all(material.is_known for material in materials):
                self._done.add(key)
                self._waiting.pop(key, None)
                yield self._found(file, model, materials)
            elif model.has_all_numbers or (key not in self._waiting and key[:3] not in self._complete_names):
                self._waiting[key] = file

    def the_rest(self) -> Iterator[FoundModel]:
        """After the last file: the models that no file has all of."""
        for file in list(dict.fromkeys(self._waiting.values())):
            waiting = {key for key, first_file in self._waiting.items() if first_file is file}
            for model in self._open(file, lambda name: True):
                key = self._key(file, model)
                if key in waiting:
                    waiting.remove(key)
                    if not model.has_all_numbers and key[:3] in self._complete_names:
                        continue
                    yield self._found(file, model, self._put_together(key, model.materials))

    def _open(self, file: SourceFile, wants: WantsName) -> List[ZoneModelReader]:
        """All models of the file, if one of them is wanted: what they have in common is only found with all."""
        try:
            zone = self._zones.open(file)
        except ConversionError as error:
            self._not_read[str(error)].append(file.path)
            return []
        places = list(zone.models())
        cached = None
        if self._zone_pictures is not None and zone.format.is_of_a_console:
            cache_key = (file.picked, file.path.lower())
            cached = self._zone_pictures.get(cache_key)
            if cached is None:
                in_zone = ZonePictures(zone)
                items = [(pic, tuple(in_zone.parts_of(pic))) for pic in map(in_zone.named, in_zone.names())]
                cached = (zone.format.title_number, items, in_zone.note)
                self._zone_pictures[cache_key] = cached
        if not any(wants(place.name) for place in places):
            return []
        pictures = (self._pictures.of_cached(file, cached[1], cached[2])
                    if cached is not None else self._pictures.of(file, zone))
        for picture in pictures:
            self._index.add(picture)
        models = []
        for place in places:
            try:
                models.append(ZoneModelReader(zone, place))
            except ConversionError:
                continue                              # what only looked like a model, or one with unknown parts
        SharedPartFinder.fill_in_all(zone, models)
        return models

    @staticmethod
    def _has_bones(model: ZoneModelReader, wants_bones: WantsBones) -> bool:
        try:
            return wants_bones is not None and wants_bones(model.bone_names)
        except ConversionError:
            return False                              # it isn't named like one either, so it is no loss

    @staticmethod
    def _key(file: SourceFile, model: ZoneModelReader) -> tuple:
        return file.picked, model.game, model.name.lower(), model.shape

    def _remember(self, file: SourceFile, model: ZoneModelReader) -> None:
        for material in model.materials:
            if material.name:
                key = file.picked, model.game, material.name
                self._by_name[key] = self._by_name.get(key, material).with_what_is_known_of(material)

    def _put_together(self, key: tuple, materials: List[Material]) -> List[Material]:
        """For each surface what the files so far say about its material."""
        known = [before.with_what_is_known_of(now)
                 for before, now in zip(self._materials.get(key, materials), materials)]
        self._materials[key] = [self._by_name.get((*key[:2], material.name), material) for material in known]
        return self._materials[key]

    def _found(self, file: SourceFile, model: ZoneModelReader, materials: List[Material]) -> FoundModel:
        def read() -> Model:
            whole = model.read()
            whole.materials = materials
            return whole

        found = FoundModel(model.name, file, read, model.game, is_one_of_many=True)
        found.is_known_by_its_bones = self._key(file, model) in self._known_by_bones
        return found
