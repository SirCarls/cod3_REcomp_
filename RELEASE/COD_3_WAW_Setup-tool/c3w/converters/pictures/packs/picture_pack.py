"""Reads an .ipak: the packs that Black Ops II keeps the pixels of its pictures in. Nothing in them is locked.

Layout, with OpenAssetTools' description as the source and checked on the game's own packs:
- head: "KAPI", version 0x50000, the file's size, the count of sections (four 32-bit numbers, lowest byte first);
- a row for each section: its kind (1: the list, 2: the data), where it starts, its bytes, its count of things;
- the list: for each picture a number made of its pixels, one made of its name, where it starts in the data, its bytes;
- a picture's data, which starts at a multiple of 128: blocks, each with a head of 128 bytes. The head's first number
  says how many parts follow (highest byte) and where their bytes belong in the whole; then a number for each part, up
  to 31, with its bytes and in the highest byte 0 (as it is), 1 (packed, LzoBlock) or anything else (to be skipped).
What comes out is a whole .iwi file. The names themselves are nowhere in a pack: who asks has to know them."""
from __future__ import annotations

import struct
from pathlib import Path
from typing import BinaryIO, Dict, List, NamedTuple, Tuple

from ...errors import ConversionError
from ...safety_limits import SafetyLimits
from .lzo_block import LzoBlock


class PlaceInPack(NamedTuple):
    """Where the bytes of one picture are in its pack."""
    start: int                                        # in the file
    size: int


class PicturePack:
    """One pack: which pictures it has, and the bytes of one."""
    ENDING = ".ipak"
    MAGIC, VERSION = b"KAPI", 0x50000
    ROW = struct.Struct("<4I")                        # the head, a section, a picture in the list: each four numbers
    LIST, DATA = 1, 2
    MOST_SECTIONS, MOST_PICTURES = 16, 1 << 20        # the largest seen has 4 sections
    BLOCK, MOST_PARTS = struct.Struct("<32I"), 31
    LOW_BITS = 0xFFFFFF
    AS_IT_IS, PACKED = 0, 1
    LARGEST_PART = 1 << 16                            # unpacked; the game's own are half of that

    def __init__(self, path: Path) -> None:
        self.path = path
        self._places: Dict[int, PlaceInPack] = {}
        with open(path, "rb") as file:
            sections = self._sections(file)
            data_start, data_size, _count = sections[self.DATA]
            list_start, list_size, count = sections[self.LIST]
            if count > self.MOST_PICTURES or list_size < count * self.ROW.size:
                raise ConversionError("a pack with a list that can't be right")
            for _pixels, name, start, size in self.ROW.iter_unpack(self._read(file, list_start, count * self.ROW.size)):
                if start + size <= data_size and size <= SafetyLimits.LARGEST_MAP_BYTES:
                    self._places[name] = PlaceInPack(data_start + start, size)

    def _sections(self, file: BinaryIO) -> Dict[int, Tuple[int, int, int]]:
        head = self._read(file, 0, self.ROW.size)
        _magic, version, _size, count = self.ROW.unpack(head)
        if not head.startswith(self.MAGIC) or version != self.VERSION:
            raise ConversionError("not a picture pack of Black Ops II for the PC")
        rows = self.ROW.iter_unpack(self._read(file, self.ROW.size, min(count, self.MOST_SECTIONS) * self.ROW.size))
        sections = {kind: (start, size, things) for kind, start, size, things in rows}
        if not {self.LIST, self.DATA} <= sections.keys():
            raise ConversionError("a pack without its list or its data")
        return sections

    @staticmethod
    def _read(file: BinaryIO, start: int, count: int) -> bytes:
        file.seek(start)
        data = file.read(count)
        if len(data) != count:
            raise ConversionError("a pack that is cut short")
        return data

    @staticmethod
    def number_of(name: str) -> int:
        """The number that stands for a name in the list. Capital letters count as small ones."""
        number = 0
        for letter in name.encode("latin-1", "replace"):
            number = ((letter | 0x20) ^ (33 * number)) & 0xFFFFFFFF
        return number

    def __contains__(self, name: str) -> bool:
        return self.number_of(name) in self._places

    def read(self, name: str) -> bytes:
        """The picture's .iwi file. Its name has to be in the pack."""
        place = self._places[self.number_of(name)]
        with open(self.path, "rb") as file:
            data = self._read(file, place.start, place.size)
        whole: List[bytes] = []
        at = length = 0
        while at + self.BLOCK.size <= len(data):
            belongs_at, *parts = self.BLOCK.unpack_from(data, at)
            at += self.BLOCK.size
            if belongs_at >> 24 > self.MOST_PARTS:
                raise ConversionError("a damaged block in its pack")
            fits = belongs_at & self.LOW_BITS == length & self.LOW_BITS
            for part in parts[:belongs_at >> 24]:
                kind, size = part >> 24, part & self.LOW_BITS
                if kind in (self.AS_IT_IS, self.PACKED):
                    if not fits or at + size > len(data):
                        raise ConversionError("a damaged block in its pack")
                    piece = data[at:at + size]
                    whole.append(LzoBlock.unpack(piece, self.LARGEST_PART) if kind == self.PACKED else piece)
                    length += len(whole[-1])
                    if length > SafetyLimits.LARGEST_MAP_BYTES:
                        raise ConversionError("a picture larger than any of the game's")
                at += size
            at += -at % self.BLOCK.size
        return b"".join(whole)
