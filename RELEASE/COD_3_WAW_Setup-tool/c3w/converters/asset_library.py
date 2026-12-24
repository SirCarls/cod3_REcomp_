"""One folder of the game that holds converted files of one kind, and index.tsv, the list the game's menu (F2) shows.

Converting adds files or replaces ones with the same id; it never removes the others, so what came from several games
lives side by side. Every file is written whole under another name and then renamed, so the game never sees half of
one. Camos, arms and gloves each have a library of their own; a new kind of asset only has to say where its folder is
and which files belong to an id."""
from __future__ import annotations

import errno
import os
import re
from pathlib import Path
from typing import Dict, List, NamedTuple, Sequence, Tuple

from .errors import ConversionError, ImportEnded


class LibraryEntry(NamedTuple):
    """One thing in a library, for a person to read."""
    asset_id: str
    name: str                     # as the game's menu shows it
    about: str                    # its size and such


class AssetLibrary:
    # What each kind of library sets:
    FOLDER_PARTS: Tuple[str, ...] = ()             # its folder under the game's folder
    INDEX_HEADING = ""                             # the index's first line, which says what its columns are
    ID_PATTERN = re.compile(r"[a-z0-9_]{1,64}")    # the names its files can have (never a path)

    INDEX_NAME = "index.tsv"
    LARGEST_INDEX_BYTES = 4 * 1024 * 1024
    LONGEST_LINE = 512                             # the game skips longer lines
    LONGEST_NAME = 96

    def __init__(self, folder: Path) -> None:
        self.folder = Path(folder)
        self._rows: Dict[str, str] = {}            # id -> its index line, in the order they are listed
        self._load_index()

    @classmethod
    def in_game_folder(cls, game_folder: Path):
        return cls(Path(game_folder).joinpath(*cls.FOLDER_PARTS))

    def files_of(self, asset_id: str) -> List[Path]:
        """The files that belong to an id, whether they exist or not."""
        raise NotImplementedError

    def ids(self) -> List[str]:
        return list(self._rows)

    def entries(self) -> List[LibraryEntry]:
        """What is in the library, in the order the game's menu has it."""
        rows = [row.split("\t") for row in self._rows.values()]
        return [LibraryEntry(row[0], row[1] if len(row) > 1 else row[0], self._about(row[2:])) for row in rows]

    def _about(self, columns: Sequence[str]) -> str:
        """What the index's own columns of this library say, in words. A line that was too long lacks the last."""
        raise NotImplementedError

    def remove(self, asset_id: str) -> None:
        """Takes one entry out of the list and deletes its files (only files named like ours)."""
        if not self.ID_PATTERN.fullmatch(asset_id):
            return
        self._rows.pop(asset_id, None)
        for path in self.files_of(asset_id):
            if path.is_file() and not path.is_symlink():
                path.unlink()

    def save_index(self) -> None:
        self.folder.mkdir(parents=True, exist_ok=True)
        text = self.INDEX_HEADING + "".join(row + "\n" for row in self._rows.values())
        self._write_whole(self.folder / self.INDEX_NAME, text.encode("utf-8"))

    def _list(self, asset_id: str, name: str, *columns: str) -> None:
        """Puts an entry at the end of the list, under a name F2 can show."""
        name = "".join(c for c in name if c.isprintable() and c != "\t")[:self.LONGEST_NAME] or asset_id
        self._rows.pop(asset_id, None)
        self._rows[asset_id] = "\t".join((asset_id, name) + columns)[:self.LONGEST_LINE]

    def _check_id(self, asset_id: str) -> None:
        if not self.ID_PATTERN.fullmatch(asset_id):
            raise ConversionError("an id of the wrong form")

    def _load_index(self) -> None:
        index = self.folder / self.INDEX_NAME
        if not index.is_file() or index.is_symlink() or index.stat().st_size > self.LARGEST_INDEX_BYTES:
            return
        for line in index.read_text(encoding="utf-8", errors="replace").splitlines():
            asset_id = line.split("\t", 1)[0]
            if self.ID_PATTERN.fullmatch(asset_id) and any(path.is_file() for path in self.files_of(asset_id)):
                self._rows[asset_id] = line

    @staticmethod
    def _write_whole(path: Path, data: bytes) -> None:
        path.parent.mkdir(parents=True, exist_ok=True)
        temporary = path.with_name(path.name + ".tmp")
        try:
            with open(temporary, "wb") as handle:
                handle.write(data)
            os.replace(temporary, path)
        except OSError as error:
            temporary.unlink(missing_ok=True)
            if error.errno == errno.ENOSPC:
                raise ImportEnded("the drive is full") from error
            raise
