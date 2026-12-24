"""Finds and reads the pictures a pair of arms wears."""
from __future__ import annotations

import posixpath
import re
from typing import Dict, List, Optional, Union

from .arms import Arms, ArmsSurface
from ..camos.camo_builder import CamoBuilder
from ..camos.camo_file import Camo, CamoMap
from ..camos.camo_origin import CamoOrigin
from ..camos.camo_set import CamoSet
from ..camos.camo_settings_file import CamoSettingsFile
from ..camos.picture_name import PictureName
from ..errors import ConversionError
from ..models.found_model import FoundModel
from ..models.material import Material
from ..pictures.normal_map import NormalMap
from ..pictures.picture_colours import PictureColours
from ..pictures.readers.picture_reader import PictureReader
from ..pictures.shine_map import ShineMap
from ..sources.source_file import SourceFile
from ..sources.source_index import SourceIndex


class GlovePictures:
    """The pictures of one pair of arms, each stored the way a camo is, at its full size. A .gif, a sprite sheet or a
    settings file beside a colour picture makes it move, as it does for a camo.

    Without its colour picture a surface is drawn in one plain colour, without its normal map as if it were smooth and
    without its specular map as if it never shone. Netting, hair and glass are flat sheets that get their shape from
    their colour picture; without it they would be plain sheets around the arm, so those are left out."""

    LONGEST_KEY = 48                  # a picture's name in our files
    ENGINES_OWN = "$"                 # "$identitynormalmap": a plain picture that is in the game's program, in no file
    # Endings a model file puts behind a picture's name; anything else after a "." is part of the name.
    PICTURE_ENDINGS = PictureReader.ENDINGS + tuple(PictureReader.NOT_READ)
    WITHOUT_IT = {Material.COLOUR: "drawn in one plain colour", Material.NORMAL: "drawn without its bumps",
                  Material.SPECULAR: "drawn without its shine"}

    def __init__(self, index: SourceIndex, found: FoundModel) -> None:
        self._index = index
        self._found = found
        self._moving_reader = CamoBuilder(may_be_black=True)
        self._still_reader = PictureReader(normal_maps=True)
        self._key_of: Dict[tuple, str] = {}             # (use, the model's name for a picture) -> its name in our files
        self.pictures: Dict[str, Camo] = {}             # name in our files -> the picture
        # Where each picture is from; its name for one that can't be used. Arms of one shape are told apart by these.
        self.origins: List[Union[SourceFile, str]] = []
        self.notes: List[str] = []                      # what the player should know, a line each

    @staticmethod
    def wants(path: str) -> bool:
        """The files a picture can be in, by their path in small letters."""
        return (path.endswith(GlovePictures.PICTURE_ENDINGS)
                or CamoSettingsFile.is_settings_name(posixpath.basename(path)))

    def dress(self, arms: Arms) -> None:
        """Reads the arms' pictures and gives each surface their names in our files."""
        dressed = [self._dressed(surface) for surface in arms.surfaces]
        arms.surfaces = [surface for surface in dressed if self._can_be_drawn(surface)]
        if not arms.surfaces:
            raise ConversionError("none of its pictures can be used, and without them nothing of it can be drawn")

    def _dressed(self, surface: ArmsSurface) -> ArmsSurface:
        of = surface.material
        keys = {use: self._key_for(use, of) for use in self.WITHOUT_IT}
        material = Material(of.name, {use: key for use, key in keys.items() if key}, of.look, of.both_sides)
        return ArmsSurface(material, surface.corners, surface.triangles)

    @staticmethod
    def _can_be_drawn(surface: ArmsSurface) -> bool:
        return surface.material.look == Material.SOLID or bool(surface.material.colour_picture)

    def _key_for(self, use: str, material: Material) -> str:
        """The name in our files of one of the material's pictures; "" if it has none that can be used."""
        wanted = material.pictures.get(use, "")
        if not wanted or wanted.startswith(self.ENGINES_OWN):
            if use == Material.COLOUR:
                self._go_without(use, material, f"its material {material.name} names no picture" if material.name
                                 else "one of its materials was not found")
            return ""
        if (use, wanted) not in self._key_of:
            self._key_of[use, wanted] = self._read(use, wanted, material)
        return self._key_of[use, wanted]

    def _read(self, use: str, wanted: str, material: Material) -> str:
        """Reads one picture. Returns its name in our files, or "" and leaves a note."""
        file = self._file_for(wanted)
        self.origins.append(file or wanted)
        if file is None:
            return self._go_without(use, material, f"its picture {wanted} isn't in the folder")
        if file.ending in PictureReader.NOT_READ:
            return self._go_without(use, material, f"its picture {file.path} is {PictureReader.NOT_READ[file.ending]}")
        try:
            picture = self._moving(file) if use == Material.COLOUR else self._still(file, use)
        except ConversionError as error:
            return self._go_without(use, material, f"its picture {file.path} can't be used ({error})")
        if picture is None:
            return ""
        key = self._new_key(file.stem)
        self.pictures[key] = picture
        return key

    def _go_without(self, use: str, material: Material, why: str) -> str:
        is_left_out = use == Material.COLOUR and material.look != Material.SOLID
        self.notes.append(f"{why}: {'left out, as ' + material.look if is_left_out else self.WITHOUT_IT[use]}")
        return ""

    def _moving(self, file: SourceFile) -> Camo:
        """A colour picture, and how it moves if it does."""
        name = PictureName(file.stem)
        picture_set = CamoSet(CamoOrigin(file, file.stem))
        picture_set.files[CamoMap.COLOUR] = file
        picture_set.name_says_crawl, picture_set.name_grid = name.says_crawl, name.grid
        settings = self._index.beside(file, file.stem + CamoSettingsFile.ENDING)
        picture_set.settings_files = [settings] if settings is not None else []
        built = self._moving_reader.build(picture_set)
        self.notes.extend(f"{file.name}: {note}" for note in built.notes)
        self.notes.extend(f"{path}: {why}" for path, why in built.skipped_files)
        if built.camo is None:
            raise ConversionError(built.error)
        return built.camo

    def _still(self, file: SourceFile, use: str) -> Optional[Camo]:
        """A normal or specular map; None for a specular map that is all black, which says that nothing shines."""
        picture = file.read_frames(self._still_reader).first
        if use == Material.NORMAL:
            picture = NormalMap.as_the_games_keep_it(picture)
        elif PictureColours(picture).is_black:
            return None
        elif not ShineMap.holds_a_colour(picture):
            raise ConversionError("it holds separate numbers for another way of drawing, not a colour")
        return Camo([CamoMap(CamoMap.COLOUR, picture)])

    def _file_for(self, wanted: str) -> Optional[SourceFile]:
        """Where the model says the picture is: a path beside the model (exporters), or a name in one of the game's
        own folders (the games themselves). Else the file of that name nearest to the model."""
        file = self._index.beside(self._found.file, wanted)
        if file is not None:
            return file
        folder, name = posixpath.split(wanted.replace("\\", "/"))
        stem = posixpath.splitext(name)[0] if posixpath.splitext(name)[1].lower() in self.PICTURE_ENDINGS else name
        of_game = self._index.of_game(self._found.file, posixpath.basename(folder).lower(), stem)
        of_game = [file for file in of_game if self.wants(file.path.lower())]
        if of_game:
            return min(of_game, key=self._ending_rank)               # of equals the first: the one the game would use
        named = self._index.named(stem) or self._index.named(PictureName(stem).plain)
        named = [file for file in named if self.wants(file.path.lower())]
        return min(named, key=self._how_far, default=None)

    def _how_far(self, file: SourceFile) -> tuple:
        """Sorts pictures of one name: the ones that share more of their path with the model come first, then the
        endings this tool prefers."""
        together = len(posixpath.commonprefix([file.path.split("/"), self._found.file.path.split("/")]))
        return file.picked != self._found.file.picked, -together, self._ending_rank(file), file.path

    @staticmethod
    def _ending_rank(file: SourceFile) -> int:
        endings = PictureReader.ENDINGS
        return endings.index(file.ending) if file.ending in endings else len(endings)

    def _new_key(self, stem: str) -> str:
        """A name for our files: small letters, digits and "_", and no two pictures of a model with the same one."""
        key = re.sub(r"[^a-z0-9]+", "_", PictureName(stem).plain).strip("_")[:self.LONGEST_KEY] or "picture"
        free, number = key, 2
        while free in self.pictures:
            free, number = f"{key}_{number}", number + 1
        return free
