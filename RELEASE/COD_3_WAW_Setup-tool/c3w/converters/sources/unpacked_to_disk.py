"""Files out of archives that have to lie on the disk to be read: a .rar in a .zip, and disc images and packages that
are too large to be held in memory."""
from __future__ import annotations

import shutil
import tempfile
import time
from pathlib import Path
from typing import Callable, Dict, List, Optional, Sequence

from ..errors import ConversionError, ImportEnded
from ..safety_limits import SafetyLimits
from .source_file import SourceFile


class UnpackedToDisk:
    """A folder of our own for as long as an import runs. What was unpacked stays there until the import ends, or until
    another file needs its room."""
    PREFIX = "unpacking-"
    LEFT_BEHIND_AFTER = 24 * 60 * 60               # seconds without a change: its import can't be at work any more

    def __init__(self, work_in: Optional[Path] = None, should_stop: Optional[Callable[[], bool]] = None) -> None:
        """work_in: where to make that folder; None: where this system keeps such files."""
        self._work_in = Path(work_in or tempfile.gettempdir())
        self._should_stop = should_stop or (lambda: False)
        self._folder: Optional[Path] = None
        self._places: Dict[SourceFile, List[Path]] = {}                   # the one used last is at the end
        self._made = 0

    def paths_of(self, files: Sequence[SourceFile], names: Optional[Sequence[str]] = None) -> List[Path]:
        """Where these files lie now, in their order. The same files are asked for together each time. Whoever opened
        those of an earlier call has to be done with them.
        names: what to call them there, for files that have to find each other; never names out of an archive, for one
        can be such as this system doesn't allow. None: any."""
        paths = self._places.pop(files[0], None)
        if paths is None:
            paths = self._unpack(files, names or [self._name_for(number, file) for number, file in enumerate(files)])
        self._places[files[0]] = paths
        return paths

    def linked(self, files: Sequence[Path], names: Sequence[str]) -> List[Path]:
        """Links to these files under other names; the files themselves where this system or disk makes no links."""
        self._made += 1
        folder = self._own_folder() / str(self._made)
        try:
            folder.mkdir()
            for file, name in zip(files, names):
                (folder / name).symlink_to(file.absolute())
        except OSError:
            shutil.rmtree(folder, ignore_errors=True)
            return list(files)
        return [folder / name for name in names]

    @staticmethod
    def _name_for(number: int, file: SourceFile) -> str:
        return f"{number}{file.ending if file.ending[1:].isalnum() else ''}"

    def _unpack(self, files: Sequence[SourceFile], names: Sequence[str]) -> List[Path]:
        self._make_room_for(sum(file.size for file in files), files[0].name)
        self._made += 1
        folder = self._own_folder() / str(self._made)
        paths = [folder / name for name in names]
        try:
            folder.mkdir()
            for file, path in zip(files, paths):
                with open(path, "xb") as target:
                    for piece in file.pieces():
                        if self._should_stop():
                            raise ImportEnded("it was stopped")
                        target.write(piece)
        except OSError as error:
            shutil.rmtree(folder, ignore_errors=True)
            raise ConversionError(f"can't be unpacked to {self._work_in} ({error.strerror})") from None
        except BaseException:
            shutil.rmtree(folder, ignore_errors=True)
            raise
        return paths

    def _make_room_for(self, size: int, name: str) -> None:
        self._own_folder()
        while self._room() < size and self._places:
            shutil.rmtree(self._places.pop(next(iter(self._places)))[0].parent, ignore_errors=True)
        if self._room() < size:
            raise ConversionError(f"needs {self._in_gb(size)} GB of free room on the disk with {self._work_in} to be "
                                  f"unpacked, and there are {self._in_gb(max(0, self._room()))}. Make room, or unpack "
                                  f"{name} yourself and pick it")

    def _room(self) -> int:
        """Bytes that may be used."""
        return shutil.disk_usage(self._work_in).free - SafetyLimits.LEAST_FREE_ON_DISK

    @staticmethod
    def _in_gb(size: int) -> str:
        return f"{size / 1e9:.1f}"

    def _own_folder(self) -> Path:
        if self._folder is None:
            try:
                self._work_in.mkdir(parents=True, exist_ok=True)
                self._remove_what_was_left_behind()
                self._folder = Path(tempfile.mkdtemp(prefix=self.PREFIX, dir=self._work_in))
            except OSError as error:
                raise ConversionError(f"can't be unpacked to {self._work_in} ({error.strerror})") from None
        return self._folder

    def _remove_what_was_left_behind(self) -> None:
        """An import that was cut off, by a power cut say, couldn't tidy up after itself."""
        left: List[Path] = [folder for folder in self._work_in.glob(self.PREFIX + "*")
                            if folder.is_dir() and not folder.is_symlink()
                            and time.time() - folder.stat().st_mtime > self.LEFT_BEHIND_AFTER]
        for folder in left:
            shutil.rmtree(folder, ignore_errors=True)

    def close(self) -> None:
        folder, self._folder = self._folder, None
        self._places.clear()
        if folder is not None:
            shutil.rmtree(folder, ignore_errors=True)
