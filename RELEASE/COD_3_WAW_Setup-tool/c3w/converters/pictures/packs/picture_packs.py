"""All picture packs of a game's folder together."""
from __future__ import annotations

from pathlib import Path
from typing import Iterable, Iterator, List, Tuple

from ...errors import ConversionError
from ...sources.files_by_ending import FilesByEnding
from .picture_pack import PicturePack


class PicturePacks:
    """Finds pictures by their names, whichever pack they are in. A pack or a picture that can't be read is passed over:
    another pack may have it."""
    PICTURE_ENDING = ".iwi"                           # what comes out of them
    OF_AN_UPDATE = "patch"                            # "patch_mp.ipak": what it has takes the place of an older one

    def __init__(self, folder: Path) -> None:
        self._packs: List[PicturePack] = []
        for path in sorted(FilesByEnding(folder, PicturePack.ENDING).all(), key=self._rank):
            try:
                self._packs.append(PicturePack(path))
            except (ConversionError, OSError):
                continue

    @classmethod
    def _rank(cls, path: Path) -> tuple:
        return cls.OF_AN_UPDATE not in path.stem.lower(), path

    def pictures(self, names: Iterable[str]) -> Iterator[Tuple[str, bytes]]:
        """(name, the bytes of its file) for each of these that a pack has."""
        for name in names:
            for pack in self._packs:
                if name in pack:
                    try:
                        yield name, pack.read(name)
                        break
                    except (ConversionError, OSError):
                        continue
