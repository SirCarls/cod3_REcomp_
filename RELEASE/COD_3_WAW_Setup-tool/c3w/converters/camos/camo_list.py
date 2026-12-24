"""A game's own list of its guns' camos, as a ripper writes it out: "camo/<its name>.json" of OpenAssetTools.

Where a game has such a list, names needn't be guessed at. Black Ops II makes a camo of two pictures: the pattern, and
a plain colour for the parts of a gun that show no pattern. On its own the plain colour is no camo."""
from __future__ import annotations

import json
from pathlib import Path
from typing import Iterable, NamedTuple, Optional, Set

from ..errors import ConversionError
from ..models.readers.material_file import MaterialFile


class ListedCamo(NamedTuple):
    """The names of a camo's pictures, in small letters; "" for one that it doesn't have."""
    pattern: str
    plain: str


class CamoList:
    """Every camo that a game's own lists name, and why the pictures around them are none."""
    FOLDER, ENDING = "camo", ".json"
    LARGEST_BYTES = 16 << 20

    def __init__(self) -> None:
        self._camos: Set[ListedCamo] = set()
        self._of_bare_guns: Set[str] = set()          # what a gun without any camo has in their place
        # Those names as files have them. A game has thousands of pictures, and each is looked up.
        self._shown_files: Set[str] = set()
        self._plain_files: Set[str] = set()
        self._bare_files: Set[str] = set()

    @classmethod
    def written_in(cls, folder: Path) -> "CamoList":
        """All that a ripper wrote. What can't be read is passed over here: the search says so."""
        together = cls()
        for path in sorted(folder.rglob("*" + cls.ENDING)):
            if cls.wants(path.relative_to(folder).as_posix().lower()):
                try:
                    cls.check_size(path.stat().st_size)
                    together.add(path.read_bytes())
                except (ConversionError, OSError):
                    continue
        return together

    @classmethod
    def wants(cls, path: str) -> bool:
        """path: in small letters."""
        return path.endswith(cls.ENDING) and cls.FOLDER in path.split("/")[-2:-1]

    @classmethod
    def check_size(cls, bytes_: int) -> None:
        """Asked before a file is read, too."""
        if bytes_ > cls.LARGEST_BYTES:
            raise ConversionError("is too large for a list of camos")

    def add(self, data: bytes) -> None:
        """Puts another list's camos with these: a game has one for each gun, or for each kind of match."""
        self.check_size(len(data))
        try:
            content = json.loads(data.decode("utf-8"))
        except (UnicodeDecodeError, ValueError, RecursionError) as error:
            raise ConversionError(f"is no whole list of camos ({type(error).__name__})")
        rows = content.get("camoSets") if isinstance(content, dict) else None
        if not isinstance(rows, list):
            raise ConversionError("is something else than a list of camos")
        bare = {self._name(content, "patternBaseImage"), self._name(content, "solidBaseImage")}
        self._of_bare_guns |= bare
        for row in (row for row in rows if isinstance(row, dict)):
            pattern, plain = (name if name not in bare else ""
                              for name in (self._name(row, "patternCamoImage"), self._name(row, "solidCamoImage")))
            if pattern or plain:
                self._camos.add(ListedCamo(pattern, plain))
        self._shown_files = self._in_files(self.pictures)
        self._plain_files = self._in_files(camo.plain for camo in self._camos)
        self._bare_files = self._in_files(self._of_bare_guns)

    @staticmethod
    def _in_files(names: Iterable[str]) -> Set[str]:
        return {MaterialFile.name_in_files(name) for name in names if name}

    @staticmethod
    def _name(row: dict, key: str) -> str:
        name = row.get(key)
        return name.lower() if isinstance(name, str) else ""

    def __bool__(self) -> bool:
        return bool(self._camos)

    @property
    def pictures(self) -> Set[str]:
        """The one of each camo that shows what it looks like."""
        return {camo.pattern or camo.plain for camo in self._camos}

    def has(self, file_stem: str) -> bool:
        """Whether the file with this name (without its ending) is such a picture."""
        return file_stem.lower() in self._shown_files

    def why_not(self, file_stem: str) -> Optional[str]:
        """Why a picture that belongs to a camo is none itself; None when the list says nothing of it."""
        if self.has(file_stem):
            return None
        if file_stem.lower() in self._plain_files:
            return "only the plain colour that goes with a camo's pattern"
        if file_stem.lower() in self._bare_files:
            return "what this game puts on a gun without a camo"
        return None
