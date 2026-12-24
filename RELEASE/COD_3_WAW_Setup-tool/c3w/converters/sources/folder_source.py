"""Loose files in a folder and the folders under it."""
from __future__ import annotations

import os
from pathlib import Path
from typing import Collection, Iterator, List, Optional, Tuple

from ..errors import ConversionError
from ..safety_limits import SafetyLimits
from .drive_borders import DriveBorders
from .source_file import SourceFile


class FolderSource:
    """Walks a folder. Links are never followed, so a link in a pack can't lead the tool elsewhere on the disk, and
    other drives that are mounted somewhere in the folder are left alone."""

    def __init__(self, root: Path, deepest: Optional[int] = None, leave_out: Collection[Path] = ()) -> None:
        """deepest: how many folders down to go; None: all the way. leave_out: folders not to look into."""
        self.root = Path(root)
        self.other_drives: List[str] = []            # the folders left alone, for the log
        self._deepest = deepest
        self._leave_out = leave_out

    def files(self) -> Iterator[Tuple[Path, SourceFile]]:
        """Every plain file under the folder, as (where it is on disk, the file), in a steady order."""
        if self.root.is_file() and not self.root.is_symlink():
            yield self.root, self._source_file(self.root, self.root.name)
            return
        if self.root in self._leave_out:
            return
        borders = DriveBorders(self.root)
        for folder, folder_names, file_names in os.walk(self.root, followlinks=False):
            folder_names[:] = self._folders_to_enter(Path(folder), folder_names, borders)
            for file_name in sorted(file_names):
                path = Path(folder) / file_name
                if path.is_symlink() or not path.is_file():
                    continue
                yield path, self._source_file(path, path.relative_to(self.root).as_posix())

    def _folders_to_enter(self, folder: Path, names: List[str], borders: DriveBorders) -> List[str]:
        if self._deepest is not None and len(folder.relative_to(self.root).parts) >= self._deepest:
            return []
        entered = []
        for name in sorted(names):
            if folder / name in self._leave_out:
                continue
            if borders.is_another_drive(folder / name):
                self.other_drives.append((folder / name).relative_to(self.root).as_posix())
            else:
                entered.append(name)
        return entered

    def _source_file(self, path: Path, relative: str) -> SourceFile:
        try:
            size = path.stat().st_size
        except OSError:
            size = -1
        return SourceFile(relative, size, lambda: self.read_checked(path), lambda count: self.read_head(path, count))

    @classmethod
    def read_checked(cls, path: Path) -> bytes:
        """A file's bytes, read only if it is a plain file under the size limit."""
        data = cls.read_head(path, SafetyLimits.LARGEST_SOURCE_BYTES + 1, SafetyLimits.LARGEST_SOURCE_BYTES)
        if len(data) > SafetyLimits.LARGEST_SOURCE_BYTES:
            raise ConversionError("grew while it was read")
        return data

    @staticmethod
    def read_head(path: Path, count: int, largest_file: Optional[int] = None) -> bytes:
        """A plain file's first bytes: `count` of them, or as many as it has. A file over `largest_file` bytes is
        not opened."""
        try:
            if path.is_symlink() or not path.is_file():
                raise ConversionError("not a plain file")
            size = path.stat().st_size
            if largest_file is not None and size > largest_file:
                raise ConversionError(f"{size} bytes, over {largest_file >> 20} MB")
            with open(path, "rb") as handle:
                return handle.read(count)
        except OSError as error:
            raise ConversionError(f"can't be read ({error.strerror})")
