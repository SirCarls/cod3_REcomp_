"""The whole trip: the player's folders in, first-person arms in the game's folder out.

    converter = GloveConverter(ArmsLibrary.in_game_folder(game_folder))
    report = converter.convert([Path("my exported models")], say=print)

take_everything: also open the models whose names don't sound like arms."""
from __future__ import annotations

import hashlib
import re
from pathlib import Path
from typing import Callable, Dict, List, Optional

from ..conversion_report import ConversionReport
from ..converter import Converter
from ..errors import ConversionError
from ..models.found_model import FoundModel
from ..models.model_finder import ModelFinder
from ..sources.source_index import SourceIndex
from ..wording import Wording
from .arm_joints import NotArmsError
from .arms import Arms
from .arms_fitter import ArmsFitter
from .arms_library import ArmsLibrary
from .arms_name import ArmsName
from .glove_pictures import GlovePictures


class GloveReport(ConversionReport):
    """report.stored holds the ids of the arms made, report.failed (name, why) of the ones that can't be used."""

    no_arms = 0                       # models that only sounded like arms by their names
    doubles = 0                       # models that look the same as one that was made

    def summary(self) -> str:
        doubles = f"{self.doubles} the same as another, " if self.doubles else ""
        others = f"; {self.no_arms} other models with such names are no arms" if self.no_arms else ""
        return (f"{Wording.count(len(self.stored), 'pair of arms', 'pairs of arms')} made from "
                f"{Wording.count(self.found - self.no_arms, 'model', 'models')}, "
                f"{doubles}{len(self.failed)} not usable{others}")


class GloveConverter(Converter):
    # In a whole folder only models with such names are opened: a game has thousands of others. An exported model can
    # be called anything; in the games' own files the arms are "viewmodel_usa_marine_arms", "viewhands_usmc", ...
    EXPORTED_ARMS = re.compile(r"arm|hand|glove", re.IGNORECASE)
    ARMS_OF_A_GAME = re.compile(r"view.*(arm|hand|glove)", re.IGNORECASE)

    library: ArmsLibrary

    def __init__(self, library: ArmsLibrary) -> None:
        super().__init__(library)
        self._fitter = ArmsFitter()
        self._first_with: Dict[tuple, str] = {}       # what a pair of arms looks like -> the first model that does

    def _new_report(self, say: Optional[Callable[[str], None]]) -> GloveReport:
        return GloveReport("gloves", say)

    def _convert_all(self, picked: List[Path], take_everything: bool, report: GloveReport,
                     step: Callable[[int, int], None]) -> None:
        self._first_with.clear()
        index = SourceIndex(picked, lambda path: ModelFinder.wants(path) or GlovePictures.wants(path),
                            wants_beside=GlovePictures.wants)
        for what, why in index.refused:
            report.tell(f"{what} not read: {why}")
        if index.cut_short:
            report.tell("the folder holds more files than one import looks at; pick a smaller folder for the rest")
        finder = (ModelFinder() if take_everything
                  else ModelFinder(self.EXPORTED_ARMS.search, self.ARMS_OF_A_GAME.search))
        for found in finder.find(index, step):
            report.found += 1
            self._convert_one(found, index, report)
        for what, why in finder.refused:
            report.tell(f"{what} not read: {why}")

    def _convert_one(self, found: FoundModel, index: SourceIndex, report: GloveReport) -> None:
        try:
            arms = self._fitter.fit(found.read())
            shape = self._shape_of(arms)
            pictures = GlovePictures(index, found)
            pictures.dress(arms)
            # Games have the same arms under many names, one for each kit of a soldier; one of them is enough.
            looks = (shape, *pictures.origins)
            if looks in self._first_with:
                report.doubles += 1
                report.tell(f"{found.name} looks the same as {self._first_with[looks]}")
                return
            arms_id = self._id_for(found.name, shape)
            size = self.library.store(arms_id, ArmsName(found.name, found.game).shown, arms, pictures.pictures)
            self._first_with[looks] = found.name
        except (ConversionError, OSError) as error:
            if isinstance(error, NotArmsError) and not found.is_picked_itself:
                report.no_arms += 1
                return
            report.failed.append((found.name, str(error)))
            report.tell(f"{found.name} not imported: {error}")
            return
        report.stored.append(arms_id)
        sizes = ", ".join(sorted({picture.maps[0].picture.describe() for picture in pictures.pictures.values()}))
        report.tell(f"{found.name}: {arms.triangle_count} triangles, {len(pictures.pictures)} pictures"
                    f"{f' ({sizes})' if sizes else ''}, {size} bytes as {arms_id}")
        for note in pictures.notes:
            report.tell(f"{found.name}: {note}")

    @staticmethod
    def _shape_of(arms: Arms) -> str:
        """A number made from the places of all corners: the same for the same shape."""
        shape = hashlib.sha1()
        for surface in arms.surfaces:
            shape.update(repr([tuple(round(number, 3) for number in corner.position) for corner in surface.corners])
                         .encode())
        return shape.hexdigest()

    @staticmethod
    def _id_for(name: str, shape: str) -> str:
        """The arms' file name: the model's own name, and 8 digits of its shape. Games share names
        ("viewhands_usmc"), so the shape tells them apart; the same model gets the same id every time."""
        plain = re.sub(r"[^a-z0-9]+", "_", name.lower()).strip("_")[:48] or "arms"
        return f"{plain}_{shape[:8]}"
