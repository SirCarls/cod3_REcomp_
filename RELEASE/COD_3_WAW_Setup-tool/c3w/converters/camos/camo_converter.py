"""The whole trip: the player's folders in, camos in the game's camo folder out.

    converter = CamoConverter(CamoLibrary.in_game_folder(game_folder))
    report = converter.convert([Path("my camo pack.rar")], Take.NAMED_OR_ALL, say=print)

Take.NAMED (a whole game's folder) takes only the pictures whose names say "camo". Take.NAMED_OR_ALL (a pack) does the
same when some of them are named as the games name their camos, for such packs often replace much else as well: walls,
trees, icons. Else every picture of the pack is a camo. Take.FITTING chooses between these two by what lies there. A
picture that is picked itself is always taken."""
from __future__ import annotations

from pathlib import Path
from typing import Callable, Dict, List, Optional, Tuple

from ...seven_zip import SevenZip
from ..conversion_report import ConversionReport
from ..converter import Converter, Import, Take
from ..errors import ConversionError
from ..models.fast_files.console_picture import ConsolePicture
from ..models.fast_files.console_pictures import PicturesInLevels
from ..models.model_finder import ModelFinder
from ..pool.seen_things import SeenThings
from ..pictures.readers.picture_reader import PictureReader
from ..safety_limits import SafetyLimits
from ..rippers.ripper_list import KnownRipper
from ..sources.game_folders import GameFolders
from ..sources.nearest_file import FilesByName
from ..sources.source_file import SourceFile
from ..sources.source_finder import SourceFinder
from ..wording import Wording
from .camo_builder import BuiltCamo, CamoBuilder
from .camo_library import AlreadyThere, CamoLibrary
from .camo_set import CamoSet, CamoSetFinder
from .picture_name import PictureName


class CamoReport(ConversionReport):
    """report.stored holds BuiltCamos, report.failed (name, why)."""

    @property
    def doubles(self) -> int:
        """Camos left out because the game has the very same one from somewhere else."""
        return sum(self.doubles_from.values())

    @property
    def moving(self) -> int:
        return sum(1 for built in self.stored if built.camo.animation.moves)

    def summary(self) -> str:
        doubles = f"{self.doubles} the same as another, " if self.doubles else ""
        unsure = f", {sum(self.unsure_from.values())} to be looked at" if self.unsure_from else ""
        return (f"{len(self.stored)} of {self.found} camos imported "
                f"({self.moving} moving), {doubles}{len(self.failed)} not usable{unsure}")


class NamesSeen:
    """Goes through a source's names with the search for one kind of file, and remembers whether another kind is there
    too, and whether programs are. So nothing has to be looked through twice."""
    PROGRAMS = (".exe", ".dll", ".so")          # a game or another program has them, a pack of pictures doesn't

    def __init__(self, wants: Callable[[str], bool], is_another: Callable[[str], bool]) -> None:
        self._wants = wants
        self._is_another = is_another
        self.has_others = False
        self.has_programs = False

    def wants(self, path: str) -> bool:
        self.has_others = self.has_others or self._is_another(path)
        self.has_programs = self.has_programs or path.endswith(self.PROGRAMS)
        return self._wants(path)


class CamoConverter(Converter):
    """The whole trip of camos: the player's folders in, files in the game's camo folder out."""
    library: CamoLibrary
    # Counter-Strike's weapon finishes are written as version 5 camo files, which the game does not read yet. Until it
    # does they are not looked for, so nobody gets camos that show nothing.
    TAKES_WEAPON_FINISHES = False

    def __init__(self, library: CamoLibrary,
                 get_seven_zip: Callable[[], Optional[SevenZip]] = SevenZip.installed,
                 get_ripper: Optional[Callable[[KnownRipper], Optional[Path]]] = None) -> None:
        super().__init__(library, get_seven_zip, get_ripper)
        self._builder = CamoBuilder()

    def _new_report(self, say: Optional[Callable[[str], None]]) -> CamoReport:
        return CamoReport("camos", say)

    def _convert_all(self, this: Import) -> None:
        report = this.report
        camo_sets = self._find_sets(this)
        this.step(0, len(camo_sets))
        for number, camo_set in enumerate(camo_sets, 1):
            self._one(camo_set.name, lambda camo_set=camo_set: self._convert_one(camo_set, report), report)
            this.step(number, len(camo_sets))

    def _look_at_all(self, this: Import, seen: SeenThings) -> None:
        camo_sets = self._find_sets(this)
        this.step(0, len(camo_sets))
        for number, camo_set in enumerate(camo_sets, 1):
            is_in_game = camo_set.camo_id in self.library
            self._one(camo_set.name,
                      lambda camo_set=camo_set, is_in_game=is_in_game: seen.camo(camo_set, is_in_game), this.report)
            this.step(number, len(camo_sets))

    def _find_sets(self, this: Import) -> List[CamoSet]:
        """Every camo of the places, the sure ones first, its files told that they will be read."""
        report = this.report
        camo_sets: List[CamoSet] = []
        for together, take in self._looked_at_together(this):    # one place's fault leaves the others
            self._one(together[0].name, lambda: camo_sets.extend(self._sets_in(together, take, this)), report)
        camo_sets.sort(key=lambda camo_set: bool(camo_set.doubt))      # the sure ones first, whatever ends the import
        if len(camo_sets) > SafetyLimits.MOST_CAMOS:
            del camo_sets[SafetyLimits.MOST_CAMOS:]
            report.tell(f"more than {SafetyLimits.MOST_CAMOS} camos found; only the first {SafetyLimits.MOST_CAMOS} "
                        "are imported (the game lists no more)")
        report.found = sum(not camo_set.doubt for camo_set in camo_sets)
        unsure = len(camo_sets) - report.found
        report.tell(f"{Wording.count(report.found, 'camo', 'camos')} found"
                    f"{f' and {unsure} that may be something else' if unsure else ''}; their pictures are "
                    f"{Wording.size(sum(camo_set.size for camo_set in camo_sets))} as they are")
        for camo_set in camo_sets:
            camo_set.expect()
        return camo_sets

    @staticmethod
    def _looked_at_together(this: Import) -> List[Tuple[List[Path], Take]]:
        """Each picked folder and archive by itself. Pictures picked from one folder belong together, for a camo can
        have several (its colours, its shine, its glow), and a picture that is picked itself is wanted whatever it is
        called."""
        together: List[Tuple[List[Path], Take]] = []
        pictures: Dict[Path, List[Path]] = {}
        for one in this.picked:
            if one.suffix.lower() not in PictureReader.ENDINGS or one.is_dir():
                together.append(([one], this.take))
            elif one.parent in pictures:
                pictures[one.parent].append(one)
            else:
                pictures[one.parent] = [one]
                together.append((pictures[one.parent], Take.ALL))
        return together

    @classmethod
    def _sets_in(cls, together: List[Path], take: Take, this: Import) -> List[CamoSet]:
        report = this.report
        names = NamesSeen(cls._wants, ModelFinder.wants)
        beside = FilesByName()
        levels = PicturesInLevels(cls._names_a_camo, "camos", beside.nearest, zone_pictures=this.zone_pictures)
        source_finders = [cls._source_finder(picked, take, names, levels, this) for picked in together]
        files = [file for source_finder in source_finders for file in source_finder.files()
                 # (what arms wear is for the gloves)
                 if take is Take.ALL or file.is_a_guns_camo or not PictureName(file.stem).is_worn_by_arms]
        for file in files:
            beside.add(file)
        set_finder = CamoSetFinder(cls._takes_every_picture(files, take, names))
        camo_sets = set_finder.find(files)
        if take is Take.NAMED_OR_ALL and not set_finder.take_every_picture:
            report.advise([f"{together[0].name} says in its pictures' names which are camos, so only those were taken. "
                           "Any other picture becomes a camo when you pick the picture itself."])
        report.tell_not_read(refused for source_finder in source_finders for refused in source_finder.refused)
        for note in levels.notes:
            report.tell(note)
        for file, why in sorted(set_finder.skipped.items()):
            report.not_read.append((file, why))
            report.tell(f"{file} skipped: {why}")
        for picked in (source_finder.picked for source_finder in source_finders if source_finder.cut_short):
            report.tell(f"{picked} holds more files than one import looks at; pick a smaller folder for the rest")
        return camo_sets

    @staticmethod
    def _wants(path: str) -> bool:
        return CamoSetFinder.wants(path) or ConsolePicture.may_be_in(path)

    @staticmethod
    def _names_a_camo(picture: str) -> bool:
        """Of all pictures in a console's level."""
        name = PictureName(picture)
        return name.says_camo and not name.is_shown_in_a_menu

    @staticmethod
    def _source_finder(picked: Path, take: Take, names: "NamesSeen", levels: PicturesInLevels,
                       this: Import) -> SourceFinder:
        this.report.tell(f"looking through {picked}")
        # Going by names, a game that has no camos would only give what else has "camo" in its name.
        leave_out = GameFolders([picked]).without(this.report.about) if take in (Take.NAMED, Take.FITTING) else ()
        return SourceFinder(picked, names.wants, leave_out=leave_out, archives=this.archives,
                            locked_games=this.locked_games, levels=levels, with_weapon_finishes=CamoConverter.TAKES_WEAPON_FINISHES)

    @staticmethod
    def _takes_every_picture(files: List[SourceFile], take: Take, names: "NamesSeen") -> bool:
        if take is Take.FITTING:             # a game's, a mod's or a model's pictures are mostly of other things
            is_a_pack = not names.has_others and not names.has_programs and not any(
                file.pack_title or file.place or file.known_use is not None or file.is_picture for file in files)
            take = Take.NAMED_OR_ALL if is_a_pack else Take.NAMED
        return take is Take.ALL or (take is Take.NAMED_OR_ALL and not CamoSetFinder.names_say_which(files))

    def _convert_one(self, camo_set: CamoSet, report: CamoReport) -> None:
        if camo_set.doubt and camo_set.camo_id not in self.library:
            self._lay_on_shelf(camo_set, report)
            return
        built = self._builder.build(camo_set)
        for file, why in built.skipped_files:
            report.tell(f"{file} skipped: {why}")
        if built.camo is not None and not self._store(built, report):
            return
        if built.camo is None:
            report.fail(built.name, built.error)
        for note in built.notes:
            report.tell(f"{built.name}: {note}")

    def _lay_on_shelf(self, camo_set: CamoSet, report: CamoReport) -> None:
        """For the player to look at. (One that the player has added already is in the library, and stays there.)"""
        if not self.shelf.has_room:
            report.tell(f"{camo_set.name} left out: {camo_set.doubt} There are too many such pictures to show")
            return
        built = self._builder.build(camo_set)
        if built.camo is None:
            report.tell(f"{built.name} left out: {built.error}")
            return
        try:
            self.shelf.library.store(camo_set.camo_id, built.name, built.camo, beside=self.library)
        except (ConversionError, OSError) as error:
            report.tell(f"{built.name} left out: {error}")
            return
        self.shelf.keep(camo_set.camo_id, camo_set.doubt, built.camo.looks)
        report.unsure_from[camo_set.picked] += 1
        report.tell(f"{built.name} may be something else. {camo_set.doubt}")

    def _store(self, built: BuiltCamo, report: CamoReport) -> bool:
        """False when the game has the very same camo already."""
        picked, camo_id = built.camo_set.picked, built.camo_set.camo_id
        try:
            size = self.library.store(camo_id, built.name, built.camo)
        except AlreadyThere as twin:
            report.doubles_from[picked] += 1
            report.tell(f"{built.name} left out: {twin}")
            return False
        except (ConversionError, OSError) as error:
            built.camo, built.error = None, str(error)
            return True
        self.shelf.drop([camo_id])                 # an earlier version may have been unsure of it
        report.keep(built, picked)
        report.tell(f"{built.name}: {built.camo.maps[0].picture.describe()}, {size} bytes as {camo_id}")
        return True
