"""The game's camo folder (<game folder>/data/cod3/camos): the .c3camo files and the list of them."""
from __future__ import annotations

import re
import zlib
from pathlib import Path
from typing import List, Sequence

from ..asset_library import AssetLibrary
from .camo_file import Camo, CamoFile, CamoMap


class CamoLibrary(AssetLibrary):
    FOLDER_PARTS = ("data", "cod3", "camos")
    INDEX_HEADING = "# camos made from the player's own files: id, name, maps (c s e), size, crc32, movement\n"
    ID_PATTERN = re.compile(r"camo_[0-9a-f]{12}")

    def files_of(self, camo_id: str) -> List[Path]:
        return [self.folder / (camo_id + CamoFile.ENDING)]

    def _about(self, columns: Sequence[str]) -> str:
        """Its size. That a camo moves already stands in its name (CamoBuilder)."""
        _kinds, size = (*columns, "", "")[:2]
        return size.replace("x", " x ")

    def store(self, camo_id: str, name: str, camo: Camo) -> int:
        """Writes one camo and lists it. Returns the file's size. The file is read back by the game's rules first."""
        self._check_id(camo_id)
        camo_file = CamoFile()
        data = camo_file.write(camo)
        camo_file.read(data).check_it_can_be_worn()
        self._write_whole(self.files_of(camo_id)[0], data)
        largest = max((camo_map.picture for camo_map in camo.maps), key=lambda p: p.width * p.height)
        # One letter for each kind of map it has; a flip book's frames are all its colour map.
        kinds = "".join(dict.fromkeys(CamoMap.KIND_LETTERS[camo_map.kind] for camo_map in camo.maps))
        self._list(camo_id, name, kinds, f"{largest.width}x{largest.height}",
                   f"{zlib.crc32(data) & 0xFFFFFFFF:08x}", camo.animation.describe())
        return len(data)
