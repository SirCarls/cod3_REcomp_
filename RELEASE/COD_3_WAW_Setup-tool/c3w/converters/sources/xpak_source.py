"""Camo pictures from a Black Ops III mod folder (core_mod.xpak, zm_mod.xpak, mp_mod.xpak).

A picture in an .xpak can be spread over several records of the same name, each holding some of its levels. This
source joins them into one picture at its full stored size, blocks kept exactly as stored (no decoding, no
shrinking). Only colour maps whose name says "camo" are offered."""
from __future__ import annotations

from pathlib import Path
from typing import Dict, Iterator, List, Optional, Tuple

from ..pictures import pixel_format
from ..errors import ConversionError
from ..format_tables import FormatTables
from ..pictures.frame_sequence import FrameSequence
from ..pictures.picture import Picture
from ..pictures.pixel_format import PixelFormat, full_level_count
from ..safety_limits import SafetyLimits
from .source_file import SourceFile
from .xpak_file import XpakFile, XpakRecord


class XpakPicture(SourceFile):
    """One named picture of an .xpak, with all the records that hold its levels."""
    _TABLE = FormatTables.read("pictures")["xpak"]
    FORMATS: Dict[str, PixelFormat] = {name: pixel_format.BY_NAME[ours] for name, ours in _TABLE["formats"].items()}
    # What a format's name can end in without being another format: how the game reads its numbers.
    FORMAT_ENDINGS = tuple(_TABLE["format_endings"])
    # A BC7 map with more blocks of the reserved (invalid) mode than this share is refused.
    LARGEST_RESERVED_SHARE = 0.01

    def __init__(self, xpak: XpakFile, shown_as: str, records: List[XpakRecord]) -> None:
        super().__init__(f"{shown_as}/{records[0].name}", sum(record.size0 for record in records), lambda: b"")
        self._xpak = xpak
        self._records = records

    def read_frames(self, picture_reader) -> FrameSequence:
        return FrameSequence.still(self._read_picture())

    def _read_picture(self) -> Picture:
        stored_format = self._format_of(self._records[0])
        if stored_format is None or any(self._format_of(record) is not stored_format for record in self._records):
            raise ConversionError(f"format {self._records[0].format_name or '?'} is not read")
        levels_by_size: Dict[Tuple[int, int], bytes] = {}
        notes = []
        for record in self._records:
            try:
                for width, height, level in self._levels_of(record, stored_format):
                    levels_by_size.setdefault((width, height), level)
            except ConversionError as error:
                notes.append(f"record {record.key:016x}: {error}")
        if not levels_by_size:
            raise ConversionError("; ".join(notes) or "no record of it could be read")
        width, height = max(levels_by_size, key=lambda size: size[0] * size[1])
        levels = []
        level_width, level_height = width, height
        while (level_width, level_height) in levels_by_size and len(levels) < SafetyLimits.MOST_LEVELS:
            levels.append(levels_by_size[(level_width, level_height)])
            if level_width == 1 and level_height == 1:
                break
            level_width, level_height = max(1, level_width >> 1), max(1, level_height >> 1)
        if stored_format is pixel_format.BC7:
            self._refuse_many_reserved_blocks(levels[0])
        return Picture(stored_format, width, height, levels, read_as=f"xpak, {self._records[0].format_name}",
                       note="; ".join(notes))

    @classmethod
    def _format_of(cls, record: XpakRecord) -> Optional[PixelFormat]:
        name = record.format_name
        plain = next((name[:-len(ending)] for ending in cls.FORMAT_ENDINGS if name.endswith(ending)), name)
        return cls.FORMATS.get(plain)

    def _levels_of(self, record: XpakRecord, stored_format: PixelFormat):
        """(width, height, bytes) of each level a record holds, largest first. A record holds either the number of
        levels it says or the full chain down to 1 x 1 (mod tools write both)."""
        data = self._xpak.read_entry(record.key)
        if record.offset0 != 0 or len(data) != record.size0:
            raise ConversionError("its bytes don't match its record")
        for count in (record.levels, full_level_count(record.width, record.height)):
            chain = stored_format.chain(record.width, record.height, count)
            if sum(size[2] for size in chain) == len(data):
                position = 0
                for width, height, size in chain:
                    yield width, height, data[position:position + size]
                    position += size
                return
        raise ConversionError("its bytes don't match its format, size and levels")

    def _refuse_many_reserved_blocks(self, level: bytes) -> None:
        blocks = max(1, len(level) // 16)
        reserved = level[0::16].count(0)         # a reserved block starts with a zero byte
        if reserved > self.LARGEST_RESERVED_SHARE * blocks:
            raise ConversionError(f"{reserved} of its {blocks} BC7 blocks are of the reserved mode")


class XpakSource:
    """The camo pictures in the .xpak files of a Black Ops III mod."""
    ENDING = ".xpak"
    COLOUR_MAPS = frozenset(FormatTables.read("pictures")["xpak"]["colour_maps"])       # as a record calls them

    def __init__(self, path: Path, shown_as: str, mod_name: str) -> None:
        self.path = Path(path)
        self.shown_as = shown_as
        self.mod_name = mod_name
        self.refused: List[Tuple[str, str]] = []

    def files(self) -> Iterator[SourceFile]:
        """The colour maps of the mod."""
        try:
            xpak = XpakFile(self.path)
        except ConversionError as error:
            self.refused.append((self.shown_as, str(error)))
            return
        self.refused.extend(xpak.refused)
        records_by_name: Dict[str, List[XpakRecord]] = {}
        for record in xpak.records:
            if record.kind == "image" and record.semantic in self.COLOUR_MAPS:
                records_by_name.setdefault(record.name, []).append(record)
        for name in sorted(records_by_name):
            picture = XpakPicture(xpak, self.shown_as, records_by_name[name])
            picture.known_use = SourceFile.COLOUR
            picture.known_identity = f"bo3/{self.mod_name}/{name}"
            picture.known_name = f"BO3 / {self.mod_name} / {self._shown_name(name)}"
            yield picture

    @staticmethod
    def _shown_name(record_name: str) -> str:
        """Black Ops III names its pictures i_<name>_c: the part between is what the player knows it by."""
        name = record_name[2:] if record_name.startswith("i_") else record_name
        return name[:-2] if name.endswith("_c") else name
