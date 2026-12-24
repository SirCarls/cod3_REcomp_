"""Finds the models in a game's fast files (.ff)."""
from __future__ import annotations

from collections import defaultdict
from typing import Callable, Dict, Iterator, List, Set, Tuple

from ...errors import ConversionError
from ...sources.source_file import SourceFile
from ...sources.source_index import SourceIndex
from ..found_model import FoundModel
from ..material import Material
from ..model import Model
from .fast_file import FastFile
from .model_reader import ZoneModelReader
from .shared_part_finder import SharedPartFinder
from .zone import Zone

WantsName = Callable[[str], bool]


class FastFileModels:
    """A game has the same model in many of its fast files, and not each of them says everything about it: its picture
    may only be named in another one. So a model is taken from the first file that has all of it. The few that are
    whole in no file come at the end, with what the files say about them put together."""

    def __init__(self, index: SourceIndex) -> None:
        self.files = [file for file in index.files if self.wants(file.path.lower())]
        self._not_read: Dict[str, List[str]] = defaultdict(list)     # why -> the files
        self._done: Set[tuple] = set()
        self._waiting: Dict[tuple, SourceFile] = {}                  # model -> a file that has a part of it
        self._materials: Dict[tuple, List[Material]] = {}            # model -> the best known, one a surface
        self._by_name: Dict[tuple, Material] = {}                    # (game, name) -> all that is known of it

    @staticmethod
    def wants(path: str) -> bool:
        """The files a model can be in, by their path in small letters."""
        return path.endswith(FastFile.ENDING)

    @property
    def refused(self) -> List[Tuple[str, str]]:
        """(what, why) of the files that could not be opened, those with the same reason together."""
        return [(paths[0] if len(paths) == 1 else f"{paths[0]} and {len(paths) - 1} more", why)
                for why, paths in self._not_read.items()]

    def in_file(self, file: SourceFile, wants: WantsName) -> Iterator[FoundModel]:
        """The models in this file that are wanted, whole, and were not in an earlier file."""
        models = self._open(file, wants)
        for model in models:
            self._remember(file, model)
        for model in models:
            key = self._key(file, model)
            if not wants(model.name) or key in self._done:
                continue
            materials = self._put_together(key, model.materials)
            if model.has_all_numbers and all(material.is_known for material in materials):
                self._done.add(key)
                self._waiting.pop(key, None)
                yield self._found(file, model, materials)
            elif model.has_all_numbers or key not in self._waiting:
                self._waiting[key] = file

    def the_rest(self) -> Iterator[FoundModel]:
        """After the last file: the models that no file has all of."""
        for file in list(dict.fromkeys(self._waiting.values())):
            waiting = {key for key, first_file in self._waiting.items() if first_file is file}
            for model in self._open(file, lambda name: True):
                key = self._key(file, model)
                if key in waiting:
                    waiting.remove(key)
                    yield self._found(file, model, self._put_together(key, model.materials))

    def _open(self, file: SourceFile, wants: WantsName) -> List[ZoneModelReader]:
        """All models of the file, if one of them is wanted: what they have in common is only found with all."""
        try:
            FastFile.format_of(file.read_head(FastFile.HEAD_BYTES))     # refuses other games' files unread
            opened = FastFile(file.read())
            zone = Zone(opened.zone, opened.format)
        except ConversionError as error:
            self._not_read[str(error)].append(file.path)
            return []
        places = list(zone.models())
        if not any(wants(place.name) for place in places):
            return []
        models = []
        for place in places:
            try:
                models.append(ZoneModelReader(zone, place))
            except ConversionError:
                continue                              # what only looked like a model, or one with unknown parts
        SharedPartFinder.fill_in_all(zone, models)
        return models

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

    @staticmethod
    def _found(file: SourceFile, model: ZoneModelReader, materials: List[Material]) -> FoundModel:
        def read() -> Model:
            whole = model.read()
            whole.materials = materials
            return whole

        return FoundModel(model.name, file, read, model.game, is_one_of_many=True)
