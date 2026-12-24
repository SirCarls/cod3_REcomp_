"""Turns one CamoSet (file names) into one Camo (pictures and movement), reading the files it needs."""
from __future__ import annotations

from typing import List, Optional, Tuple

from .camo_animation import CamoAnimation, GlowCrawl
from .camo_file import Camo, CamoMap
from .camo_set import CamoSet
from .camo_settings_file import CamoSettingsFile
from ..errors import ConversionError
from ..format_tables import FormatTables
from ..pictures import pixel_format
from ..pictures.flip_book_cutter import FlipBookCutter
from ..pictures.picture import Picture
from ..pictures.picture_colours import PictureColours
from ..pictures.readers.picture_reader import PictureReader


class BuiltCamo:
    """What became of one camo set: the camo (or why there is none) and what the player should know."""

    def __init__(self, camo_set: CamoSet) -> None:
        self.camo_set = camo_set
        self.name = camo_set.name
        self.camo: Optional[Camo] = None
        self.error = ""
        self.notes: List[str] = []
        self.skipped_files: List[Tuple[str, str]] = []     # (file, why)


class CamoPictures:
    """The maps read for one camo, and how fast its frames were made to be shown (0 when its files don't say)."""

    def __init__(self) -> None:
        self.maps: List[CamoMap] = []
        self.frames_per_second = 0.0

    def of_kind(self, kind: int) -> List[CamoMap]:
        return [camo_map for camo_map in self.maps if camo_map.kind == kind]

    def replace_colour(self, frames: List[Picture]) -> None:
        others = [camo_map for camo_map in self.maps if camo_map.kind != CamoMap.COLOUR]
        self.maps = [CamoMap(CamoMap.COLOUR, frame, number) for number, frame in enumerate(frames)] + others


class CamoBuilder:
    """Turns one CamoSet (file names) into one Camo (pictures and movement)."""
    # For a camo whose files don't say how it moves; where the numbers are from is told in tables/camos.json.
    _TABLE = FormatTables.read("camos")
    USUAL_GLOW_CRAWL = GlowCrawl(tuple(_TABLE["usual_glow"]["first"]), tuple(_TABLE["usual_glow"]["second"]))
    FRAMES_PER_SECOND_WHEN_NOT_GIVEN = _TABLE["usual_frames_per_second"]

    def __init__(self) -> None:
        self._picture_reader = PictureReader()

    def build(self, camo_set: CamoSet) -> BuiltCamo:
        built = BuiltCamo(camo_set)
        try:
            pictures = self._read_pictures(camo_set, built)
            self._make_sure_of_a_colour_map(pictures, camo_set, built)
            settings = self._settings(camo_set, built)
            self._cut_sprite_sheet(pictures, camo_set, settings, built)
            animation = self._animation(camo_set, settings, pictures)
            built.camo = Camo(pictures.maps, animation, self._scale(camo_set, settings))
        except ConversionError as error:
            built.error = str(error)
            return built
        if settings.name:
            built.name = settings.name
        if animation.moves:
            built.name += " (moving)"
            built.notes.append(animation.describe())
        if camo_set.unused:
            built.notes.append("not used: " + ", ".join(sorted(camo_set.unused)))
        return built

    @staticmethod
    def _scale(camo_set: CamoSet, settings: CamoSettingsFile) -> float:
        """The settings file's, else what the game it is from says of its colour map."""
        if settings.scale is not None:
            return settings.scale
        colour = camo_set.maps.get(CamoMap.COLOUR)
        return min(Camo.LARGEST_SCALE, max(Camo.SMALLEST_SCALE, colour.known_scale)) if colour is not None else 1.0

    def _read_pictures(self, camo_set: CamoSet, built: BuiltCamo) -> CamoPictures:
        """Every map of the camo. A colour map can be an animated .gif: then it is one map a frame."""
        pictures = CamoPictures()
        for kind, file in sorted(camo_set.maps.items()):
            try:
                sequence = file.read_frames(self._picture_reader)
            except ConversionError as error:
                built.skipped_files.append((file.path, str(error)))
                continue
            if sequence.note:
                built.notes.append(f"{file.name}: {sequence.note}")
            if kind == CamoMap.COLOUR:
                pictures.replace_colour(sequence.frames)
                pictures.frames_per_second = sequence.frames_per_second
            else:
                pictures.maps.append(CamoMap(kind, sequence.first))
        return pictures

    @staticmethod
    def _make_sure_of_a_colour_map(pictures: CamoPictures, camo_set: CamoSet, built: BuiltCamo) -> None:
        """A camo can be made of its shine alone, as gold is. A pack may then leave out the colour map: in Black Ops
        the game's own stays in its place, which is nearly black. Here it gets a black one."""
        colour = pictures.of_kind(CamoMap.COLOUR)
        if colour:
            if len(pictures.maps) == 1 and PictureColours(colour[0].picture).is_black:
                built.notes.append("a black colour map and no other: it makes the gun black")
            return
        if CamoMap.COLOUR in camo_set.maps:
            raise ConversionError("its colour map can't be read")
        if not pictures.of_kind(CamoMap.SPECULAR):
            raise ConversionError("no colour or specular map could be read")
        pictures.replace_colour([Picture(pixel_format.RGBA8, 1, 1, [bytes((0, 0, 0, 255))])])
        built.notes.append("no colour map: black under its shine")

    def _settings(self, camo_set: CamoSet, built: BuiltCamo) -> CamoSettingsFile:
        """The camo's own settings file if it has one, else its folder's, else none."""
        for file in camo_set.settings_files:
            try:
                settings = CamoSettingsFile.from_bytes(file.read())
            except ConversionError as error:
                built.notes.append(f"{file.name}: {error}")
                continue
            built.notes.extend(f"{file.name}: {problem}" for problem in settings.problems)
            return settings
        return CamoSettingsFile()

    def _cut_sprite_sheet(self, pictures: CamoPictures, camo_set: CamoSet, settings: CamoSettingsFile,
                          built: BuiltCamo) -> None:
        """A colour map that is a sprite sheet is cut into its frames, one colour map each. The grid comes from the
        camo's settings file ("frames = 4 x 4") or from its name ("fire_4x4_c"). A grid the settings file asks for
        must fit; a name that only looks like a grid leaves the picture whole."""
        grid = settings.grid or camo_set.name_grid
        colour = pictures.of_kind(CamoMap.COLOUR)
        if not grid or grid == (1, 1):
            return
        if len(colour) > 1:
            built.notes.append(f"its frames come from an animated picture, so {grid[0]} x {grid[1]} is not used")
            return
        try:
            frames = FlipBookCutter().cut(colour[0].picture, grid[0], grid[1], settings.frame_count or 0)
        except ConversionError as error:
            if settings.grid:
                raise
            built.notes.append(f"its name ends in {grid[0]}x{grid[1]} but {error}: taken as a still picture")
            return
        pictures.replace_colour(frames)

    def _animation(self, camo_set: CamoSet, settings: CamoSettingsFile, pictures: CamoPictures) -> CamoAnimation:
        usual, glow = self.USUAL_GLOW_CRAWL, None
        if pictures.of_kind(CamoMap.GLOW):
            glow = GlowCrawl(settings.glow_crawl_1 or usual.first, settings.glow_crawl_2 or usual.second)
        crawl = settings.crawl
        if crawl is None:
            crawl = usual.first if camo_set.is_a_lone_glow else (0.0, 0.0)
        frame_count = len(pictures.of_kind(CamoMap.COLOUR))
        if frame_count < 2:
            return CamoAnimation(crawl[0], crawl[1], glow=glow)
        frames_per_second = (settings.frames_per_second or pictures.frames_per_second
                             or self.FRAMES_PER_SECOND_WHEN_NOT_GIVEN)
        return CamoAnimation(crawl[0], crawl[1], frame_count, frames_per_second, glow)
