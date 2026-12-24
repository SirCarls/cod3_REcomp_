"""What a ripper wrote of one locked game, for as long as it is needed."""
from __future__ import annotations

import shutil
import tempfile
from pathlib import Path
from typing import Callable, List, Optional, Set, Tuple

from ..camos.camo_list import CamoList
from .level_lists import LevelList
from .names_in_levels import NamesInLevels
from .ripper import Ripper
from .wanted_names import WantedNames
from .worn_names import WornNames


class RippedGame:
    """A folder of our own that the ripper fills. It is looked through like a folder that the player exported to, and
    is gone when this is closed."""

    def __init__(self, work_in: Path, start: Callable[[Path], Optional[Ripper]], wanted: WantedNames,
                 list_levels: Callable[[Ripper], LevelList]) -> None:
        """work_in: where the folder is made. start: gives the ripper that works in the folder it is told; None when
        the ripper isn't there. list_levels: what the game's level files hold, by this ripper (see LevelLists)."""
        self._work_in = work_in
        self._start = start
        self._wanted = wanted
        self._list_levels = list_levels
        self._folder: Optional[Path] = None
        self._ripper: Optional[Ripper] = None
        self.refused: List[Tuple[str, str]] = []            # (level, why): what the ripper could not open
        self.failed_at_everything = False                   # it opened nothing, or wrote nothing it was asked for
        self._asked = self._got = 0

    def write(self) -> Optional[Path]:
        """Has the ripper write all that is wanted and gives the folder; None when the ripper isn't there. A level
        that can't be opened costs only what it alone has."""
        self.close()
        self._work_in.mkdir(parents=True, exist_ok=True)
        self._folder = Path(tempfile.mkdtemp(prefix="ripped-", dir=self._work_in))
        ripper = self._ripper = self._start(self._folder)
        if ripper is None:
            self.close()
            return None
        levels, not_opened = self._list_levels(ripper)
        self._asked = self._got = 0
        if ripper.CAMO_LIST:
            self._collect(ripper, levels, ripper.CAMO_LIST,
                          self._wanted.camo_lists(levels.all_of(ripper.CAMO_LIST)))
        self._collect(ripper, levels, Ripper.MODEL, self._wanted.models(levels.all_of(Ripper.MODEL)))
        worn, listed = WornNames(ripper.written), CamoList.written_in(ripper.written)
        self._collect(ripper, levels, Ripper.MATERIAL, worn.materials())
        pictures = self._wanted.pictures(levels.all_of(Ripper.PICTURE)) | worn.pictures() | listed.pictures
        loose = ripper.write_loose_pictures(pictures)
        self._got += len(loose)
        self._collect(ripper, levels, Ripper.PICTURE, pictures - loose)
        refused = not_opened + ripper.refused
        self.refused.extend(refused)
        self.failed_at_everything = bool(refused) and not self._got and bool(self._asked or not levels)
        return ripper.written

    def _collect(self, ripper: Ripper, levels: NamesInLevels, kind: str, wanted: Set[str]) -> None:
        def write(level: str, names: List[str]) -> Set[str]:
            failed = ripper.write(level, kind, names)
            self._asked += len(names)
            self._got += len(names) - len(failed)
            return failed

        levels.collect(kind, wanted, write)

    def close(self) -> None:
        ripper, self._ripper = self._ripper, None
        if ripper is not None:
            ripper.close()
        folder, self._folder = self._folder, None
        if folder is not None:
            shutil.rmtree(folder, ignore_errors=True)

    def __enter__(self) -> "RippedGame":
        return self

    def __exit__(self, *_error) -> None:
        self.close()
