"""Finds and reads the pictures a pair of arms wears."""
from __future__ import annotations

import posixpath
from typing import Dict, List, Optional, Tuple, Union

from .arms import Arms, ArmsSurface
from .arms_picture_reader import ArmsPictureReader
from ..camos.camo_file import Camo
from ..camos.camo_settings_file import CamoSettingsFile
from ..camos.picture_name import PictureName
from ..errors import ConversionError
from ..models.found_model import FoundModel
from ..models.material import Material
from ..pictures.readers.picture_reader import PictureReader
from ..sources.source_file import SourceFile
from ..sources.source_index import SourceIndex


class GlovePictures:
    """The pictures of one pair of arms, each stored the way a camo is (see ArmsPictureReader).

    Without its colour picture a surface is drawn in one plain colour, without its normal map as if it were smooth and
    without its specular map as if it never shone. Netting, hair and glass are flat sheets that get their shape from
    their colour picture; without it they would be plain sheets around the arm, so those are left out."""

    ENGINES_OWN = "$"                 # "$identitynormalmap": a plain picture that is in the game's program, in no file
    # Endings a model file puts behind a picture's name; anything else after a "." is part of the name.
    PICTURE_ENDINGS = PictureReader.ENDINGS + tuple(PictureReader.NOT_READ)
    WITHOUT_IT = {Material.COLOUR: "drawn in one plain colour", Material.NORMAL: "drawn without its bumps",
                  Material.SPECULAR: "drawn without its shine"}

    def __init__(self, index: SourceIndex, found: FoundModel) -> None:
        self._index = index
        self._found = found
        self._reader = ArmsPictureReader(index)
        self._key_of: Dict[tuple, str] = {}             # (use, the model's name for a picture) -> its name in our files
        self.pictures: Dict[str, Camo] = {}             # name in our files -> the picture
        # Where each picture is from; its name for one that can't be used. Arms of one shape are told apart by these.
        self.origins: List[Union[SourceFile, str]] = []
        self.notes = self._reader.notes                 # what the player should know, a line each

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

    def files_worn(self, arms: Arms) -> List[Tuple[str, int, SourceFile]]:
        """(use, triangles that wear it, file) of every picture that dress() would look for and that is there.
        Nothing is read."""
        worn = []
        for surface in arms.surfaces:
            for use in self.WITHOUT_IT:
                wanted = surface.material.pictures.get(use, "")
                file = None if self._names_no_file(wanted) else self._file_for(wanted)
                if file is not None:
                    worn.append((use, len(surface.triangles), file))
        return worn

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
        if self._names_no_file(wanted):
            if use == Material.COLOUR:
                self._go_without(use, material, f"its material {material.name} names no picture" if material.name
                                 else "one of its materials was not found")
            return ""
        if (use, wanted) not in self._key_of:
            self._key_of[use, wanted] = self._read(use, wanted, material)
        return self._key_of[use, wanted]

    def _names_no_file(self, wanted: str) -> bool:
        """Nothing at all, one of the engine's own, or only an ending: a ripper writes "../images/.dds" for a row of a
        material that has no picture."""
        name = posixpath.basename(wanted.replace("\\", "/"))
        return not name or name.startswith(self.ENGINES_OWN) or name.lower() in self.PICTURE_ENDINGS

    def _read(self, use: str, wanted: str, material: Material) -> str:
        """Reads one picture. Returns its name in our files, or "" and leaves a note."""
        file = self._file_for(wanted)
        self.origins.append(file or wanted)
        if file is None:
            return self._go_without(use, material, f"its picture {wanted} isn't in the folder")
        if file.ending in PictureReader.NOT_READ:
            return self._go_without(use, material, f"its picture {file.path} is {PictureReader.NOT_READ[file.ending]}")
        try:
            picture = self._reader.read(file, use)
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

    def _file_for(self, wanted: str) -> Optional[SourceFile]:
        """Where the model says the picture is: a path beside the model (exporters), or a name in one of the game's
        own folders (the games themselves). Else the file of that name nearest to the model."""
        file = self._index.beside(self._found.file, wanted)
        if file is not None:
            return file
        folder, name = posixpath.split(wanted.replace("\\", "/"))
        stem = posixpath.splitext(name)[0] if posixpath.splitext(name)[1].lower() in self.PICTURE_ENDINGS else name
        of_game = self._index.of_game(self._found.file, posixpath.basename(folder).lower(), stem)
        of_game = [file for file in of_game if self._is_picture(file)]
        if of_game:
            first = of_game[0]                    # the nearest game's, and of its files the one that it would use
            in_the_same = [file for file in of_game
                           if (file.picked, file.game_folder) == (first.picked, first.game_folder)]
            return min(in_the_same, key=self._ending_rank)
        named = self._index.named(stem) or self._index.named(PictureName(stem).plain)
        named = [file for file in named if self._is_picture(file)]
        return min(named, key=self._how_far, default=None)

    @classmethod
    def _is_picture(cls, file: SourceFile) -> bool:
        return file.is_picture or cls.wants(file.path.lower())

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
        """The picture's name in our files. No two pictures of a model get the same one."""
        key = ArmsPictureReader.key_of(stem)
        free, number = key, 2
        while free in self.pictures:
            free, number = f"{key}_{number}", number + 1
        return free
