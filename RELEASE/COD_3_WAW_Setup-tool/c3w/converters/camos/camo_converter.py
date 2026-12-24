"""The whole trip: the player's folders in, camos in the game's camo folder out.

    converter = CamoConverter(CamoLibrary.in_game_folder(game_folder))
    report = converter.convert([Path("my camo pack")], take_everything=True, say=print)

take_everything: True when the player says every picture there is a camo (a camo pack, or pictures they picked by
hand); False to take only the pictures whose names say "camo" (a whole game folder)."""
from __future__ import annotations

from pathlib import Path
from typing import Callable, List, Optional

from ..conversion_report import ConversionReport
from ..converter import Converter
from ..errors import ConversionError
from ..safety_limits import SafetyLimits
from ..sources.game_folders import GameFolders
from ..sources.source_finder import SourceFinder
from .camo_builder import BuiltCamo, CamoBuilder
from .camo_library import CamoLibrary
from .camo_set import CamoSet, CamoSetFinder


class CamoReport(ConversionReport):
    """report.stored and report.failed hold BuiltCamos."""

    @property
    def moving(self) -> int:
        return sum(1 for built in self.stored if built.camo.animation.moves)

    def summary(self) -> str:
        return (f"{len(self.stored)} of {self.found} camos imported "
                f"({self.moving} moving), {len(self.failed)} not usable")


class CamoConverter(Converter):
    library: CamoLibrary

    def __init__(self, library: CamoLibrary) -> None:
        super().__init__(library)
        self._builder = CamoBuilder()

    def _new_report(self, say: Optional[Callable[[str], None]]) -> CamoReport:
        return CamoReport("camos", say)

    def _convert_all(self, picked: List[Path], take_everything: bool, report: CamoReport,
                     step: Callable[[int, int], None]) -> None:
        camo_sets = [camo_set for one in picked for camo_set in self._sets_in(one, take_everything, report)]
        if len(camo_sets) > SafetyLimits.MOST_CAMOS:
            del camo_sets[SafetyLimits.MOST_CAMOS:]
            report.tell(f"more than {SafetyLimits.MOST_CAMOS} camos found; only the first {SafetyLimits.MOST_CAMOS} "
                        "are imported (the game lists no more)")
        report.found = len(camo_sets)
        step(0, len(camo_sets))
        for number, camo_set in enumerate(camo_sets, 1):
            self._convert_one(camo_set, report)
            step(number, len(camo_sets))

    @staticmethod
    def _sets_in(picked: Path, take_every_picture: bool, report: CamoReport) -> List[CamoSet]:
        # Going by names, a game that has no camos would only give what else has "camo" in its name.
        leave_out = () if take_every_picture else GameFolders([picked]).without(report.about)
        source_finder = SourceFinder(picked, CamoSetFinder.wants, leave_out=leave_out)
        set_finder = CamoSetFinder(take_every_picture)
        camo_sets = set_finder.find(source_finder.files())
        for what, why in source_finder.refused:
            report.tell(f"{what} not read: {why}")
        for file, why in sorted(set_finder.skipped.items()):
            report.tell(f"{file} skipped: {why}")
        if set_finder.of_other_things:
            report.tell(f"{set_finder.of_other_things} other things with \"camo\" in their names (uniforms, vehicles, "
                        "menus) left out")
        if source_finder.cut_short:
            report.tell(f"{picked} holds more files than one import looks at; pick a smaller folder for the rest")
        return camo_sets

    def _convert_one(self, camo_set: CamoSet, report: CamoReport) -> None:
        built = self._builder.build(camo_set)
        for file, why in built.skipped_files:
            report.tell(f"{file} skipped: {why}")
        if built.camo is not None:
            self._store(built, report)
        if built.camo is None:
            report.failed.append(built)
            report.tell(f"{built.name} not imported: {built.error}")
        for note in built.notes:
            report.tell(f"{built.name}: {note}")

    def _store(self, built: BuiltCamo, report: CamoReport) -> None:
        camo_id = built.camo_set.camo_id
        try:
            size = self.library.store(camo_id, built.name, built.camo)
        except (ConversionError, OSError) as error:
            built.camo, built.error = None, str(error)
            return
        report.stored.append(built)
        report.tell(f"{built.name}: {built.camo.maps[0].picture.describe()}, {size} bytes as {camo_id}")
