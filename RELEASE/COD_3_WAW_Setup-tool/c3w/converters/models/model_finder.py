"""Finds the models in the player's files. Whatever wants models (the gloves now, a converter for other models later)
starts here, so a new kind of model file only has to be added in one place."""
from __future__ import annotations

import re
from typing import Callable, Dict, Iterable, Iterator, List, Optional, Tuple

from ..errors import ConversionError, Fault
from ..sources.source_file import SourceFile
from ..sources.source_index import SourceIndex
from .fast_files.fast_file_models import FastFileModels
from .first_games.game_models import GameModels
from .found_model import FoundModel
from .material import Material
from .model import Model
from .readers.material_file import MaterialFile
from .readers.model_reader import ModelReader


class ModelFinder:
    """Finds the models of every kind in the player's files."""
    # Exporters write a model once for every distance it is seen from: "hands_lod0", "hands_lod1", ... The lowest
    # number is the one seen up close.
    DETAIL_LEVEL = re.compile(r"^(.*?)[_-]?lod_?(\d+)$", re.IGNORECASE)

    def __init__(self, wants_exported: Optional[Callable[[str], bool]] = None,
                 wants_of_game: Optional[Callable[[str], bool]] = None,
                 wants_bones: Optional[Callable[[Iterable[str]], bool]] = None) -> None:
        """Which models are wanted, by their names: of the exported ones, and of those in a game's own files. None:
        all of them. A model that the player picked itself is always wanted.
        wants_bones: whether a model that isn't wanted by its name is wanted for the names of its bones. That is only
        asked where the files are no known game's own: a game's names can be relied on, and it has thousands."""
        self._wants_exported = wants_exported or self._everything
        self._wants_of_game = wants_of_game or self._everything
        self._wants_bones = wants_bones
        self._reader = ModelReader()
        self.zone_pictures: Optional[dict] = None
        self.refused: List[Tuple[str, str]] = []      # (what, why): files with models that could not be opened
        self.notes: List[str] = []                    # what the player should know about the files, a line each

    @staticmethod
    def _everything(_name: str) -> bool:
        return True

    @staticmethod
    def wants(path: str) -> bool:
        """The files a model can be in, by their path in small letters."""
        return (path.endswith(ModelReader.ENDINGS) or MaterialFile.wants(path) or GameModels.wants(path)
                or FastFileModels.wants(path))

    def find(self, index: SourceIndex, progress: Optional[Callable[[int, int], None]] = None) -> Iterator[FoundModel]:
        """Every wanted model: the exported ones, those in the first games' archives, those in fast files.

        Take the next one only when done with the last: a fast file takes up memory as long as a model of it is kept.
        progress: is told how many of the files are done, and how many there are; first before any is read."""
        single = [(model, self._wants_exported) for model in self._exported_models(index)]
        single += [(model, self._wants_of_game) for model in
                   Fault.guard(GameModels(index).find(self._is_exported),
                               lambda why: self.notes.append(f"the older games' own models were not all read: {why}"))]
        fast_files = FastFileModels(index, zone_pictures=self.zone_pictures)

        def tell(done: int) -> None:
            if progress:
                progress(done, len(single) + len(fast_files.files))

        tell(0)
        for done, (model, wants) in enumerate(single, 1):
            if model.is_picked_itself or wants(model.name) or self._is_wanted_for_its_bones(model):
                yield model
            tell(done)
        for done, file in enumerate(fast_files.files, len(single) + 1):
            yield from Fault.guard(fast_files.in_file(file, self._wants_of_game, self._bones_asked_of(file)),
                                   lambda why, file=file: fast_files.refused.append((file.path, why)))
            tell(done)
        yield from fast_files.the_rest()
        self.refused, self.notes = fast_files.refused, self.notes + fast_files.notes

    def _bones_asked_of(self, file: SourceFile) -> Optional[Callable[[Iterable[str]], bool]]:
        return None if file.pack_title or file.place else self._wants_bones

    def _is_wanted_for_its_bones(self, model: FoundModel) -> bool:
        wants_bones = self._bones_asked_of(model.file)
        if wants_bones is None:
            return False
        try:
            model.is_known_by_its_bones = wants_bones(bone.name for bone in model.read().skeleton.bones)
        except (ConversionError, OSError):
            return False                             # it isn't named like one either, so it is no loss
        return model.is_known_by_its_bones

    @staticmethod
    def _is_exported(file: SourceFile) -> bool:
        """Or belongs to one that is: a game's own model files lie in folders of the same names, but have no ending."""
        return (file.ending in ModelReader.ENDINGS or file.ending in ModelReader.NOT_READ
                or file.ending in ModelReader.BESIDE_A_MODEL)

    def _exported_models(self, index: SourceIndex) -> List[FoundModel]:
        """Each once: in its finest detail, and in the first of ModelReader.ENDINGS it is there in."""
        best: Dict[tuple, tuple] = {}
        for file in index.files:
            if file.ending not in ModelReader.ENDINGS:
                continue
            match = self.DETAIL_LEVEL.match(file.stem)
            name, level = (match.group(1), int(match.group(2))) if match and match.group(1) else (file.stem, 0)
            key, rank = (file.picked, file.folder, name.lower()), (level, ModelReader.ENDINGS.index(file.ending))
            if key not in best or rank < best[key][0]:
                best[key] = (rank, name, file)
        return [FoundModel(name, file, self._exported(name, file, index)) for _rank, name, file in best.values()]

    def _exported(self, name: str, file: SourceFile, index: SourceIndex) -> Callable[[], Model]:
        def read() -> Model:
            model = self._reader.read(file.read(), name)
            model.materials = [self._with_its_own_file(material, file, index) for material in model.materials]
            return model

        return read

    @staticmethod
    def _with_its_own_file(material: Material, model_file: SourceFile, index: SourceIndex) -> Material:
        """What the exporter wrote of the material itself says more than the model's file does."""
        file = index.beside(model_file, MaterialFile.path_from_model(material.name)) if material.name else None
        if file is None:
            return material
        try:
            described = MaterialFile.read(file.read(), material.name)
        except (ConversionError, OSError):
            return material                          # what the model's file says will do
        described.pictures.update(material.pictures)
        return described
