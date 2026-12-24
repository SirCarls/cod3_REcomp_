"""The .c3camo file: one camo as Call of Duty 3 reads it (recomp/src/game/camo/camo_file.cpp keeps the same rules).

Little endian. Three parts:

  header, 64 bytes (80 in version 4, 112 in version 5)
     0  "C3CAMO1" and a zero byte
     8  u32 version (see below)        12  u32 header bytes
    16  u32 rows in the table          20  u32 0
    24  f32 crawl u, f32 crawl v       (pattern widths a second; 0 = still)
    32  f32 scale                      (pattern repeats across the gun's own texture)
    36  f32 flip book frames a second  (version 3; 0 without a flip book)
    40  u32 data bytes                 44  u32 checksum (CRC-32) of the data
    48  u32 flip book frame count      (version 3; 0 without a flip book, else 2 to 128)
    52  u32 the colour map's mean red (low 16 bits) and green (high 16 bits), 0 to 65535 each   (version 3)
    56  u32 its mean blue (low 16 bits)                                                          (version 3)
    60  u32 checksum of bytes 0 to 59 and of everything from byte 64 to the table's end
    64  f32 crawl u, f32 crawl v of the glow's first copy, 72 the same of its second copy          (version 4)
    80  4 x red, green, blue, 255      a finish's four colours   (version 5; all zero when the pattern has its own)
    96  u32 1 when the pattern says where which of the four colours goes, else 0                 (version 5)
   100  f32 metal, 104 f32 blur, 0 to 1 each; 108  u32 0                                         (version 5)
  table, 32 bytes for each row: a map, or one frame of a flip book
        u32 kind (1 colour, 2 specular, 3 environment, 4 glow), u32 pixel format, u32 width, u32 height,
        u32 level count, u32 offset in the data, u32 bytes, u32 frame number (0 unless a flip book's colour frame)
  data  each row's levels, the full-size one first, with no gaps

A flip book's frames are its colour rows, numbered 0 and up in the file's order and all the same size and format.
Fields a version does not have are zero.

What the maps hold is what Black Ops keeps in the pictures of its camos, and the game draws them as Black Ops does:

  colour       red, green, blue: what the light falls on. Alpha: with a glow, 1 where the colour covers it and 0 where
               the glow shows through; without one it has no meaning.
  specular     red, green, blue: the colour of what the camo reflects. Alpha: how blurred, from 0 for a mirror to 1
               for an even shine. Black Ops' own gold camo is black in its colour map and gold only here.
  environment  red, green, blue: how much of that shine shows. Alpha: how much light reaches the colour map.
  glow         red, green, blue: light of its own.

The version is the lowest that can hold the camo, so camos an older game build can show keep working there:
  1  BC1, BC2, BC3 or RGBA8 maps up to 4096 a side and 16 MB for the full-size level, in a file of at most
     64 MB; crawl only
  2  the same, with a BC7 map
  3  a flip book, or a map above those sizes (up to SafetyLimits); carries the colour map's mean
  4  the same, with a glow
  5  a pattern with a finish, which is a weapon finish of Counter-Strike: what the numbers mean is told in
     pictures/finish.py. It can't have a glow, a shine or a flip book. It carries no mean (zeros), for only builds of
     the game that read no version 5 need one.
"""
from __future__ import annotations

import struct
import zlib
from typing import List, Optional, Tuple

from ..pictures import pixel_format
from .camo_animation import CamoAnimation, GlowCrawl
from ..errors import ConversionError
from ..pictures.finish import Finish
from ..pictures.full_size_mean import FullSizeMean
from ..pictures.picture import Picture
from ..pictures.picture_colours import PictureColours
from ..pictures.pixel_format import full_level_count
from ..safety_limits import SafetyLimits


class CamoMap:
    """One map of a camo: what it is for, and its picture."""
    COLOUR, SPECULAR, ENVIRONMENT, GLOW = 1, 2, 3, 4
    KIND_NAMES = {COLOUR: "colour", SPECULAR: "specular", ENVIRONMENT: "environment", GLOW: "glow"}
    KIND_LETTERS = {COLOUR: "c", SPECULAR: "s", ENVIRONMENT: "e", GLOW: "g"}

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

    @property
    def looks(self) -> Picture:
        """The picture that shows best what it looks like: its colours, or its shine when they are black, as gold's."""
        colour, shine = self.colour_frames[0], self.map_of(CamoMap.SPECULAR)
        return shine.picture if shine is not None and PictureColours(colour).is_black else colour

    @property
    def finish(self) -> Optional[Finish]:
        """How its pattern is put on the gun; None for a camo that simply shows its pictures."""
        return self.colour_frames[0].finish

    def map_of(self, kind: int):
        return next((camo_map for camo_map in self.maps if camo_map.kind == kind), None)

    def _check_maps(self) -> None:
        colours = [camo_map for camo_map in self.maps if camo_map.kind == CamoMap.COLOUR]
        others = [camo_map for camo_map in self.maps if camo_map.kind != CamoMap.COLOUR]
        if not self.maps or len({camo_map.kind for camo_map in others}) != len(others):
            raise ConversionError("a camo has 1 to 4 maps of different kinds")
        if (self.map_of(CamoMap.GLOW) is None) != (self.animation.glow is None):
            raise ConversionError("a glow's picture and its speeds belong together")
        if any(camo_map.frame != 0 for camo_map in others):
            raise ConversionError("a frame number on a map that has none")
        if self.animation.is_flip_book:
            if len(colours) != self.animation.frame_count:
                raise ConversionError("a wrong number of frames")
        elif len(colours) > 1:
            raise ConversionError("a camo has 1 to 4 maps of different kinds")
        if [camo_map.frame for camo_map in colours] != list(range(len(colours))):
            raise ConversionError("its frames are out of order")
        if len(self.maps) > 1 and any(camo_map.picture.finish is not None for camo_map in self.maps):
            raise ConversionError("a pattern with a finish has nothing beside it")
        for camo_map in colours[1:]:
            if self._shape(camo_map.picture) != self._shape(colours[0].picture):
                raise ConversionError("its frames are not all alike")

    @staticmethod
    def _shape(picture: Picture):
        return picture.pixel_format, picture.width, picture.height, len(picture.levels)


class CamoFile:
    """Writes and reads a .c3camo file: one camo as Call of Duty 3 loads it."""
    MAGIC = b"C3CAMO1\0"
    ENDING = ".c3camo"
    HEADER_BYTES, GLOW_CRAWL_BYTES, TABLE_ROW_BYTES = 64, 16, 32
    FINISH = struct.Struct("<16BI2fI")
    FIRST_VERSION, BC7_VERSION, LARGE_VERSION, GLOW_VERSION, FINISH_VERSION = 1, 2, 3, 4, 5
    NEWEST_VERSION = FINISH_VERSION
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
        mean_red_green, mean_blue = self._packed_mean(camo) if self._has_a_mean(version) else (0, 0)
        header = self.MAGIC + struct.pack(
            "<4I4f2I3I", version, self._header_bytes(version), len(camo.maps), 0,
            animation.crawl_u, animation.crawl_v, camo.scale, animation.frames_per_second,
            len(data), zlib.crc32(data) & 0xFFFFFFFF,
            animation.frame_count if animation.is_flip_book else 0, mean_red_green, mean_blue)
        after_the_checksum = table
        if version >= self.GLOW_VERSION:
            speeds = animation.glow.speeds if animation.glow is not None else (0.0,) * 4
            finish = self._packed_finish(camo.finish) if version >= self.FINISH_VERSION else b""
            after_the_checksum = struct.pack("<4f", *speeds) + finish + table
        checksum = zlib.crc32(header + after_the_checksum) & 0xFFFFFFFF
        whole = header + struct.pack("<I", checksum) + after_the_checksum + data
        if len(whole) > SafetyLimits.LARGEST_CAMO_FILE_BYTES:
            raise ConversionError(f"the camo is over {SafetyLimits.LARGEST_CAMO_FILE_BYTES >> 20} MB")
        return whole

    @classmethod
    def would_be_the_same(cls, one: Camo, other: Camo) -> bool:
        """Whether write() would give the same bytes for both, without making them: a large camo takes seconds."""
        return (len(one.maps) == len(other.maps) and cls._numbers(one) == cls._numbers(other)
                and all(cls._is_the_same_map(*maps) for maps in zip(one.maps, other.maps)))

    @staticmethod
    def _numbers(camo: Camo) -> bytes:
        """How it moves and how large it is drawn, as exact as the file has it."""
        moves, glow = camo.animation, camo.animation.glow
        numbers = struct.pack("<I4f", moves.frame_count if moves.is_flip_book else 0, moves.crawl_u, moves.crawl_v,
                              camo.scale, moves.frames_per_second)
        return (numbers + (struct.pack("<4f", *glow.speeds) if glow is not None else b"")
                + (CamoFile._packed_finish(camo.finish) if camo.finish is not None else b""))

    @staticmethod
    def _is_the_same_map(one: CamoMap, other: CamoMap) -> bool:
        first, second = one.picture, other.picture
        return ((one.kind, one.frame, first.pixel_format.number, first.width, first.height)
                == (other.kind, other.frame, second.pixel_format.number, second.width, second.height)
                and first.levels == second.levels)

    @classmethod
    def _header_bytes(cls, version: int) -> int:
        return (cls.HEADER_BYTES + (cls.GLOW_CRAWL_BYTES if version >= cls.GLOW_VERSION else 0)
                + (cls.FINISH.size if version >= cls.FINISH_VERSION else 0))

    @classmethod
    def _has_a_mean(cls, version: int) -> bool:
        return cls.LARGE_VERSION <= version < cls.FINISH_VERSION

    @classmethod
    def _packed_finish(cls, finish: Finish) -> bytes:
        colours = [number for colour in finish.colours for number in (*colour, 255)] if finish.colours else [0] * 16
        return cls.FINISH.pack(*colours, 1 if finish.colours else 0, finish.metal, finish.blur, 0)

    @classmethod
    def _read_finish(cls, data: bytes) -> Finish:
        *numbers, mixes, metal, blur, unused = cls.FINISH.unpack_from(data, cls.HEADER_BYTES + cls.GLOW_CRAWL_BYTES)
        if mixes > 1 or unused or any(solid != (255 if mixes else 0) for solid in numbers[3::4]):
            raise ConversionError("a camo file of another version")
        if not (0.0 <= metal <= 1.0 and 0.0 <= blur <= 1.0):         # also for "not a number"
            raise ConversionError("a finish out of range")
        return Finish([tuple(numbers[at:at + 3]) for at in range(0, 16, 4)] if mixes else None, metal, blur)

    @staticmethod
    def _packed_mean(camo: Camo):
        """The colour map's mean colour as the header's two numbers."""
        red, green, blue = (round(65535 * channel) for channel in FullSizeMean().of(camo.colour_frames))
        return red | green << 16, blue

    def version_for(self, camo: Camo) -> int:
        """The lowest file version that can hold this camo."""
        if camo.finish is not None:
            return self.FINISH_VERSION
        if camo.map_of(CamoMap.GLOW) is not None:
            return self.GLOW_VERSION
        file_bytes = (self.HEADER_BYTES + self.TABLE_ROW_BYTES * len(camo.maps) +
                      sum(camo_map.picture.stored_bytes for camo_map in camo.maps))
        if (camo.animation.is_flip_book or file_bytes > self.OLD_LARGEST_FILE_BYTES or
                any(self._over_old_limits(camo_map.picture) for camo_map in camo.maps)):
            return self.LARGE_VERSION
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
        if version > self.NEWEST_VERSION:
            raise ConversionError("a newer camo format")
        if version < self.FIRST_VERSION or header_bytes != self._header_bytes(version) or flags != 0:
            raise ConversionError("a camo file of another version")
        is_old = version < self.LARGE_VERSION
        if is_old and (frame_count or mean_red_green or mean_blue):
            raise ConversionError("a camo file of another version")
        if version >= self.FINISH_VERSION and (frame_count or frames_per_second or mean_red_green or mean_blue):
            raise ConversionError("a camo file of another version")
        if mean_blue >> 16:
            raise ConversionError("a camo file of another version")
        if is_old and len(data) > self.OLD_LARGEST_FILE_BYTES:
            raise ConversionError("a camo file over the limits of its file version")
        if frame_count == 1 or frame_count > SafetyLimits.MOST_FRAMES:
            raise ConversionError("a wrong number of frames")
        if not 1 <= row_count <= self._most_rows(version, frame_count):
            raise ConversionError("a wrong map count")
        table_end = header_bytes + self.TABLE_ROW_BYTES * row_count
        if len(data) < table_end:
            raise ConversionError("cut off in its table")
        if zlib.crc32(data[:60] + data[self.HEADER_BYTES:table_end]) & 0xFFFFFFFF != header_checksum:
            raise ConversionError("its header checksum is wrong")
        if len(data) - table_end != data_bytes:
            raise ConversionError("its size doesn't match its header")
        glow = None
        if version >= self.FINISH_VERSION and any(data[self.HEADER_BYTES:self.HEADER_BYTES + self.GLOW_CRAWL_BYTES]):
            raise ConversionError("a camo file of another version")
        if version == self.GLOW_VERSION:
            speeds = struct.unpack_from("<4f", data, self.HEADER_BYTES)
            glow = GlowCrawl(speeds[:2], speeds[2:])
        # The place of the frame speed is not read in versions 1 and 2, as in the game.
        animation = CamoAnimation(crawl_u, crawl_v, frame_count, 0.0 if is_old else frames_per_second, glow)

        maps = self._read_rows(data, version, row_count, table_end, data_bytes)
        self._check_frame_numbers(maps, animation)
        if check_data and zlib.crc32(data[table_end:]) & 0xFFFFFFFF != data_checksum:
            raise ConversionError("its data checksum is wrong")
        stored_mean = None
        if self._has_a_mean(version):
            stored_mean = ((mean_red_green & 0xFFFF) / 65535.0, (mean_red_green >> 16) / 65535.0,
                           (mean_blue & 0xFFFF) / 65535.0)
        if version >= self.FINISH_VERSION:
            maps[0].picture.finish = self._read_finish(data)
        return Camo(maps, animation, scale, stored_mean)

    @classmethod
    def _most_rows(cls, version: int, frame_count: int) -> int:
        """The colour map (every frame of a flip book), a specular and an environment map, and a glow. A pattern with a
        finish has nothing beside it."""
        if version >= cls.FINISH_VERSION:
            return 1
        return (3 if version >= cls.GLOW_VERSION else 2) + max(1, frame_count)

    def _read_rows(self, data: bytes, version: int, row_count: int, table_end: int, data_bytes: int) -> List[CamoMap]:
        maps, expected_offset = [], 0
        for row in range(row_count):
            kind, format_number, width, height, level_count, offset, size, frame = struct.unpack_from(
                "<8I", data, table_end - self.TABLE_ROW_BYTES * (row_count - row))
            stored_format = pixel_format.BY_NUMBER.get(format_number)
            if stored_format is None or kind not in CamoMap.KIND_NAMES:
                raise ConversionError("a map of an unknown kind or format")
            if kind == CamoMap.GLOW and version < self.GLOW_VERSION:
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
            if version < self.LARGE_VERSION and self._over_old_limits(picture):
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
