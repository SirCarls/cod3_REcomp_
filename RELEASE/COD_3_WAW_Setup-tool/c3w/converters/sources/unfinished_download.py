"""Files that aren't all there yet, because a browser or a download program is still at work on them or was stopped."""
from __future__ import annotations

from pathlib import Path
from typing import Collection

from ..format_tables import FormatTables


class UnfinishedDownload:
    """Told by the names that download programs give: the first bytes of such a file look like a whole one's."""
    _TABLE = FormatTables.read("file_kinds")
    ITS_ENDINGS = frozenset(_TABLE["still_downloading"])
    NOTES_BESIDE = frozenset(_TABLE["note_of_a_download"])
    FOLDER_OF_SAFARI = ".download"          # Camos.zip.download/Camos.zip
    WHY = "still being downloaded, or the download broke off: once all of it is there, search again"

    @classmethod
    def is_one(cls, path: Path, size: int, beside: Collection[str]) -> bool:
        """True for the unfinished file, for the empty one that some browsers keep in its place, and for the note.
        beside: the names of the files in its folder, so that the disk isn't asked again for each of thousands."""
        ending = path.suffix.lower()
        if ending in cls.ITS_ENDINGS or path.parent.name.lower() == path.name.lower() + cls.FOLDER_OF_SAFARI:
            return True
        if ending in cls.NOTES_BESIDE:
            return path.stem in beside
        return cls._has_beside(path.name, cls.NOTES_BESIDE, beside) or (
            size == 0 and cls._has_beside(path.name, cls.ITS_ENDINGS, beside))

    @classmethod
    def name_when_finished(cls, name: str) -> str:
        """name can be a path, with "/" between its folders."""
        before, dot, ending = name.rpartition(".")
        return before if (dot + ending).lower() in cls.ITS_ENDINGS | cls.NOTES_BESIDE else name

    @staticmethod
    def _has_beside(name: str, endings: frozenset, beside: Collection[str]) -> bool:
        return any(name + ending in beside for ending in endings)
