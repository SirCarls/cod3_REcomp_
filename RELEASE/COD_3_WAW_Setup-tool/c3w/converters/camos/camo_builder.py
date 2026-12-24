"""Turns one CamoSet (file names) into one Camo (pictures and movement), reading the files it needs."""
from __future__ import annotations

from typing import List, Optional, Tuple

from .camo_animation import CamoAnimation
from .camo_file import Camo, CamoMap
from .camo_set import CamoSet
from .camo_settings_file import CamoSettingsFile
from ..errors import ConversionError
from ..pictures.flip_book_cutter import FlipBookCutter
from ..pictures.full_size_mean import FullSizeMean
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

    @property
    def has_pattern_maps(self) -> bool:
        return bool(self.of_kind(CamoMap.COLOUR) or self.of_kind(CamoMap.SPECULAR))

    def replace_colour(self, frames: List[Picture]) -> None:
        others = [camo_map for camo_map in self.maps if camo_map.kind != CamoMap.COLOUR]
        self.maps = [CamoMap(CamoMap.COLOUR, frame, number) for number, frame in enumerate(frames)] + others


class CamoBuilder:
    # Used when a camo's name says it moves and no settings file gives a speed. Black Ops sets its Pack-a-Punch
    # crawl speed while the game runs, so there is no number in its files to copy: 0.12 is one repeat about every
    # 8 seconds, picked by eye on 2026-11-22. In the game, cod3_camo_crawl scales every crawl.
    CRAWL_WHEN_ONLY_THE_NAME_SAYS = (0.0, 0.12)
    # Used when a camo is a flip book and nothing gives its speed. A pick, not a measured value.
    FRAMES_PER_SECOND_WHEN_NOT_GIVEN = 15.0

    def __init__(self, may_be_black: bool = False) -> None:
        """may_be_black: for a picture that is shown as it is, such as a glove's. A camo may not be: see
        _make_sure_of_a_colour_map."""
        self._may_be_black = may_be_black
        self._picture_reader = PictureReader()

    def build(self, camo_set: CamoSet) -> BuiltCamo:
        built = BuiltCamo(camo_set)
        try:
            pictures = self._read_pictures(camo_set, built)
            self._make_sure_of_a_colour_map(pictures, built)
            settings = self._settings(camo_set, built)
            self._cut_sprite_sheet(pictures, camo_set, settings, built)
            animation = self._animation(camo_set, settings, pictures)
            built.camo = Camo(pictures.maps, animation, settings.scale if settings.scale is not None else 1.0)
        except ConversionError as error:
            built.error = str(error)
            return built
        if settings.name:
            built.name = settings.name
        if animation.moves:
            built.name += " (moving)"
            built.notes.append(animation.describe())
        if camo_set.unused:
            built.notes.append("not used by the camo pass: " + ", ".join(sorted(camo_set.unused)))
        return built

    def _read_pictures(self, camo_set: CamoSet, built: BuiltCamo) -> CamoPictures:
        """Every map of the camo. A colour map can be an animated .gif: then it is one map a frame."""
        pictures = CamoPictures()
        for kind in sorted(camo_set.files):
            file = camo_set.files[kind]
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

    def _make_sure_of_a_colour_map(self, pictures: CamoPictures, built: BuiltCamo) -> None:
        """The game multiplies the gun by the colour map over its mean colour, so a black or missing colour map
        would turn the gun black. Some Black Ops camos keep their pattern in the specular map instead (105 of the
        650 sets of one real pack): then that pattern is taken as the colour map."""
        if not pictures.has_pattern_maps:
            raise ConversionError("no colour or specular map could be read")
        colour = [camo_map.picture for camo_map in pictures.of_kind(CamoMap.COLOUR)]
        if colour and (self._may_be_black or not self._is_black(colour)):
            return
        what = "a black colour map" if colour else "no colour map"
        specular = pictures.of_kind(CamoMap.SPECULAR)
        if not specular:
            raise ConversionError(what + " and no specular map")
        if not PictureColours(specular[0].picture).has_pattern:
            raise ConversionError(what + " and a specular map without a pattern")
        built.notes.append(what + ": its specular map's pattern is used as its colour map")
        pictures.replace_colour([specular[0].picture])
        pictures.frames_per_second = 0.0

    @staticmethod
    def _is_black(frames: List[Picture]) -> bool:
        """A flip book may well have black frames in it, so it is judged by the mean of them all, as the game does."""
        if len(frames) == 1:
            return PictureColours(frames[0]).is_black
        return max(FullSizeMean().of(frames)) < PictureColours.DARKEST_MEAN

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
        crawl = settings.crawl
        if crawl is None:
            crawl = self.CRAWL_WHEN_ONLY_THE_NAME_SAYS if camo_set.name_says_crawl else (0.0, 0.0)
        frame_count = len(pictures.of_kind(CamoMap.COLOUR))
        if frame_count < 2:
            return CamoAnimation(crawl[0], crawl[1])
        frames_per_second = (settings.frames_per_second or pictures.frames_per_second
                             or self.FRAMES_PER_SECOND_WHEN_NOT_GIVEN)
        return CamoAnimation(crawl[0], crawl[1], frame_count, frames_per_second)
