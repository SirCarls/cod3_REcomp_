"""Groups the pictures found in the player's folder into camos.

Pictures in the same folder whose names differ only in their ending ("_c", "_spec", "_env") are one camo. A folder
that holds just one camo gives the camo its name, which is how camo packs are laid out (one folder a camo)."""
from __future__ import annotations

import hashlib
from typing import Dict, Iterable, List, Optional

from .camo_file import CamoMap
from .camo_origin import CamoOrigin
from .camo_settings_file import CamoSettingsFile
from .picture_name import PictureName
from ..pictures.readers.picture_reader import PictureReader
from ..sources.source_file import SourceFile


class CamoSet:
    """The files of one camo, before any of them is read."""

    def __init__(self, origin: CamoOrigin) -> None:
        self.origin = origin
        self.files: Dict[int, SourceFile] = {}         # map kind -> its picture file
        self.settings_files: List[SourceFile] = []     # the camo's own settings first, then its folder's
        self.name_says_crawl = False
        self.name_grid = None                          # (columns, rows) read from the name, or None
        self.unused: List[str] = []                    # pictures of the camo that the camo pass has no use for
        self.names_a_guns_camo = False                 # see PictureName
        self.game_folder: Optional[str] = None         # the game whose archives it is in; None: in none

    @property
    def identity(self) -> str:
        return self.origin.identity

    @property
    def name(self) -> str:
        """Shown to the player in F2."""
        return self.origin.shown

    @property
    def camo_id(self) -> str:
        """The camo's file name: "camo_" and 12 hex digits made from its identity."""
        digest = hashlib.sha1(self.identity.replace("\\", "/").lower().encode("utf-8", "replace")).hexdigest()
        return "camo_" + digest[:12]


class CamoSetFinder:
    def __init__(self, take_every_picture: bool) -> None:
        # True: the player says the folder holds only camos. False: only pictures whose names say "camo".
        self.take_every_picture = take_every_picture
        self.skipped: Dict[str, str] = {}              # file -> why it is not part of any camo
        self.of_other_things = 0                       # sets left out by _without_other_things

    @staticmethod
    def wants(path: str) -> bool:
        """The files a camo can be made of: pictures, and the settings beside them. (A picture this tool can't read
        is looked at too, so the player is told.)"""
        return (path.endswith(PictureReader.ENDINGS + tuple(PictureReader.NOT_READ))
                or CamoSettingsFile.is_settings_name(path.rsplit("/", 1)[-1]))

    def find(self, files: Iterable[SourceFile]) -> List[CamoSet]:
        sets_by_folder: Dict[str, Dict[str, CamoSet]] = {}
        settings_by_folder: Dict[str, List[SourceFile]] = {}
        for file in files:
            if CamoSettingsFile.is_settings_name(file.name):
                settings_by_folder.setdefault(file.folder, []).append(file)
            elif file.ending in PictureReader.NOT_READ:
                self.skipped[file.path] = PictureReader.NOT_READ[file.ending]
            elif file.ending in PictureReader.ENDINGS or file.known_use is not None:
                self._add_picture(file, sets_by_folder)
        found: List[CamoSet] = []
        for folder in sorted(sets_by_folder):
            sets = self._without_stock_moving_layer(sets_by_folder[folder])
            for base in sorted(sets):
                camo_set = sets[base]
                if not camo_set.files:
                    continue
                # The way of camo packs: a folder of its own for each camo, named after it. (In a game's own folders
                # a lone camo is only the one picture of many whose name says "camo".)
                if len(sets) == 1 and self.take_every_picture and CamoOrigin.can_name_a_camo(folder):
                    camo_set.origin = CamoOrigin(camo_set.files[min(camo_set.files)])
                self._attach_settings(camo_set, base, settings_by_folder.get(folder, []))
                found.append(camo_set)
        return found if self.take_every_picture else self._without_other_things(found)

    def _without_other_things(self, found: List[CamoSet]) -> List[CamoSet]:
        """In a game's archives many things have "camo" in their names: uniforms, vehicles, menus. Where the game has
        pictures that are named as its guns' camos, only those are taken."""
        with_named_ones = {camo_set.game_folder for camo_set in found if camo_set.names_a_guns_camo}
        kept = [camo_set for camo_set in found if camo_set.names_a_guns_camo or camo_set.game_folder is None
                or camo_set.game_folder not in with_named_ones]
        self.of_other_things = len(found) - len(kept)
        return kept

    def _add_picture(self, file: SourceFile, sets_by_folder: Dict[str, Dict[str, CamoSet]]) -> None:
        picture_name = PictureName(file.stem)
        # A mod's .xpak holds all of the mod's pictures, so there the name has to say "camo" whatever was picked.
        takes_any_name = self.take_every_picture and file.known_use is None
        if not takes_any_name and not picture_name.says_camo:
            return
        kind = CamoMap.COLOUR if file.known_use == SourceFile.COLOUR else picture_name.kind
        # a source that knows the camo's identity has one picture a camo, so its whole name tells them apart
        base = file.stem if file.known_identity else picture_name.base
        sets = sets_by_folder.setdefault(file.folder, {})
        if base not in sets:
            sets[base] = CamoSet(CamoOrigin(file, base))
        camo_set = sets[base]
        camo_set.names_a_guns_camo = picture_name.names_a_guns_camo
        camo_set.game_folder = file.game_folder if file.archive is not None else None
        if kind is None:
            camo_set.unused.append(file.name)
            return
        current = camo_set.files.get(kind)
        if current is None or self._rank(file) < self._rank(current):
            camo_set.files[kind] = file
        if kind == CamoMap.COLOUR:
            camo_set.name_says_crawl = camo_set.name_says_crawl or picture_name.says_crawl
            camo_set.name_grid = camo_set.name_grid or picture_name.grid

    def _rank(self, file: SourceFile) -> int:
        """When two files of one name differ only in their ending, the lower rank is the one to use."""
        order = PictureReader.ENDINGS
        return order.index(file.ending) if file.ending in order else len(order)

    @staticmethod
    def _without_stock_moving_layer(sets: Dict[str, CamoSet]) -> Dict[str, CamoSet]:
        """A folder of a Black Ops camo pack can hold a still camo and the moving Pack-a-Punch layer
        ("packapunch_mov_*") side by side. The first importer (2026-11-22) took such a folder as the still camo only;
        this keeps that, so camos imported before keep their files and names. On its own in a folder, the moving
        layer is a moving camo."""
        still = [base for base, camo_set in sets.items() if camo_set.files and not camo_set.name_says_crawl]
        if not still:
            return sets
        return {base: camo_set for base, camo_set in sets.items()
                if not (camo_set.name_says_crawl and base.startswith("packapunch_mov"))}

    @staticmethod
    def _attach_settings(camo_set: CamoSet, base: str, settings_files: List[SourceFile]) -> None:
        own = [f for f in settings_files if f.name.lower() == base + CamoSettingsFile.ENDING]
        shared = [f for f in settings_files if f.name.lower() == CamoSettingsFile.FOLDER_FILE_NAME]
        camo_set.settings_files = own + shared
