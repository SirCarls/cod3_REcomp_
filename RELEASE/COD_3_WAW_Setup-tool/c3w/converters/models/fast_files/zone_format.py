"""What differs between the fast files of the games this tool reads. They all come from one family, so one reader does
for all; only the sizes and places in tables/fast_files.json are different.

The names of the structures' parts follow OpenAssetTools' description of the format. The numbers of World at War and
Black Ops were worked out from the games' own files and checked by reading all their first-person arms with them
(2026-11 and 2026-12). Those of Call of Duty 4 and Modern Warfare 2 and 3 follow that description and were checked by
reading arms and guns out of 20 of the games' own files (2026-12-22)."""
from __future__ import annotations

import copy
import struct
from functools import lru_cache
from typing import List, Optional, Type

from ...byte_stream import ByteStream
from ...format_tables import FormatTables
from .file_head import FileHead, FileHeads
from .memory_blocks import MemoryBlocks
from .packed_numbers import PackedNumbers
from .struct_layout import StructLayout


class ZoneFormat:
    """The structures of one game's zones.

    Some fields need a word. model: joint_parts are the pointers to the joints' names, parents, turns, places, kinds and
    rest pose; near_surfaces says how many surfaces the model has up close, and the first of them; distances are its
    surfaces for each distance: how many, and where they are. picture_row: word says what the picture is for
    (PictureRowName), kind is the game's number for colours, normals, shine and so on.

    What stands for a picture (image) differs most. On a PC its pixels follow with a head of their own (pixel_head). On
    an Xbox 360 the image says itself how many bytes there are and how the graphics chip reads them: texture has the
    chip's six numbers (TextureHead). In the older games these stand in a second structure behind it (chip_head, then
    chip_texture), and most pixels come at the end of the zone (comes_late); Modern Warfare 2 keeps larger versions in
    parts outside of the zone (is_in_parts, larger; see FileHead.picture_parts)."""
    PC, XBOX_360 = "PC", "Xbox 360"
    BYTE_ORDERS = {"lowest first": ByteStream.LOWEST_BYTE_FIRST, "highest first": ByteStream.HIGHEST_BYTE_FIRST}

    def __init__(self, game: str, version: int, blocks: MemoryBlocks, model: StructLayout, surface: StructLayout,
                 material: StructLayout, picture_row: StructLayout, image: StructLayout,
                 pixel_head: Optional[StructLayout] = None, chip_head: Optional[StructLayout] = None,
                 chip_texture: Optional[StructLayout] = None, surface_set: Optional[StructLayout] = None,
                 joint_place_bytes: int = 16, file_head: Type[FileHead] = FileHead,
                 byte_order: str = ByteStream.LOWEST_BYTE_FIRST, pointer_bytes: int = 4, system: str = PC,
                 title_number: str = "", directions: str = "bytes") -> None:
        self.game = game
        self.system = system          # the PC or the console that the files are for
        self.title_number = title_number      # Microsoft's number of the game, for the Xbox 360's
        self.version = version        # the number in a fast file's head that says which game it is of
        self.blocks = blocks
        self.model = model
        self.surface = surface
        self.material = material
        self.picture_row = picture_row  # one of a material's pictures
        self.image = image
        self.pixel_head = pixel_head
        self.chip_head = chip_head
        self.chip_texture = chip_texture
        self.surface_set = surface_set  # the surfaces for one distance, in the games that keep these apart
        self.joint_place_bytes = joint_place_bytes
        self.file_head = file_head    # what stands before the packed part of a file
        self.direction = PackedNumbers.direction_in(directions)      # from a surface's number for one
        self.byte_order = byte_order
        self.pointer_bytes = pointer_bytes   # 4 or 8

    @property
    def pointer(self) -> str:
        """A pointer, as struct writes it."""
        return "Q" if self.pointer_bytes == 8 else "I"

    @property
    def full_name(self) -> str:
        """ "World at War", "World at War for the Xbox 360" """
        return self.game if self.system == self.PC else f"{self.game} for the {self.system}"

    @property
    def is_of_a_console(self) -> bool:
        """Whether its pictures are kept as the Xbox 360's graphics chip reads them."""
        return self.image.has("texture") or self.chip_texture is not None

    @property
    def version_bytes(self) -> bytes:
        """The version as a file's head has it."""
        return struct.pack(self.byte_order + "I", self.version)

    @classmethod
    def from_table(cls, row: dict) -> "ZoneFormat":
        """One game of tables/fast_files.json."""
        structures = {name: StructLayout.from_table(layout) for name, layout in row["structures"].items()}
        return cls(row["game"], row["version"], MemoryBlocks(**row["blocks"]), **structures,
                   joint_place_bytes=row["joint_place_bytes"], file_head=FileHeads.KINDS[row["file_head"]],
                   byte_order=cls.BYTE_ORDERS[row["byte_order"]], pointer_bytes=row["pointer_bytes"],
                   system=row["system"], title_number=row.get("title_number", ""), directions=row["directions"])

    def for_version(self, version_bytes: bytes) -> "ZoneFormat":
        """The same layout for files with another number in their head."""
        same = copy.copy(self)
        (same.version,) = struct.unpack(self.byte_order + "I", version_bytes)
        return same


class ZoneFormats:
    """All layouts that this tool knows."""

    @classmethod
    @lru_cache(maxsize=None)
    def all(cls) -> List[ZoneFormat]:
        return [ZoneFormat.from_table(row) for row in FormatTables.read("fast_files")["games"]]

    @classmethod
    def with_version(cls, version_bytes: bytes) -> Optional[ZoneFormat]:
        """version_bytes: the four bytes of a file's head."""
        return next((form for form in cls.all() if form.version_bytes == version_bytes), None)

    @classmethod
    def of_game(cls, game: str, system: str = ZoneFormat.PC) -> ZoneFormat:
        return next(form for form in cls.all() if (form.game, form.system) == (game, system))
