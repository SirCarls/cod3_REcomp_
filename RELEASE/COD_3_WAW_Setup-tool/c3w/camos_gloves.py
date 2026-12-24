"""What the setup tool's page "Camos & gloves" offers, without its window (gui_camos_gloves.py): the camos and the
first-person arms of the game in the output folder, the ways to add more, and the jobs its buttons start. The
converting itself is done in converters/; the guide is docs/CONVERTERS.md."""
from __future__ import annotations

import threading
from dataclasses import dataclass
from pathlib import Path
from typing import Iterable, List, Optional, Tuple, Type

from .common import Cancelled, Log, SetupError
from .converters.asset_library import AssetLibrary, LibraryEntry
from .converters.camos.camo_converter import CamoConverter
from .converters.camos.camo_library import CamoLibrary
from .converters.conversion_report import ConversionReport
from .converters.converter import Converter
from .converters.gloves.arms_library import ArmsLibrary
from .converters.gloves.glove_converter import GloveConverter
from .converters.models.readers.model_reader import ModelReader
from .converters.pictures.readers.picture_reader import PictureReader
from .converters.sources.archive_source import ArchiveSource
from .converters.sources.xpak_source import XpakSource
from .converters.wording import Wording


@dataclass(frozen=True)
class WayToAdd:
    """One "Add" button: what the player is asked to pick, and what is taken from it."""
    button: str
    help: str
    takes_everything: bool                       # see Converter.convert
    nothing_there: str                           # what to try when nothing was found
    files: str = ""                              # what the files to pick are called; "": a folder is picked
    endings: Tuple[str, ...] = ()                # of those files


class Collection:
    """What the game in the output folder has of one kind of thing, and the jobs that add to it and take from it."""
    NAME = ""                                    # "camos", as it stands in a sentence
    ONE, MANY = "", ""                           # "camo", "camos": after a number
    TITLE = ""                                   # over its part of the page
    ABOUT = ""
    WAYS: Tuple[WayToAdd, ...] = ()
    CONVERTER: Type[Converter] = Converter
    LIBRARY: Type[AssetLibrary] = AssetLibrary

    def __init__(self, output_folder: Optional[Path]) -> None:
        self.output_folder = output_folder       # None: the player hasn't chosen one yet

    def why_not(self) -> str:
        """Why nothing can be added yet, for the player; "" when it can."""
        if self.output_folder is None:
            return "Choose the output folder on Set up first."
        if not (self.output_folder / "data" / "cod3").is_dir():
            return "Build the game first (Set up)."
        return ""

    def entries(self) -> List[LibraryEntry]:
        return self._library().entries() if self.output_folder else []

    def count(self, number: int) -> str:
        """ "1 camo", "2 camos" """
        return Wording.count(number, self.ONE, self.MANY)

    def list_state(self) -> tuple:
        """Changes whenever the game's list does, so the page reads the list again only then."""
        if self.output_folder is None:
            return ()
        path = self._library_folder() / AssetLibrary.INDEX_NAME
        try:
            status = path.stat()
        except OSError:
            return (path,)
        return path, status.st_mtime_ns, status.st_size

    def add(self, picked: Iterable[Path], way: WayToAdd, log: Log, cancel: threading.Event) -> str:
        """Imports what the player picked and says what came of it."""
        report = self.CONVERTER(self._library()).convert(
            picked, way.takes_everything, say=log.info, should_stop=cancel.is_set,
            progress=lambda done, of_all: log.progress(done / of_all if of_all else None))
        if report.stored:
            return self._what_came_of(report)
        if cancel.is_set():
            raise Cancelled()
        raise SetupError(self._why_nothing_came(report, way))

    def remove(self, asset_ids: Iterable[str]) -> str:
        library, removed = self._library(), 0
        for asset_id in asset_ids:
            library.remove(asset_id)
            removed += 1
        library.save_index()
        return f"Removed {self.count(removed)}."

    def _what_came_of(self, report: ConversionReport) -> str:
        lines = [f"{report.summary()}."]
        if report.ended_early:
            lines.append(f"Not all were tried: {report.ended_early}. What was made is kept.")
        if report.failed:
            lines.append("Why some can't be used is on the Log page.")
        return "\n".join(lines + report.advice + [
            "They are in the game's F2 > GAME > Camos. If it is running, press \"Look again\" there."])

    def _why_nothing_came(self, report: ConversionReport, way: WayToAdd) -> str:
        if report.ended_early:
            first = f"No {self.NAME} added: {report.ended_early}."
        elif report.failed:
            first = f"No {self.NAME} added: {report.summary()}. Why is on the Log page."
        else:
            first = f"No {self.NAME} found there. {way.nothing_there}"
        return "\n".join([first] + report.advice)

    def _library(self) -> AssetLibrary:
        return self.LIBRARY.in_game_folder(self.output_folder)

    def _library_folder(self) -> Path:
        return self.output_folder.joinpath(*self.LIBRARY.FOLDER_PARTS)


class Camos(Collection):
    NAME, ONE, MANY = "camos", "camo", "camos"
    TITLE = "Camos for the guns"
    ABOUT = ("Made from your own files: camo packs, Black Ops III mods, whole games or single pictures "
             f"({', '.join(PictureReader.ENDINGS)}). Moving camos keep moving. In the game, F2 > GAME > Camos chooses "
             "them for each player and each gun.")
    CONVERTER, LIBRARY = CamoConverter, CamoLibrary
    WAYS = (
        WayToAdd("Add a camo pack...", "Pick a folder that holds only camos: every picture in it becomes one.", True,
                 "The folder holds no pictures this tool reads."),
        WayToAdd("Add from a game or mod...",
                 "Pick a game's or a mod's folder: only pictures whose names say \"camo\" are taken.", False,
                 "Only pictures whose names say \"camo\" are taken this way. If the folder holds nothing but camos, "
                 "use \"Add a camo pack\"."),
        WayToAdd("Add pictures...", "Pick the pictures themselves, or a .zip of them: each becomes a camo.", True,
                 "None of the files holds a picture this tool reads.", files="Pictures and packs",
                 endings=PictureReader.ENDINGS + ArchiveSource.ENDINGS + (XpakSource.ENDING,)),
    )


class Gloves(Collection):
    NAME, ONE, MANY = "gloves", "pair of gloves", "pairs of gloves"
    TITLE = "Arms and gloves"
    ABOUT = ("First-person arms from your other Call of Duty games, worn in place of the soldier's own. They are read "
             "straight from Call of Duty, United Offensive, Call of Duty 2, Call of Duty 4, World at War, Modern "
             "Warfare 2 and 3 and Black Ops. The models of the other games are packed: export them with a model "
             "exporter first, then pick the folder.")
    CONVERTER, LIBRARY = GloveConverter, ArmsLibrary
    WAYS = (
        WayToAdd("Add from a game or folder...",
                 "Pick a game's folder, or the folder you exported models into: every model whose name says arms, "
                 "hands or gloves is tried.", False,
                 "Only models whose names say arms, hands or gloves are tried this way. \"Add model files\" takes "
                 "one with any name."),
        WayToAdd("Add model files...",
                 "Pick exported models themselves, whatever they are called. Their pictures are looked for beside "
                 "them.", True, "None of the files holds a model this tool reads.", files="Exported models",
                 endings=ModelReader.ENDINGS),
    )


KINDS: Tuple[Type[Collection], ...] = (Camos, Gloves)
