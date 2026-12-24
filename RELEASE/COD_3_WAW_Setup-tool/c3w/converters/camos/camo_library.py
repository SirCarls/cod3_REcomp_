"""The game's camo folder (<game folder>/data/cod3/camos): the .c3camo files and the list of them."""
from __future__ import annotations

import re
import zlib
from pathlib import Path
from typing import Dict, List, Optional, Sequence

from ..asset_library import AssetLibrary
from ..errors import ConversionError
from .camo_file import Camo, CamoFile, CamoMap


class AlreadyThere(ConversionError):
    """The game has the very same camo from somewhere else."""


class CamoLibrary(AssetLibrary):
    """The game's folder of camos and the list of them; knows a camo it has already by its check sum."""
    FOLDER_PARTS = ("data", "cod3", "camos")
    INDEX_HEADING = "# camos made from the player's own files: id, name, maps (c s e g), size, crc32, movement\n"
    ID_PATTERN = re.compile(r"camo_[0-9a-f]{12}")

    def __init__(self, folder: Path) -> None:
        self._ids_with: Dict[str, List[str]] = {}      # checksum -> camos that have or had it, to find twins quickly
        super().__init__(folder)

    def read_again(self) -> None:
        self._ids_with.clear()
        super().read_again()

    def _put_row(self, camo_id: str, row: str) -> None:
        super()._put_row(camo_id, row)
        self._ids_with.setdefault(self._check_sum_in(row), []).append(camo_id)

    @staticmethod
    def _check_sum_in(row: str) -> str:
        return (row.split("\t") + [""] * 5)[4]

    def files_of(self, camo_id: str) -> List[Path]:
        return [self.folder / (camo_id + CamoFile.ENDING)]

    def _about(self, columns: Sequence[str]) -> str:
        """Its size. That a camo moves already stands in its name (CamoBuilder)."""
        _kinds, size = (*columns, "", "")[:2]
        return size.replace("x", " x ")

    def store(self, camo_id: str, name: str, camo: Camo, beside: Optional["CamoLibrary"] = None) -> int:
        """Writes one camo and lists it. Returns the file's size. The file is read back by the game's rules first.
        Raises AlreadyThere when another id has the same bytes, here or in the library `beside`: packs copy camos from
        each other and from the games."""
        self._check_id(camo_id)
        camo_file = CamoFile()
        data = camo_file.write(camo)
        camo_file.read(data)
        check_sum = f"{zlib.crc32(data) & 0xFFFFFFFF:08x}"
        twin = (self._twin_of(camo_id, data, check_sum)
                or (beside._twin_of(camo_id, data, check_sum) if beside is not None else ""))
        if twin:
            raise AlreadyThere(f"the same as {twin}")
        self._check_room(len(data))
        self.write_whole(self.files_of(camo_id)[0], data)
        largest = max((camo_map.picture for camo_map in camo.maps), key=lambda p: p.width * p.height)
        # One letter for each kind of map it has; a flip book's frames are all its colour map.
        kinds = "".join(dict.fromkeys(CamoMap.KIND_LETTERS[camo_map.kind] for camo_map in camo.maps))
        self._list(camo_id, name, kinds, f"{largest.width}x{largest.height}",
                   check_sum, camo.animation.describe())
        return len(data)

    def _twin_of(self, camo_id: str, data: bytes, check_sum: str) -> str:
        """The name of a camo with these bytes and another id; "" when there is none."""
        for other_id in self._ids_with.get(check_sum, ()):
            row = self._rows.get(other_id, "")
            if other_id != camo_id and self._check_sum_in(row) == check_sum:
                (file,) = self.files_of(other_id)
                if file.is_file() and file.stat().st_size == len(data) and file.read_bytes() == data:
                    return row.split("\t")[1]
        return ""
