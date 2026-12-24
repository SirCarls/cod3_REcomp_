"""The whole trip: the player's folders in, first-person arms in the game's folder out.

    converter = GloveConverter(ArmsLibrary.in_game_folder(game_folder))
    report = converter.convert([Path("my exported models")], say=print)

With Take.ALL the models whose names don't sound like arms are opened as well. Pictures for arms that the game has
already (a camo pack's skins, see GloveSkin) make further pairs of them."""
from __future__ import annotations

import hashlib
import re
from pathlib import Path
from typing import Callable, Dict, List, Optional, Set

from ...seven_zip import SevenZip
from ..conversion_report import ConversionReport
from ..converter import Converter, Import, Take
from ..errors import ConversionError
from ..models.found_model import FoundModel
from ..models.model_finder import ModelFinder
from ..pool.seen_things import SeenThings
from ..pictures import pixel_format
from ..pictures.picture import Picture
from ..pictures.readers.picture_reader import PictureReader
from ..rippers.ripper_list import KnownRipper
from ..search.arms_search import ArmsSearch
from ..sources.source_file import SourceFile
from ..sources.source_index import SourceIndex
from ..wording import Wording
from .arm_joints import NotArmsError
from .arms import Arms
from .arms_fitter import ArmsFitter
from .arms_library import ArmsLibrary
from .arms_name import ArmsName
from .arms_picture_reader import ArmsPictureReader
from .glove_pictures import GlovePictures
from .glove_skin import GloveSkin, GloveSkinFinder


class GloveReport(ConversionReport):
    """report.stored holds the ids of the arms made, report.failed (name, why) of the ones that can't be used."""

    no_arms = 0                       # models that only sounded like arms by their names
    doubles = 0                       # models that look the same as one that was made
    skins = 0                         # new pictures for arms the game has already; the rest of report.found are models

    def summary(self) -> str:
        doubles = f"{self.doubles} the same as another, " if self.doubles else ""
        unsure = f", {sum(self.unsure_from.values())} to be looked at" if self.unsure_from else ""
        others = f"; {self.no_arms} other models with such names are no arms" if self.no_arms else ""
        models = self.found - self.no_arms - self.skins
        sources = [Wording.count(models, "model", "models")] if models or not self.skins else []
        sources += [Wording.count(self.skins, "skin", "skins")] if self.skins else []
        return (f"{Wording.count(len(self.stored), 'pair of arms', 'pairs of arms')} made from "
                f"{' and '.join(sources)}, {doubles}{len(self.failed)} not usable{unsure}{others}")


class GloveConverter(Converter):
    """The whole trip of arms: the player's folders in, first-person arms in the game's folder out."""
    library: ArmsLibrary

    def __init__(self, library: ArmsLibrary,
                 get_seven_zip: Callable[[], Optional[SevenZip]] = SevenZip.installed,
                 get_ripper: Optional[Callable[[KnownRipper], Optional[Path]]] = None) -> None:
        super().__init__(library, get_seven_zip, get_ripper)
        self._fitter = ArmsFitter()
        self._first_with: Dict[tuple, str] = {}       # what a pair of arms looks like -> the first model that does
        self._made: Dict[str, Path] = {}              # the arms of this import -> the picked folder they came from
        self._worn: Set[SourceFile] = set()           # the pictures that this import's models wear
        self._with_models: Set[Path] = set()          # the picked folders that models came from

    def _new_report(self, say: Optional[Callable[[str], None]]) -> GloveReport:
        return GloveReport("gloves", say)

    def _convert_all(self, this: Import) -> None:
        report = this.report
        index, finder = self._index(this), self._model_finder(this)
        finder.zone_pictures = this.zone_pictures
        for found in finder.find(index, this.step):
            report.found += 1
            self._with_models.add(found.file.picked)
            self._one(found.name, lambda found=found: self._convert_one(found, index, report), report)
        report.tell_not_read(finder.refused)
        for note in finder.notes:
            report.tell(note)
        self._convert_skins(index, this)

    def _index(self, this: Import) -> SourceIndex:
        """Every file of the places that a model or its pictures can be in."""
        self._first_with.clear()
        self._made.clear()
        self._worn.clear()
        self._with_models.clear()
        index = SourceIndex(this.picked, lambda path: ModelFinder.wants(path) or GlovePictures.wants(path),
                            wants_beside=GlovePictures.wants, archives=this.archives, locked_games=this.locked_games)
        this.report.tell_not_read(index.refused)
        if index.cut_short:
            this.report.tell("the folder holds more files than one import looks at; pick a smaller folder for the rest")
        return index

    @staticmethod
    def _model_finder(this: Import) -> ModelFinder:
        return ModelFinder() if this.take is Take.ALL else ArmsSearch()

    def _look_at_all(self, this: Import, seen: SeenThings) -> None:
        report = this.report
        index, finder = self._index(this), self._model_finder(this)
        finder.zone_pictures = this.zone_pictures
        for found in finder.find(index, this.step):
            self._with_models.add(found.file.picked)
            self._one(found.name, lambda found=found: self._look_at(found, index, seen), report)
        report.tell_not_read(finder.refused)
        skins = self._skins(index, this, GloveSkinFinder(self.library, seen.arms_to_come))
        for done, skin in enumerate(skins):
            this.step(done, len(skins))
            is_in_game = skin.id in self.library
            self._one(skin.name, lambda skin=skin, is_in_game=is_in_game: seen.skin(
                skin.id, skin.name, skin.picked, list(skin.files.values()), is_in_game), report)

    def _look_at(self, found: FoundModel, index: SourceIndex, seen: SeenThings) -> None:
        try:
            arms = self._fitter.fit(found.read())
        except NotArmsError:
            if found.is_picked_itself:
                raise
            return
        worn = GlovePictures(index, found).files_worn(arms)
        self._worn.update(file for _use, _triangles, file in worn)
        arms_id = self._id_for(found.name, self._shape_of(arms))
        if arms_id not in self.library:
            seen.arms_to_come[arms_id] = {ArmsPictureReader.key_of(file.stem) for _use, _triangles, file in worn}
        seen.arms(arms_id, ArmsName(found.name, found.game).shown, found.file.picked, arms, worn, found.doubt,
                  arms_id in self.library)

    def _convert_skins(self, index: SourceIndex, this: Import) -> None:
        """The pictures that belong to no model may be new ones for arms that the game has already."""
        finder = GloveSkinFinder(self.library)
        skins = self._skins(index, this, finder)
        if finder.without_arms:
            count = Wording.count(sum(finder.without_arms.values()), "skin", "skins")
            this.report.advise([f"{count} left out: the arms they are made for aren't in the game yet. Add the game "
                                "they belong to as well (most packs are made for Black Ops)."])
        for done, skin in enumerate(skins):
            this.step(done, len(skins))
            self._one(skin.name, lambda skin=skin: self._convert_skin(skin, index, this.report), this.report)
        if skins:
            this.step(len(skins), len(skins))

    def _skins(self, index: SourceIndex, this: Import, finder: GloveSkinFinder) -> List[GloveSkin]:
        """The pictures that no model wears and that are new ones for arms, their files told that they will be read."""
        skins = finder.find([file for file in index.files if file.ending in PictureReader.ENDINGS
                             and file not in self._worn and not self._is_a_games_own(file)
                             and not self._is_only_near_a_picked_picture(file)])
        this.report.waiting.update(finder.without_arms)
        for skin in skins:
            for file in skin.files.values():
                file.expect()
        return skins

    @staticmethod
    def _is_only_near_a_picked_picture(file: SourceFile) -> bool:
        """Beside a picture that was picked itself lie the others of its skin. Those in folders further down belong to
        other skins, which nobody asked for."""
        return bool(file.folder) and file.picked.suffix.lower() in PictureReader.ENDINGS and file.picked.is_file()

    def _is_a_games_own(self, file: SourceFile) -> bool:
        """True in a game that this tool knows, and in the archives of a folder that has models too."""
        return bool(file.pack_title or file.place) or (file.archive is not None and file.picked in self._with_models)

    def _convert_skin(self, skin: GloveSkin, index: SourceIndex, report: GloveReport) -> None:
        reader = ArmsPictureReader(index)
        try:
            dressed = skin.dressed(self.library, reader)
            if dressed is None:
                return                                  # the arms' own pictures
            size = self.library.store(skin.id, skin.name, dressed.arms, dressed.pictures)
            report.keep(skin.id, skin.picked)
            report.tell(f"{skin.name}: new pictures for {skin.arms_id}, {size} bytes as {skin.id}")
        except (ConversionError, OSError) as error:
            report.fail(skin.name, str(error))
        report.found += 1
        report.skins += 1
        for note in reader.notes:
            report.tell(f"{skin.name}: {note}")

    def _convert_one(self, found: FoundModel, index: SourceIndex, report: GloveReport) -> None:
        try:
            arms = self._fitter.fit(found.read())
            shape = self._shape_of(arms)
            pictures = GlovePictures(index, found)
            pictures.dress(arms)
            self._worn.update(origin for origin in pictures.origins if isinstance(origin, SourceFile))
            # Games have the same arms under many names, one for each kit of a soldier; one of them is enough.
            looks = (shape, *pictures.origins)
            if looks in self._first_with:
                report.doubles += 1
                report.doubles_from[found.file.picked] += 1
                report.tell(f"{found.name} looks the same as {self._first_with[looks]}")
                return
            arms_id = self._id_for(found.name, shape)
            name = ArmsName(found.name, found.game).shown
            is_unsure = bool(found.doubt) and arms_id not in self.library
            if is_unsure and not self.shelf.has_room:
                report.tell(f"{found.name} left out: {found.doubt} There are too many such models to show")
                return
            library = self.shelf.library if is_unsure else self.library
            if self._made.setdefault(arms_id, found.file.picked) != found.file.picked:
                report.tell(f"{found.name} takes the place of the same model from {self._made[arms_id]}")
            size = library.store(arms_id, name, arms, pictures.pictures)
            if not is_unsure:
                self._first_with[looks] = found.name
        except (ConversionError, OSError) as error:
            if isinstance(error, NotArmsError) and not found.is_picked_itself:
                report.no_arms += 1
                return
            report.fail(found.name, str(error))
            return
        if is_unsure:
            self.shelf.keep(arms_id, found.doubt, self._picture_to_show(pictures))
            report.unsure_from[found.file.picked] += 1
            report.tell(f"{found.name} may be something else. {found.doubt}")
            return
        self.shelf.drop([arms_id])
        report.keep(arms_id, found.file.picked)
        sizes = ", ".join(sorted({picture.maps[0].picture.describe() for picture in pictures.pictures.values()}))
        report.tell(f"{found.name}: {arms.triangle_count} triangles, {len(pictures.pictures)} pictures"
                    f"{f' ({sizes})' if sizes else ''}, {size} bytes as {arms_id}")
        for note in pictures.notes:
            report.tell(f"{found.name}: {note}")

    @staticmethod
    def _picture_to_show(pictures: GlovePictures) -> Picture:
        """The largest it wears; a plain grey one for a model without any."""
        worn = [camo.looks for camo in pictures.pictures.values()]
        return max(worn, key=lambda picture: picture.width * picture.height,
                   default=Picture(pixel_format.RGBA8, 1, 1, [bytes((128, 128, 128, 255))]))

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
