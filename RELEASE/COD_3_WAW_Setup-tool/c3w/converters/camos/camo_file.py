"""The .c3camo file: one camo as Call of Duty 3 reads it (recomp/src/game/camo/camo_file.cpp keeps the same rules).

Little endian. Three parts:

  header, 64 bytes
     0  "C3CAMO1" and a zero byte
     8  u32 version (see below)        12  u32 header bytes (64)
    16  u32 rows in the table          20  u32 0
    24  f32 crawl u, f32 crawl v       (pattern widths a second; 0 = still)
    32  f32 scale                      (pattern repeats across the gun's own texture)
    36  f32 flip book frames a second  (version 3; 0 without a flip book)
    40  u32 data bytes                 44  u32 checksum (CRC-32) of the data
    48  u32 flip book frame count      (version 3; 0 without a flip book, else 2 to 128)
    52  u32 the colour map's mean red (low 16 bits) and green (high 16 bits), 0 to 65535 each   (version 3)
    56  u32 its mean blue (low 16 bits)                                                          (version 3)
    60  u32 checksum of bytes 0 to 59 and the table
  table, 32 bytes for each row: a map, or one frame of a flip book
        u32 kind (1 colour, 2 specular, 3 environment), u32 pixel format, u32 width, u32 height,
        u32 level count, u32 offset in the data, u32 bytes, u32 frame number (0 unless a flip book's colour frame)
  data  each row's levels, the full-size one first, with no gaps

A flip book's frames are its colour rows, numbered 0 and up in the file's order and all the same size and format.
Fields a version does not have are zero.

The version is the lowest that can hold the camo, so camos an older game build can show keep working there:
  1  BC1, BC2, BC3 or RGBA8 maps up to 4096 a side and 16 MB for the full-size level, in a file of at most
     64 MB; crawl only
  2  the same, with a BC7 map
  3  anything more: a flip book, or a map above those sizes (up to SafetyLimits); carries the colour map's mean
"""
from __future__ import annotations

import struct
import zlib
from typing import List, Optional, Tuple

from ..pictures import pixel_format
from .camo_animation import CamoAnimation
from ..errors import ConversionError
from ..pictures.full_size_mean import FullSizeMean
from ..pictures.picture import Picture
from ..pictures.picture_colours import PictureColours
from ..pictures.pixel_format import full_level_count
from ..safety_limits import SafetyLimits


class CamoMap:
    """One map of a camo: what it is for, and its picture."""
    COLOUR, SPECULAR, ENVIRONMENT = 1, 2, 3
    KIND_NAMES = {COLOUR: "colour", SPECULAR: "specular", ENVIRONMENT: "environment"}
    KIND_LETTERS = {COLOUR: "c", SPECULAR: "s", ENVIRONMENT: "e"}

    def __init__(self, kind: int, picture: Picture, frame: int = 0) -> None:
        if kind not in self.KIND_NAMES:
            raise ConversionError("a map of an unknown kind")
        self.kind = kind
        self.picture = picture
        self.frame = frame        # which frame of a flip book this colour map is; 0 for every other map


class Camo:
    """A whole camo: its maps, how it moves, and how often the pattern repeats across the gun.

    A flip book has one colour map for each frame (CamoMap.frame 0 and up), all the same size and format."""
    SMALLEST_SCALE, LARGEST_SCALE = 1.0 / 16.0, 64.0

    def __init__(self, maps: List[CamoMap], animation: CamoAnimation = None, scale: float = 1.0,
                 stored_mean: Optional[Tuple[float, float, float]] = None) -> None:
        self.maps = sorted(maps, key=lambda camo_map: (camo_map.kind, camo_map.frame))
        self.animation = animation or CamoAnimation()
        self.scale = float(scale)
        self.stored_mean = stored_mean      # the colour map's mean as a version 3 file carried it; None otherwise
        self._check_maps()
        if not self.SMALLEST_SCALE <= self.scale <= self.LARGEST_SCALE:     # also false for "not a number"
            raise ConversionError("a scale out of range")

    @property
    def colour_frames(self) -> List[Picture]:
        """The colour map's pictures: one, or a flip book's frames in order."""
        return [camo_map.picture for camo_map in self.maps if camo_map.kind == CamoMap.COLOUR]

    def check_it_can_be_worn(self) -> None:
        """The game weighs a gun's camo by the mean of its colour map, so it takes none that is black. (A picture that
        is shown as it is, such as a glove's, may be as dark as it likes.)"""
        if self.stored_mean is not None and max(self.stored_mean) < PictureColours.DARKEST_MEAN:
            raise ConversionError("its colour map is black")

    def map_of(self, kind: int):
        return next((camo_map for camo_map in self.maps if camo_map.kind == kind), None)

    def _check_maps(self) -> None:
        colours = [camo_map for camo_map in self.maps if camo_map.kind == CamoMap.COLOUR]
        others = [camo_map for camo_map in self.maps if camo_map.kind != CamoMap.COLOUR]
        if not self.maps or len({camo_map.kind for camo_map in others}) != len(others):
            raise ConversionError("a camo has 1 to 3 maps of different kinds")
        if any(camo_map.frame != 0 for camo_map in others):
            raise ConversionError("a frame number on a map that has none")
        if self.animation.is_flip_book:
            if len(colours) != self.animation.frame_count:
                raise ConversionError("a wrong number of frames")
        elif len(colours) > 1:
            raise ConversionError("a camo has 1 to 3 maps of different kinds")
        if [camo_map.frame for camo_map in colours] != list(range(len(colours))):
            raise ConversionError("its frames are out of order")
        for camo_map in colours[1:]:
            if self._shape(camo_map.picture) != self._shape(colours[0].picture):
                raise ConversionError("its frames are not all alike")

    @staticmethod
    def _shape(picture: Picture):
        return picture.pixel_format, picture.width, picture.height, len(picture.levels)


class CamoFile:
    MAGIC = b"C3CAMO1\0"
    ENDING = ".c3camo"
    HEADER_BYTES, TABLE_ROW_BYTES = 64, 32
    FIRST_VERSION, BC7_VERSION, NEWEST_VERSION = 1, 2, 3
    # What versions 1 and 2 allow (the game builds before version 3 refuse more).
    OLD_LARGEST_SIDE = 4096
    OLD_LARGEST_LEVEL_BYTES = 16 * 1024 * 1024
    OLD_MOST_LEVELS = 13
    OLD_LARGEST_FILE_BYTES = 64 * 1024 * 1024

    def write(self, camo: Camo) -> bytes:
        """The bytes of a .c3camo file. Raises ConversionError for a camo over the limits."""
        version = self.version_for(camo)
        table, levels, offset = b"", [], 0
        for camo_map in camo.maps:
            picture = camo_map.picture
            table += struct.pack("<8I", camo_map.kind, picture.pixel_format.number, picture.width, picture.height,
                                 len(picture.levels), offset, picture.stored_bytes, camo_map.frame)
            levels.extend(picture.levels)
            offset += picture.stored_bytes
        data = b"".join(levels)
        animation = camo.animation
        newest = version == self.NEWEST_VERSION
        mean_red_green, mean_blue = self._packed_mean(camo) if newest else (0, 0)
        header = self.MAGIC + struct.pack(
            "<4I4f2I3I", version, self.HEADER_BYTES, len(camo.maps), 0,
            animation.crawl_u, animation.crawl_v, camo.scale, animation.frames_per_second if newest else 0.0,
            len(data), zlib.crc32(data) & 0xFFFFFFFF,
            animation.frame_count if animation.is_flip_book else 0, mean_red_green, mean_blue)
        header += struct.pack("<I", zlib.crc32(header + table) & 0xFFFFFFFF)
        whole = header + table + data
        if len(whole) > SafetyLimits.LARGEST_CAMO_FILE_BYTES:
            raise ConversionError(f"the camo is over {SafetyLimits.LARGEST_CAMO_FILE_BYTES >> 20} MB")
        return whole

    @staticmethod
    def _packed_mean(camo: Camo):
        """The colour map's mean colour as the header's two numbers. The game believes a version 3 file's mean
        instead of working it out."""
        red, green, blue = (round(65535 * channel) for channel in FullSizeMean().of(camo.colour_frames))
        return red | green << 16, blue

    def version_for(self, camo: Camo) -> int:
        """The lowest file version that can hold this camo."""
        file_bytes = (self.HEADER_BYTES + self.TABLE_ROW_BYTES * len(camo.maps) +
                      sum(camo_map.picture.stored_bytes for camo_map in camo.maps))
        if (camo.animation.is_flip_book or file_bytes > self.OLD_LARGEST_FILE_BYTES or
                any(self._over_old_limits(camo_map.picture) for camo_map in camo.maps)):
            return self.NEWEST_VERSION
        if any(camo_map.picture.pixel_format is pixel_format.BC7 for camo_map in camo.maps):
            return self.BC7_VERSION
        return self.FIRST_VERSION

    def _over_old_limits(self, picture: Picture) -> bool:
        return (max(picture.width, picture.height) > self.OLD_LARGEST_SIDE or
                len(picture.levels[0]) > self.OLD_LARGEST_LEVEL_BYTES or
                len(picture.levels) > self.OLD_MOST_LEVELS)

    def read(self, data: bytes, check_data: bool = True) -> Camo:
        """A .c3camo file checked by the game's rules (CamoFile::Parse in the game). Raises ConversionError."""
        if len(data) < self.HEADER_BYTES or data[:8] != self.MAGIC:
            raise ConversionError("not a camo file")
        if len(data) > SafetyLimits.LARGEST_CAMO_FILE_BYTES:
            raise ConversionError("a camo file over the size limit")
        version, header_bytes, row_count, flags = struct.unpack_from("<4I", data, 8)
        crawl_u, crawl_v, scale, frames_per_second = struct.unpack_from("<4f", data, 24)
        data_bytes, data_checksum, frame_count, mean_red_green, mean_blue, header_checksum = struct.unpack_from(
            "<6I", data, 40)
        if header_bytes == self.HEADER_BYTES and version > self.NEWEST_VERSION:
            raise ConversionError("a newer camo format")
        if version < self.FIRST_VERSION or header_bytes != self.HEADER_BYTES or flags != 0:
            raise ConversionError("a camo file of another version")
        newest = version == self.NEWEST_VERSION
        if not newest and (frame_count or mean_red_green or mean_blue):
            raise ConversionError("a camo file of another version")
        if mean_blue >> 16:
            raise ConversionError("a camo file of another version")
        if not newest and len(data) > self.OLD_LARGEST_FILE_BYTES:
            raise ConversionError("a camo file over the limits of its file version")
        if frame_count == 1 or frame_count > SafetyLimits.MOST_FRAMES:
            raise ConversionError("a wrong number of frames")
        if not 1 <= row_count <= 2 + max(1, frame_count):
            raise ConversionError("a wrong map count")
        table_end = self.HEADER_BYTES + self.TABLE_ROW_BYTES * row_count
        if len(data) < table_end:
            raise ConversionError("cut off in its table")
        if zlib.crc32(data[:60] + data[self.HEADER_BYTES:table_end]) & 0xFFFFFFFF != header_checksum:
            raise ConversionError("its header checksum is wrong")
        if len(data) - table_end != data_bytes:
            raise ConversionError("its size doesn't match its header")
        # The place of the frame speed is not read in versions 1 and 2, as in the game.
        animation = CamoAnimation(crawl_u, crawl_v, frame_count, frames_per_second if newest else 0.0)

        maps = self._read_rows(data, version, row_count, table_end, data_bytes)
        self._check_frame_numbers(maps, animation)
        if check_data and zlib.crc32(data[table_end:]) & 0xFFFFFFFF != data_checksum:
            raise ConversionError("its data checksum is wrong")
        stored_mean = None
        if newest:
            stored_mean = ((mean_red_green & 0xFFFF) / 65535.0, (mean_red_green >> 16) / 65535.0,
                           (mean_blue & 0xFFFF) / 65535.0)
        return Camo(maps, animation, scale, stored_mean)

    def _read_rows(self, data: bytes, version: int, row_count: int, table_end: int, data_bytes: int) -> List[CamoMap]:
        maps, expected_offset = [], 0
        for row in range(row_count):
            kind, format_number, width, height, level_count, offset, size, frame = struct.unpack_from(
                "<8I", data, self.HEADER_BYTES + self.TABLE_ROW_BYTES * row)
            stored_format = pixel_format.BY_NUMBER.get(format_number)
            if stored_format is None or kind not in CamoMap.KIND_NAMES:
                raise ConversionError("a map of an unknown kind or format")
            if stored_format is pixel_format.BC7 and version < self.BC7_VERSION:
                raise ConversionError("a map of an unknown kind or format")
            if not (1 <= width <= SafetyLimits.LARGEST_SIDE and 1 <= height <= SafetyLimits.LARGEST_SIDE):
                raise ConversionError("a map over the size limit")
            if not 1 <= level_count <= min(SafetyLimits.MOST_LEVELS, full_level_count(width, height)):
                raise ConversionError("a wrong number of levels")
            sizes = stored_format.chain(width, height, level_count)
            chain_bytes = sum(level_size for _, _, level_size in sizes)
            if chain_bytes > SafetyLimits.LARGEST_MAP_BYTES:
                raise ConversionError("a map over the size limit")
            if offset != expected_offset or size != chain_bytes or offset + size > data_bytes:
                raise ConversionError("a map's place in the file is wrong")
            expected_offset += size
            position, levels = table_end + offset, []
            for _, _, level_size in sizes:
                levels.append(data[position:position + level_size])
                position += level_size
            picture = Picture(stored_format, width, height, levels)
            if version < self.NEWEST_VERSION and self._over_old_limits(picture):
                raise ConversionError("a map over the limits of its file version")
            maps.append(CamoMap(kind, picture, frame))
        if expected_offset != data_bytes:
            raise ConversionError("bytes after the last map")
        return maps

    @staticmethod
    def _check_frame_numbers(maps: List[CamoMap], animation: CamoAnimation) -> None:
        """The game's rule: a flip book's colour rows are its frames, numbered 0 and up in the file's order. Every
        other row carries 0. (Camo sorts its maps, so this has to be checked on the rows as they were read.)"""
        colour_rows = 0
        for camo_map in maps:
            if camo_map.kind != CamoMap.COLOUR:
                if camo_map.frame != 0:
                    raise ConversionError("a frame number on a map that has none")
                continue
            if camo_map.frame != (colour_rows if animation.is_flip_book else 0):
                raise ConversionError("its frames are out of order")
            colour_rows += 1
