"""Finds the models in the player's files. Whatever wants models (the gloves now, a converter for other models later)
starts here, so a new kind of model file only has to be added in one place."""
from __future__ import annotations

import re
from typing import Callable, Dict, Iterator, List, Optional, Tuple

from ..sources.source_file import SourceFile
from ..sources.source_index import SourceIndex
from .fast_files.fast_file_models import FastFileModels
from .first_games.game_models import GameModels
from .found_model import FoundModel
from .readers.model_reader import ModelReader


class ModelFinder:
    # Exporters write a model once for every distance it is seen from: "hands_lod0", "hands_lod1", ... The lowest
    # number is the one seen up close.
    DETAIL_LEVEL = re.compile(r"^(.*?)[_-]?lod_?(\d+)$", re.IGNORECASE)

    def __init__(self, wants_exported: Optional[Callable[[str], bool]] = None,
                 wants_of_game: Optional[Callable[[str], bool]] = None) -> None:
        """Which models are wanted, by their names: of the exported ones, and of those in a game's own files. None:
        all of them. A model that the player picked itself is always wanted."""
        self._wants_exported = wants_exported or self._everything
        self._wants_of_game = wants_of_game or self._everything
        self._reader = ModelReader()
        self.refused: List[Tuple[str, str]] = []      # (what, why): files with models that could not be opened

    @staticmethod
    def _everything(_name: str) -> bool:
        return True

    @staticmethod
    def wants(path: str) -> bool:
        """The files a model can be in, by their path in small letters."""
        return path.endswith(ModelReader.ENDINGS) or GameModels.wants(path) or FastFileModels.wants(path)

    def find(self, index: SourceIndex, progress: Optional[Callable[[int, int], None]] = None) -> Iterator[FoundModel]:
        """Every wanted model: the exported ones, those in the first games' archives, those in fast files.

        Take the next one only when done with the last: a fast file takes up memory as long as a model of it is kept.
        progress: is told how many of the files are done, and how many there are; first before any is read."""
        single = [(model, self._wants_exported) for model in self._exported_models(index)]
        single += [(model, self._wants_of_game) for model in GameModels(index).find(self._is_exported)]
        fast_files = FastFileModels(index)

        def tell(done: int) -> None:
            if progress:
                progress(done, len(single) + len(fast_files.files))

        tell(0)
        for done, (model, wants) in enumerate(single, 1):
            if model.is_picked_itself or wants(model.name):
                yield model
            tell(done)
        for done, file in enumerate(fast_files.files, len(single) + 1):
            yield from fast_files.in_file(file, self._wants_of_game)
            tell(done)
        yield from fast_files.the_rest()
        self.refused = fast_files.refused

    @staticmethod
    def _is_exported(file: SourceFile) -> bool:
        return file.ending in ModelReader.ENDINGS or file.ending in ModelReader.NOT_READ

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
        return [FoundModel(name, file, self._exported(name, file)) for _rank, name, file in best.values()]

    def _exported(self, name: str, file: SourceFile):
        return lambda: self._reader.read(file.read(), name)
