"""One folder of the game that holds converted files of one kind, and index.tsv, the list the game's menu (F2) shows.

Converting adds files or replaces ones with the same id; it never removes the others, so what came from several games
lives side by side. Every file is written whole under another name and then renamed, so the game never sees half of
one. Camos, arms and gloves each have a library of their own; a new kind of asset only has to say where its folder is
and which files belong to an id."""
from __future__ import annotations

import errno
import os
import re
import shutil
import stat
from contextlib import contextmanager, suppress
from pathlib import Path
from typing import Dict, Iterable, Iterator, List, NamedTuple, Sequence, Tuple

from .errors import ConversionError, ImportEnded
from .import_lock import ImportLock
from .safety_limits import SafetyLimits
from .wording import Wording


class LibraryEntry(NamedTuple):
    """One thing in a library, for a person to read."""
    asset_id: str
    name: str                     # as the game's menu shows it
    about: str                    # its size and such


class AssetLibrary:
    """One folder of the game with converted files of one kind, and the list of them that the game's menu shows."""
    # What each kind of library sets:
    FOLDER_PARTS: Tuple[str, ...] = ()             # its folder under the game's folder
    INDEX_HEADING = ""                             # the index's first line, which says what its columns are
    ID_PATTERN = re.compile(r"[a-z0-9_]{1,64}")    # the names its files can have (never a path)

    INDEX_NAME = "index.tsv"
    MOST_ENTRIES = SafetyLimits.MOST_CAMOS         # the game reads no more lines of a list
    LONGEST_LINE = 512                             # the game skips longer lines
    LARGEST_INDEX_BYTES = MOST_ENTRIES * (LONGEST_LINE + 2)          # so every list the game reads is read here too
    LONGEST_NAME = 96
    # An import ends before the drive has less room than this left. A full drive harms more than the import.
    ROOM_LEFT_BYTES = 2_000_000_000

    def __init__(self, folder: Path) -> None:
        self.folder = Path(folder)
        self._rows: Dict[str, str] = {}            # id -> its index line, in the order they are listed
        self._left_alone = ""                      # why the list on the disk must not be written over
        self._load_index()

    def read_again(self) -> None:
        """The list as it is now: another import may have added to it."""
        self._rows.clear()
        self._load_index()

    @contextmanager
    def alone(self) -> Iterator["AssetLibrary"]:
        """For a change that no import makes: it starts from the list as it is now and keeps imports out until it is
        done. Raises ImportEnded when one is running, for that would write its own list over the changed one."""
        with ImportLock(self.folder.parent):
            self.read_again()
            yield self

    @classmethod
    def in_game_folder(cls, game_folder: Path):
        return cls(Path(game_folder).joinpath(*cls.FOLDER_PARTS))

    @classmethod
    def state_of(cls, folder: Path) -> tuple:
        """Changes whenever the list in this folder does. Asking is quick, also when the list is long."""
        path = Path(folder) / cls.INDEX_NAME
        try:
            status = path.stat()
        except OSError:
            return (path,)
        return path, status.st_mtime_ns, status.st_size

    def files_of(self, asset_id: str) -> List[Path]:
        """The files that belong to an id, whether they exist or not. Nothing works without the first."""
        raise NotImplementedError

    def __contains__(self, asset_id: str) -> bool:
        return asset_id in self._rows

    def __len__(self) -> int:
        return len(self._rows)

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
        self.check_list()
        if not self.ID_PATTERN.fullmatch(asset_id):
            return
        for path in self.files_of(asset_id):
            if path.is_file() and not path.is_symlink():
                path.unlink()
        self._rows.pop(asset_id, None)                 # last: a file that can't be deleted now stays in the list

    def take_from(self, other: "AssetLibrary", asset_ids: Iterable[str]) -> Iterator[str]:
        """Moves entries with their files out of another library of the same kind; one with the same id is replaced.
        Gives each id when it is here. The list is written before the files come: a file that is listed nowhere would be
        lost, while a line without its file does no harm and goes when the list is read here the next time."""
        wanted = [asset_id for asset_id in asset_ids if asset_id in other]
        for asset_id in wanted:
            self._put_row(asset_id, other._rows[asset_id])
        self.save_index()
        try:
            for asset_id in wanted:
                self._take_files_from(other, asset_id)
                other.remove(asset_id)
                yield asset_id
        finally:                                       # it can end early, by a full drive for one
            lost = [asset_id for asset_id in wanted if not self._is_there(asset_id)]
            for asset_id in lost:
                self._rows.pop(asset_id, None)
            if lost:
                with suppress(OSError, ImportEnded):   # what ended it is the thing to tell
                    self.save_index()

    def _take_files_from(self, other: "AssetLibrary", asset_id: str) -> None:
        """The main file goes last, so the game never finds a thing without its pictures."""
        before = self.files_of(asset_id)
        came = [self.folder / path.relative_to(other.folder) for path in other.files_of(asset_id)]
        for path in reversed(came):
            path.parent.mkdir(parents=True, exist_ok=True)
            os.replace(other.folder / path.relative_to(self.folder), path)
        for path in before:
            if path not in came and not path.is_symlink():
                path.unlink()                                    # a picture that only the replaced one had

    def check_list(self) -> None:
        """Raises ImportEnded when there is a list here that couldn't be read: writing one would lose what it has."""
        if self._left_alone:
            raise ImportEnded(f"the list {self.folder / self.INDEX_NAME} {self._left_alone}, so it is left as it is. "
                              "Move it somewhere else and press the button again")

    def save_index(self) -> None:
        self.check_list()
        self.folder.mkdir(parents=True, exist_ok=True)
        text = self.INDEX_HEADING + "".join(row + "\n" for row in self._rows.values())
        self.write_whole(self.folder / self.INDEX_NAME, text.encode("utf-8"))

    def _list(self, asset_id: str, name: str, *columns: str) -> None:
        """Puts an entry at the end of the list, under a name F2 can show."""
        name = "".join(c for c in name if c.isprintable() and c != "\t")[:self.LONGEST_NAME] or asset_id
        self._rows.pop(asset_id, None)
        self._put_row(asset_id, "\t".join((asset_id, name) + columns)[:self.LONGEST_LINE])

    def _put_row(self, asset_id: str, row: str) -> None:
        if asset_id not in self._rows and len(self._rows) >= self.MOST_ENTRIES:
            raise ImportEnded(f"the list is full: the game shows at most {self.MOST_ENTRIES:,} of a kind")
        self._rows[asset_id] = row

    def _check_id(self, asset_id: str) -> None:
        if not self.ID_PATTERN.fullmatch(asset_id):
            raise ConversionError("an id of the wrong form")

    def _load_index(self) -> None:
        self._left_alone = ""
        try:
            lines = self._index_lines()
        except OSError as error:
            self._left_alone = f"can't be opened ({error.strerror})"
            return
        for line in lines:
            asset_id = line.split("\t", 1)[0]
            if len(self._rows) >= self.MOST_ENTRIES:
                break
            if self.ID_PATTERN.fullmatch(asset_id) and self._is_there(asset_id):
                self._put_row(asset_id, line)

    def _index_lines(self) -> List[str]:
        """The lines of the list; none when there is no list yet, or one that is left alone."""
        index = self.folder / self.INDEX_NAME
        try:
            status = index.lstat()
        except FileNotFoundError:
            return []
        if not stat.S_ISREG(status.st_mode):
            self._left_alone = "is a link or a folder, not a file"
        elif status.st_size > self.LARGEST_INDEX_BYTES:
            self._left_alone = "is larger than any list the game reads"
        else:
            return index.read_text(encoding="utf-8", errors="replace").splitlines()
        return []

    def _is_there(self, asset_id: str) -> bool:
        return self.files_of(asset_id)[0].is_file()

    def _check_room(self, size: int) -> None:
        """To be called before the files of one thing are written, with their size."""
        self.folder.mkdir(parents=True, exist_ok=True)
        room = shutil.disk_usage(self.folder).free
        if room - size < self.ROOM_LEFT_BYTES:
            raise ImportEnded(f"the drive has only {Wording.size(room)} left")

    @staticmethod
    def write_whole(path: Path, data: bytes) -> None:
        path.parent.mkdir(parents=True, exist_ok=True)
        temporary = path.with_name(path.name + ".tmp")
        try:
            with open(temporary, "wb") as handle:
                handle.write(data)
            os.replace(temporary, path)
        except OSError as error:
            temporary.unlink(missing_ok=True)
            if error.errno in (errno.ENOSPC, errno.EDQUOT):
                raise ImportEnded("the drive is full") from error
            raise
