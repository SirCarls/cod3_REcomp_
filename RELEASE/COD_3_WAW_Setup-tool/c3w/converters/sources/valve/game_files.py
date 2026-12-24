"""The files of a game made with one of Valve's engines, by the paths the game itself calls them."""
from __future__ import annotations

from pathlib import Path
from typing import Callable, Dict, Optional

from ...errors import ConversionError
from ...safety_limits import SafetyLimits
from ..source_file import SourceFile
from .vpk_archive import VpkArchive


class ValveGameFiles:
    """They lie in the game's archive, and some of an older game's in the folder around it."""

    def __init__(self, archive: VpkArchive, wants: Callable[[str], bool]) -> None:
        """wants: which of the archive's files may be asked for, by their paths in small letters."""
        self._folder: Optional[Path] = archive.lies_in_folder
        skip = len(archive.shown_as) + 1 if archive.shown_as else 0
        self._in_archive: Dict[str, SourceFile] = {file.path[skip:].lower(): file for file in archive.files(wants)}

    def file(self, path: str) -> Optional[SourceFile]:
        """One of the archive's, whatever its capitals."""
        return self._in_archive.get(path.replace("\\", "/").lower())

    def named(self, name: str) -> Optional[SourceFile]:
        """The first of the archive's with this name, whatever its folder."""
        name = "/" + name.lower()
        return next((file for path, file in self._in_archive.items() if path.endswith(name)), None)

    def read(self, path: str) -> Optional[bytes]:
        """None when there is no such file."""
        file = self.file(path)
        if file is not None:
            return file.read()
        if self._folder is None:
            return None
        loose = self._folder / path
        try:
            if not loose.is_file() or loose.stat().st_size > SafetyLimits.LARGEST_HELD_BYTES:
                return None
            return loose.read_bytes()
        except OSError as error:
            raise ConversionError(f"{loose.name} can't be read ({error.strerror})") from None
