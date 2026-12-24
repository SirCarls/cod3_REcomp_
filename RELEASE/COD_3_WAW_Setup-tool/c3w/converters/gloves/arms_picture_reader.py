"""Reads one picture that arms wear, and stores it the way a camo is, at its full size."""
from __future__ import annotations

import re
from typing import List, Optional

from ..camos.camo_builder import CamoBuilder
from ..camos.camo_file import Camo, CamoMap
from ..camos.camo_origin import CamoOrigin
from ..camos.camo_set import CamoSet
from ..camos.camo_settings_file import CamoSettingsFile
from ..camos.picture_name import PictureName
from ..errors import ConversionError
from ..models.material import Material
from ..pictures.normal_map import NormalMap
from ..pictures.picture_colours import PictureColours
from ..pictures.readers.picture_reader import PictureReader
from ..pictures.shine_map import ShineMap
from ..sources.source_file import SourceFile
from ..sources.source_index import SourceIndex


class ArmsPictureReader:
    """A .gif, a sprite sheet or a settings file beside a colour picture makes it move, as it does for a camo."""

    LONGEST_KEY = 48                  # a picture's name in our files

    def __init__(self, index: SourceIndex) -> None:
        self._index = index
        self._moving_reader = CamoBuilder()
        self._still_reader = PictureReader(normal_maps=True)
        self.notes: List[str] = []                      # what the player should know, a line each

    @classmethod
    def key_of(cls, stem: str) -> str:
        """A picture's name in our files: small letters, digits and "_"."""
        return re.sub(r"[^a-z0-9]+", "_", PictureName(stem).plain).strip("_")[:cls.LONGEST_KEY] or "picture"

    def read(self, file: SourceFile, use: str) -> Optional[Camo]:
        """use: one of Material's. None for a specular map that is all black, which says that nothing shines."""
        if file.ending in PictureReader.NOT_READ:
            raise ConversionError(PictureReader.NOT_READ[file.ending])
        return self._moving(file) if use == Material.COLOUR else self._still(file, use)

    def _moving(self, file: SourceFile) -> Camo:
        """A colour picture, and how it moves if it does."""
        name = PictureName(file.stem)
        picture_set = CamoSet(CamoOrigin(file, file.stem))
        picture_set.files[CamoMap.GLOW if name.kind == CamoMap.GLOW else CamoMap.COLOUR] = file
        picture_set.name_grid = name.grid
        settings = self._index.beside(file, file.stem + CamoSettingsFile.ENDING)
        picture_set.settings_files = [settings] if settings is not None else []
        built = self._moving_reader.build(picture_set)
        self.notes.extend(f"{file.name}: {note}" for note in built.notes)
        self.notes.extend(f"{path}: {why}" for path, why in built.skipped_files)
        if built.camo is None:
            raise ConversionError(built.error)
        return built.camo

    def _still(self, file: SourceFile, use: str) -> Optional[Camo]:
        picture = file.read_frames(self._still_reader).first
        if use == Material.NORMAL:
            picture = NormalMap.as_the_games_keep_it(picture)
        elif PictureColours(picture).is_black:
            return None
        elif not ShineMap.holds_a_colour(picture):
            raise ConversionError("it holds separate numbers for another way of drawing, not a colour")
        return Camo([CamoMap(CamoMap.COLOUR, picture)])
