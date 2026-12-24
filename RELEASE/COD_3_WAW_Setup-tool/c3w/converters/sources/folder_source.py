"""Loose files in a folder and the folders under it."""
from __future__ import annotations

import os
import re
import stat
import unicodedata
from pathlib import Path
from typing import Collection, FrozenSet, Iterator, List, Optional, Tuple

from ..errors import ConversionError
from ..safety_limits import SafetyLimits
from .drive_borders import DriveBorders
from .source_file import SourceFile


class FolderSource:
    """Walks a folder. Links are never followed, so a link in a pack can't lead the tool elsewhere on the disk, and
    other drives that are mounted somewhere in the folder are left alone."""
    JUNCTION = 0xA0000003                            # Windows' mark of one (IO_REPARSE_TAG_MOUNT_POINT)
    # What a system or a program keeps for itself, in small letters: what was thrown away, and a project's older versions.
    NOT_THE_PLAYERS = re.compile(r"\$recycle\.bin|system volume information|\.trash(es|-[0-9]+)?|\.git|\.svn|__macosx",
                                 re.IGNORECASE)

    def __init__(self, root: Path, deepest: Optional[int] = None, leave_out: Collection[Path] = ()) -> None:
        """deepest: how many folders down to go; None: all the way. leave_out: folders not to look into."""
        self.root = Path(root)
        self.other_drives: List[str] = []            # the folders left alone, for the log
        self.beside: FrozenSet[str] = frozenset()    # the names in the folder of the file that files() gave last
        self._deepest = deepest
        self._leave_out = leave_out

    def files(self) -> Iterator[Tuple[Path, SourceFile]]:
        """Every plain file under the folder, as (where it is on disk, the file), in a steady order."""
        facts = self._facts_of_plain(self.root)
        if facts is not None:
            self.beside = self._names_in(self.root.parent)
            yield self.root, self._source_file(self.root, self.root.name, facts)
            return
        if self.root in self._leave_out:
            return
        borders = DriveBorders(self.root)
        for folder, folder_names, file_names in os.walk(self.root, followlinks=False):
            folder_names[:] = self._folders_to_enter(Path(folder), folder_names, borders)
            self.beside = frozenset(file_names)
            for file_name in sorted(file_names, key=self._one_spelling):
                path = Path(folder) / file_name
                facts = self._facts_of_plain(path)
                if facts is not None:
                    yield path, self._source_file(path, path.relative_to(self.root).as_posix(), facts)

    @staticmethod
    def _names_in(folder: Path) -> FrozenSet[str]:
        try:
            return frozenset(os.listdir(folder))
        except OSError:                              # a file can be read in a folder that can't be listed
            return frozenset()

    @staticmethod
    def _facts_of_plain(path: Path) -> Optional[os.stat_result]:
        """What the disk says about a plain file, asked once; None for a link, a folder and anything else."""
        try:
            facts = os.lstat(path)
        except (OSError, ValueError):                # (ValueError: a name that this system can't have)
            return None
        return facts if stat.S_ISREG(facts.st_mode) else None

    @classmethod
    def _is_a_junction(cls, folder: Path) -> bool:
        """Windows' other kind of link to a folder, which Python before its version 3.12 takes for a folder. (Only on
        Windows do the facts of a file have such a mark.)"""
        try:
            return getattr(os.lstat(folder), "st_reparse_tag", 0) == cls.JUNCTION
        except (OSError, ValueError):
            return False

    @staticmethod
    def _one_spelling(name: str) -> str:
        """The name as every system would write it, for the same order on all of them (see SourceFile)."""
        return unicodedata.normalize("NFC", name)

    def _folders_to_enter(self, folder: Path, names: List[str], borders: DriveBorders) -> List[str]:
        if self._deepest is not None and len(folder.relative_to(self.root).parts) >= self._deepest:
            return []
        entered = []
        for name in sorted(names, key=self._one_spelling):
            if (folder / name in self._leave_out or self.NOT_THE_PLAYERS.fullmatch(name)
                    or self._is_a_junction(folder / name)):
                continue
            if borders.is_another_drive(folder / name):
                self.other_drives.append((folder / name).relative_to(self.root).as_posix())
            else:
                entered.append(name)
        return entered

    def _source_file(self, path: Path, relative: str, facts: os.stat_result) -> SourceFile:
        file = SourceFile(relative, facts.st_size, lambda: self.read_checked(path), lambda count: self.read_head(path, count),
                          read_part=lambda start, count: self.read_head(path, count, start=start))
        file.has_quick_head = file.is_on_its_own = True
        file.changed = facts.st_mtime_ns
        return file

    @classmethod
    def read_checked(cls, path: Path) -> bytes:
        """A file's bytes, read only if it is a plain file under the size limit."""
        data = cls.read_head(path, SafetyLimits.LARGEST_SOURCE_BYTES + 1, SafetyLimits.LARGEST_SOURCE_BYTES)
        if len(data) > SafetyLimits.LARGEST_SOURCE_BYTES:
            raise ConversionError("grew while it was read")
        return data

    @staticmethod
    def read_head(path: Path, count: int, largest_file: Optional[int] = None, start: int = 0) -> bytes:
        """A plain file's first bytes: `count` of them, or as many as it has. A file over `largest_file` bytes is
        not opened. start: for bytes from the middle of it."""
        try:
            if path.is_symlink() or not path.is_file():
                raise ConversionError("not a plain file")
            size = path.stat().st_size
            if largest_file is not None and size > largest_file:
                raise ConversionError(f"{size} bytes, over {largest_file >> 20} MB")
            with open(path, "rb") as handle:
                handle.seek(start)
                return handle.read(min(count, size + 1))         # Python takes memory for all that it is told to read
        except OSError as error:
            raise ConversionError(f"can't be read ({error.strerror})")
