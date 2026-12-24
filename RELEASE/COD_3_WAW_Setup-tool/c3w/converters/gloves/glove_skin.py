"""New pictures for arms the game has already.

Camo packs have such skins: a folder with pictures that are named like those of a game's arms
("viewarm_rus_prisoner_c"), to be put in their place. Here nothing is replaced. A skin becomes one more pair of arms,
with the shape of the arms it is made for, so both can be chosen."""
from __future__ import annotations

import hashlib
import re
from collections import Counter
from pathlib import Path
from typing import Dict, List, NamedTuple, Optional, Set

from ..camos.camo_file import Camo, CamoFile, CamoMap
from ..camos.camo_origin import CamoOrigin
from ..camos.picture_name import PictureName
from ..errors import ConversionError
from ..models.material import Material
from ..pictures.readers.picture_reader import PictureReader
from ..sources.source_file import SourceFile
from .arms import Arms, ArmsSurface
from .arms_library import ArmsLibrary
from .arms_name import ArmsName
from .arms_picture_reader import ArmsPictureReader


class DressedArms(NamedTuple):
    """The game's arms with a skin's pictures on them, ready to be stored."""
    arms: Arms
    pictures: Dict[str, Camo]            # by their names in our files


class GloveSkin:
    """New pictures for arms that the game has already, found in a camo pack."""
    ID_STARTS = "skin_"

    def __init__(self, arms_id: str, files: Dict[str, SourceFile]) -> None:
        """arms_id: the arms it is made for. files: by the names of the pictures they take the place of."""
        self.arms_id = arms_id
        self.files = files
        whose = ArmsName(re.sub(r"_[0-9a-f]{8}$", "", arms_id)).shown
        origin = CamoOrigin(files[min(files)], whose)
        self.name = origin.shown
        number = hashlib.sha1(f"{origin.identity}|{arms_id}".encode("utf-8", "surrogateescape")).hexdigest()[:12]
        self.id = f"{self.ID_STARTS}{whose.replace(' ', '_')[:40]}_{number}"

    @property
    def picked(self) -> Path:
        """The player's folder or file that it is from."""
        return next(iter(self.files.values())).picked

    @classmethod
    def is_one(cls, arms_id: str) -> bool:
        return arms_id.startswith(cls.ID_STARTS)

    def dressed(self, library: ArmsLibrary, reader: ArmsPictureReader) -> Optional[DressedArms]:
        """The arms with the skin's pictures, and with their own where the skin has none. None when the skin's are the
        arms' own. A picture that can't be used is left out with a note, but a skin needs its colours."""
        arms = library.read(self.arms_id)
        use_of = {name: use for surface in arms.surfaces for use, name in surface.material.pictures.items() if name}
        pictures: Dict[str, Optional[Camo]] = {name: library.read_picture(self.arms_id, name) for name in use_of}
        has_new_ones = False
        for name, file in self.files.items():
            if name not in use_of:                    # a picture that was left in their folder and that they don't wear
                continue
            try:
                picture = reader.read(file, use_of[name])
            except ConversionError as error:
                if use_of[name] == Material.COLOUR:
                    raise ConversionError(f"its picture {file.name} can't be used ({error})")
                reader.notes.append(f"{file.name} can't be used ({error}): the arms keep their own")
                continue
            has_new_ones = has_new_ones or not self._are_the_same(picture, pictures[name])
            pictures[name] = picture
        if not has_new_ones:
            return None
        kept = {name: picture for name, picture in pictures.items() if picture is not None}
        arms.surfaces = [self._wearing_only(kept, surface) for surface in arms.surfaces]
        return DressedArms(arms, kept)

    @staticmethod
    def _are_the_same(one: Optional[Camo], other: Optional[Camo]) -> bool:
        if one is None or other is None:
            return one is other
        return CamoFile.would_be_the_same(one, other)

    @staticmethod
    def _wearing_only(kept: Dict[str, Camo], surface: ArmsSurface) -> ArmsSurface:
        of = surface.material
        worn = {use: name for use, name in of.pictures.items() if name in kept}
        return ArmsSurface(Material(of.name, worn, of.look, of.both_sides), surface.corners, surface.triangles)


class GloveSkinFinder:
    """Finds which pictures of a pack are a skin, and for which of the game's arms."""

    def __init__(self, library: ArmsLibrary, not_yet_in: Optional[Dict[str, Set[str]]] = None) -> None:
        """not_yet_in: the picture names of arms that aren't in the game but will be, by their ids (for a look)."""
        self._worn_by = {arms_id: library.picture_names(arms_id) for arms_id in library.ids()
                         if not GloveSkin.is_one(arms_id)}
        self._worn_by.update(not_yet_in or {})
        self.without_arms: "Counter[Path]" = Counter()    # picked folder -> its skins for arms the game doesn't have

    def find(self, files: List[SourceFile]) -> List[GloveSkin]:
        """files: pictures (of PictureReader.ENDINGS) that belong to no model and to no game. A game's arms wear its
        own, and other games use the same names for theirs. The skins come in the order of the files, which is the
        quickest to read them in."""
        folders: Dict[tuple, Dict[str, SourceFile]] = {}
        for file in files:
            folder, name = folders.setdefault((file.picked, file.folder), {}), ArmsPictureReader.key_of(file.stem)
            if name not in folder or self._rank(file) < self._rank(folder[name]):
                folder[name] = file
        return [skin for folder in folders.values() for skin in self._skins_of(folder)]

    def _skins_of(self, folder: Dict[str, SourceFile]) -> List[GloveSkin]:
        colours = {name: PictureName(file.stem) for name, file in folder.items()
                   if PictureName(file.stem).kind == CamoMap.COLOUR}
        made_for = {self._arms_for(name) for name in colours} - {None}
        if not made_for:
            if any(name.is_worn_by_arms for name in colours.values()):
                self.without_arms[next(iter(folder.values())).picked] += 1
        return [GloveSkin(arms_id, {name: file for name, file in folder.items() if name in self._worn_by[arms_id]})
                for arms_id in sorted(made_for)]

    def _arms_for(self, picture: str) -> Optional[str]:
        """A game can have several arms that wear a picture. A skin is for the ones that are named like it."""
        words = set(picture.split("_"))
        return min((arms_id for arms_id, pictures in self._worn_by.items() if picture in pictures),
                   key=lambda arms_id: (-len(words.intersection(arms_id.split("_"))), len(arms_id), arms_id),
                   default=None)

    @staticmethod
    def _rank(file: SourceFile) -> int:
        """When two files of one name differ only in their ending, the lower rank is the one to use."""
        return PictureReader.ENDINGS.index(file.ending)
