"""Groups the pictures found in the player's folder into camos.

Pictures in the same folder whose names differ only in their ending ("_c", "_spec", "_scroll") are one camo. Camo packs
give each camo a folder of its own, and there the folder's name is the camo's."""
from __future__ import annotations

import hashlib
import posixpath
from collections import Counter
from pathlib import Path
from typing import Dict, Iterable, Iterator, List, Optional, Set

from .camo_file import CamoMap
from .camo_list import CamoList
from .camo_origin import CamoOrigin
from .camo_settings_file import CamoSettingsFile
from .picture_name import PictureName
from ..errors import ConversionError
from ..pictures.readers.picture_reader import PictureReader
from ..sources.source_file import SourceFile


class CamoSet:
    """The files of one camo, before any of them is read."""

    def __init__(self, origin: CamoOrigin) -> None:
        self.origin = origin
        self.files: Dict[int, SourceFile] = {}         # what a picture's name says it is (map kind) -> its file
        self.settings_files: List[SourceFile] = []     # the camo's own settings first, then its folder's
        self.name_grid = None                          # (columns, rows) read from the name, or None
        self.unused: List[str] = []                    # pictures of the camo that the game has no use for
        self.names_a_guns_camo = False                 # see PictureName
        self.is_named_by_a_game = False                # and not by a person, who calls it whatever they like
        self.names_a_surface = False                   # see PictureName
        self.is_listed: Optional[bool] = None          # in its game's own list of camos; None: there is no such list
        self.folder = ""                               # where its pictures are, from the picked folder on
        self.place = ""                                # the folder its game's names are looked for in
        self.doubt = ""                                # why it may be no gun's camo; "" when it is one

    @property
    def identity(self) -> str:
        return self.origin.identity

    @property
    def name(self) -> str:
        """Shown to the player in F2."""
        return self.origin.shown

    @property
    def picked(self) -> Optional[Path]:
        """The player's folder or file that it is from."""
        return next((file.picked for file in self.files.values()), None)

    @property
    def camo_id(self) -> str:
        """The camo's file name: "camo_" and 12 hex digits made from its identity."""
        digest = hashlib.sha1(self.identity.replace("\\", "/").lower().encode("utf-8", "replace")).hexdigest()
        return "camo_" + digest[:12]

    @property
    def is_a_lone_glow(self) -> bool:
        """True without a colour map for the glow to lie behind: then the glow is the camo's pattern, and slides."""
        return CamoMap.GLOW in self.files and CamoMap.COLOUR not in self.files

    @property
    def maps(self) -> Dict[int, SourceFile]:
        """What each of its files is used as."""
        if not self.is_a_lone_glow:
            return self.files
        return {CamoMap.COLOUR if kind == CamoMap.GLOW else kind: file for kind, file in self.files.items()}

    @property
    def size(self) -> int:
        """Of its picture files."""
        return sum(max(0, file.size) for file in self.files.values())

    def expect(self) -> None:
        """Tells that its files will be read next (see SourceFile.expect)."""
        for file in [*self.files.values(), *self.settings_files]:
            file.expect()


class CamoSetFinder:
    """Sorts files into camos, and says why a picture is part of none or may be no gun's."""

    def __init__(self, take_every_picture: bool) -> None:
        # True: the player says the folder holds only camos. False: only pictures whose names say "camo".
        self.take_every_picture = take_every_picture
        self.skipped: Dict[str, str] = {}              # file -> why it is not part of any camo
        self._lists: Dict[str, CamoList] = {}          # a ripper's folder -> the lists that the game has of its camos

    @staticmethod
    def wants(path: str) -> bool:
        """The files a camo can be made of: pictures, the settings beside them, and a game's lists of them. (A
        picture this tool can't read is looked at too, so the player is told.)"""
        return (path.endswith(PictureReader.ENDINGS + tuple(PictureReader.NOT_READ)) or CamoList.wants(path)
                or CamoSettingsFile.is_settings_name(path.rsplit("/", 1)[-1]))

    @staticmethod
    def names_say_which(files: Iterable[SourceFile]) -> bool:
        """Whether some of the pictures are named as the games name their guns' camos."""
        return any(file.is_a_guns_camo
                   or file.ending in PictureReader.ENDINGS and PictureName(file.stem).names_a_map_of_a_camo
                   for file in files)

    def find(self, files: Iterable[SourceFile]) -> List[CamoSet]:
        sets_by_folder: Dict[str, Dict[str, CamoSet]] = {}
        settings_by_folder: Dict[str, List[SourceFile]] = {}
        files = list(files)
        self._read_lists(file for file in files if CamoList.wants(file.path.lower()))
        for file in files:
            if CamoSettingsFile.is_settings_name(file.name) and not file.is_picture:
                settings_by_folder.setdefault(file.folder, []).append(file)
            elif file.ending in PictureReader.NOT_READ and not file.is_picture:
                # (Where names say which pictures are camos, any other one is no loss.)
                if self.take_every_picture or PictureName(file.stem).says_camo:
                    self.skipped[file.path] = PictureReader.NOT_READ[file.ending]
            elif file.ending in PictureReader.ENDINGS or file.known_use is not None or file.is_picture:
                self._add_picture(file, sets_by_folder)
        for folder, sets in sets_by_folder.items():
            sets_by_folder[folder] = {base: camo_set for base, camo_set in self._without_stock_moving_camo(sets).items()
                                      if camo_set.files}
        shared_names = self._shared_names(sets_by_folder)
        found: List[CamoSet] = []
        for folder in sorted(sets_by_folder):
            sets = sets_by_folder[folder]
            for base in sorted(sets):
                camo_set = sets[base]
                # (In a game's own folders a lone camo is only the one picture of many whose name says "camo".)
                if (len(sets) == 1 and (self.take_every_picture or base in shared_names)
                        and CamoOrigin.can_name_a_camo(folder)):
                    camo_set.origin = CamoOrigin(camo_set.files[min(camo_set.files)])
                self._attach_settings(camo_set, base, settings_by_folder.get(folder, []))
                found.append(camo_set)
        if not self.take_every_picture:
            self._doubt_other_things(found)
        return found

    def _read_lists(self, files: Iterable[SourceFile]) -> None:
        for file in files:
            try:
                CamoList.check_size(file.size)
                self._lists.setdefault(self._ripped_to(file), CamoList()).add(file.read())
            except (ConversionError, OSError) as error:
                self.skipped[file.path] = str(error)

    @staticmethod
    def _ripped_to(file: SourceFile) -> str:
        """A ripper writes the lists to "camo" and the pictures to "images" beside it."""
        return posixpath.dirname(file.folder)

    @staticmethod
    def _shared_names(sets_by_folder: Dict[str, Dict[str, CamoSet]]) -> Set[str]:
        """Names that camos in several folders have. In packs that replace a game's camo every one of them is called
        "camo_packapunch", so that says nothing; the folder does."""
        folders_with = Counter(base for sets in sets_by_folder.values() for base in sets)
        return {base for base, folders in folders_with.items() if folders > 1}

    def _doubt_other_things(self, found: List[CamoSet]) -> None:
        """In a game's own names many things have "camo" in them: uniforms, vehicles, menus, nets. Where some are named
        as its guns' camos, the others are doubted, not what a person named. ("Where": in the archives of one folder,
        such as a game's or a mod's; for a loose file, in its game's folder, or else in all that was picked.)"""
        with_named_ones = {folder for camo_set in found if camo_set.names_a_guns_camo
                           for folder in self._folder_and_those_around(camo_set.folder)}
        has_a_games_own_list = any(file.is_a_guns_camo for camo_set in found for file in camo_set.files.values())
        for camo_set in found:
            if camo_set.is_listed or (camo_set.is_listed is None and camo_set.names_a_guns_camo):
                continue
            if camo_set.is_listed is False:
                camo_set.doubt = "Not a picture that this game's lists of camos name."
            elif camo_set.names_a_surface:
                camo_set.doubt = "Named as part of the world: a vehicle, a helmet, a wall."
            elif camo_set.is_named_by_a_game and (has_a_games_own_list or camo_set.place in with_named_ones):
                camo_set.doubt = "Not named like this game's gun camos: maybe a uniform."

    @staticmethod
    def _folder_and_those_around(folder: str) -> Iterator[str]:
        while folder:
            yield folder
            folder = folder.rpartition("/")[0]
        yield ""                                       # the picked one

    def _add_picture(self, file: SourceFile, sets_by_folder: Dict[str, Dict[str, CamoSet]]) -> None:
        picture_name = PictureName(file.stem)
        # A mod's .xpak holds all of the mod's pictures, so there the name has to say "camo" whatever was picked.
        takes_any_name = self.take_every_picture and file.known_use is None
        is_named_by_a_game = file.archive is not None or picture_name.has_a_games_marks
        camo_list = self._lists.get(self._ripped_to(file))
        is_listed = file.is_a_guns_camo or (camo_list.has(file.stem) if camo_list else None)
        if not takes_any_name and not is_listed:
            why_not = camo_list.why_not(file.stem) if camo_list else None
            if why_not:
                self.skipped[file.path] = why_not
                return
            if not picture_name.says_camo:
                return
            if is_named_by_a_game and picture_name.is_shown_in_a_menu:
                self.skipped[file.path] = "a menu's small picture of a camo"
                return
        kind = CamoMap.COLOUR if file.known_use == SourceFile.COLOUR else picture_name.kind
        # a source that knows the camo's identity has one picture a camo, so its whole name tells them apart
        base = file.stem if file.known_identity else picture_name.base
        sets = sets_by_folder.setdefault(file.folder, {})
        if base not in sets:
            sets[base] = CamoSet(CamoOrigin(file, base))
        camo_set = sets[base]
        camo_set.names_a_guns_camo = (camo_set.names_a_guns_camo or file.is_a_guns_camo
                                      or picture_name.names_a_guns_camo)
        camo_set.names_a_surface = camo_set.names_a_surface or picture_name.names_a_surface
        camo_set.is_named_by_a_game = camo_set.is_named_by_a_game or is_named_by_a_game
        camo_set.is_listed = camo_set.is_listed or is_listed
        camo_set.folder = file.folder
        camo_set.place = file.place if file.archive is None else file.game_folder
        if kind is None:
            camo_set.unused.append(file.name)
            return
        current = camo_set.files.get(kind)
        if current is None or self._rank(file) < self._rank(current):
            camo_set.files[kind] = file
        if kind in (CamoMap.COLOUR, CamoMap.GLOW) and not file.is_a_guns_camo:
            camo_set.name_grid = camo_set.name_grid or picture_name.grid

    def _rank(self, file: SourceFile) -> int:
        """When two files of one name differ only in their ending, the lower rank is the one to use."""
        order = PictureReader.ENDINGS
        return order.index(file.ending) if file.ending in order else len(order)

    @staticmethod
    def _without_stock_moving_camo(sets: Dict[str, CamoSet]) -> Dict[str, CamoSet]:
        """A folder of a Black Ops camo pack can hold a still camo and a moving one ("packapunch_mov_*") side by side.
        The first importer (2026-11-22) took such a folder as the still camo only; this keeps that, so camos imported
        before keep their files and names. On its own in a folder, the moving one is a camo like any other."""
        still = [base for base, camo_set in sets.items() if camo_set.files and CamoMap.GLOW not in camo_set.files]
        if not still:
            return sets
        return {base: camo_set for base, camo_set in sets.items()
                if not (CamoMap.GLOW in camo_set.files and base.startswith(PictureName.STOCK_MOVING))}

    @staticmethod
    def _attach_settings(camo_set: CamoSet, base: str, settings_files: List[SourceFile]) -> None:
        own = [f for f in settings_files if f.name.lower() == base + CamoSettingsFile.ENDING]
        shared = [f for f in settings_files if f.name.lower() == CamoSettingsFile.FOLDER_FILE_NAME]
        camo_set.settings_files = own + shared
