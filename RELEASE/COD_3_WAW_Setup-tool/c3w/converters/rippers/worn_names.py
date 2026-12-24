"""What the models that a ripper wrote wear: the next things to ask it for."""
from __future__ import annotations

import posixpath
from pathlib import Path
from typing import Iterator, Set

from ..errors import ConversionError
from ..models.material import Material
from ..models.readers.material_file import MaterialFile
from ..models.readers.model_reader import ModelReader
from ..pictures.readers.picture_reader import PictureReader


class WornNames:
    """A model comes with the names of its materials, and a material with the names of its pictures. What can't be read
    is passed over here: the search looks at each file again and says so."""

    def __init__(self, written: Path) -> None:
        """written: the folder with a folder for each level, as the ripper left it."""
        self._written = written

    def materials(self) -> Set[str]:
        return {material.name for material in self._of_models() if material.name}

    def pictures(self) -> Set[str]:
        materials = [*self._of_models(), *self._of_material_files()]
        return {self._name(picture) for material in materials for picture in material.pictures.values()}

    def _of_models(self) -> Iterator[Material]:
        for path in self._files():
            if path.name.lower().endswith(ModelReader.ENDINGS):
                try:
                    yield from ModelReader().read(path.read_bytes(), path.stem).materials
                except (ConversionError, OSError):
                    continue

    def _of_material_files(self) -> Iterator[Material]:
        for path in self._files():
            if MaterialFile.wants(path.relative_to(self._written).as_posix().lower()):
                try:
                    yield MaterialFile.read(path.read_bytes(), path.stem)
                except (ConversionError, OSError):
                    continue

    def _files(self) -> Iterator[Path]:
        return (path for path in sorted(self._written.rglob("*")) if path.is_file())

    @staticmethod
    def _name(picture: str) -> str:
        """The game's name of a picture. A model's file says where the exporter put it: "../images/skin_c.dds"."""
        name = posixpath.basename(picture.replace("\\", "/"))
        stem, ending = posixpath.splitext(name)
        return stem if ending.lower() in PictureReader.ENDINGS else name
