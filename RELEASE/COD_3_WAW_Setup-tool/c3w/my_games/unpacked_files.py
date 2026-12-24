"""Unpacks a packed disc or map pack for one job, and deletes the unpacked copy when the job has ended."""
from __future__ import annotations

import contextlib
import dataclasses
import shutil
import threading
from pathlib import Path, PurePosixPath
from typing import Callable, Iterator, List

from ..common import Log, SetupError, free_space, human, is_within
from .file_headers import PackageHeader
from .findings import FoundPack
from .folder_lock import FolderLock
from .packed_file import PackedFile
from .packed_recogniser import PackedRecogniser


class UnpackingFolder:
    """Beside the work folder, not in it: a build empties that one, and refuses a disc that lies there."""

    MARK = ".unpacked-by-cod3-setup"     # also the lock's file

    def __init__(self, work: Path) -> None:
        work = Path(work)
        if not work.name:
            raise SetupError(f"The work folder {work} is a whole drive. Choose a folder on it.")
        self.path = work.with_name(f"{work.name}-unpacked")
        self._lock = FolderLock(self.path / self.MARK)

    def _is_ours(self) -> bool:
        return (self.path / self.MARK).is_file()

    def take(self) -> None:
        """Makes it, empty."""
        if self.path.is_symlink():
            raise SetupError(f"{self.path} is a link to another place, and the tool unpacks discs there. Remove the "
                             "link, or choose another work folder.")
        if self.path.exists() and not self._is_ours() and any(self.path.iterdir()):
            raise SetupError(f"{self.path} holds other files, and the tool unpacks discs there. Move them, or choose "
                             "another work folder.")
        self.path.mkdir(parents=True, exist_ok=True)
        if not self._lock.take():
            raise SetupError("Another window of this tool is using an unpacked disc. Try again when it is done.")
        self._empty()

    def _empty(self) -> None:
        for left in self.path.iterdir():
            if left.name != self.MARK:
                shutil.rmtree(left) if left.is_dir() and not left.is_symlink() else left.unlink()

    def give_back(self) -> None:
        """Deletes it with everything in it."""
        try:
            self._empty()
        finally:
            self._lock.let_go()
        (self.path / self.MARK).unlink(missing_ok=True)
        self.path.rmdir()

    def clear_after_a_crash(self) -> None:
        if not self.path.is_symlink() and self._is_ours() and self._lock.take():
            self.give_back()


class UnpackedFiles:
    """The unpacked copies one job uses, deleted when the job ends."""
    SPARE_ROOM = 64 << 20

    def __init__(self, archives: PackedRecogniser) -> None:
        self._archives = archives

    @staticmethod
    def is_packed(path: Path) -> bool:
        """A disc image is read as it is, whatever its name; anything these three start with isn't one."""
        if not Path(path).is_file():
            return False
        with open(path, "rb") as opened:
            return opened.read(8).startswith((b"7z\xbc\xaf\x27\x1c", b"Rar!\x1a\x07", b"PK\x03\x04"))

    @contextlib.contextmanager
    def disc(self, path: Path, work: Path, log: Log, cancel: threading.Event) -> Iterator[Path]:
        """Where the disc can be read from: `path` itself when it isn't packed."""
        path = Path(path)
        if not self.is_packed(path):
            yield path
            return
        with self._folder_for(path, work) as folder:
            packed = self._opened(path, cancel)
            disc = packed.disc()
            if disc is None:
                raise SetupError(f"There is no disc in {path.name}.")
            self._check_room(path, disc.size, folder)
            log.info(f"Unpacking {path.name} ({human(disc.size)}) to {folder}. It is deleted when this job ends.")
            packed.unpack(disc.entries, disc.folder, folder, self._progress(path, log))
            yield folder if disc.program is not None else folder / PurePosixPath(
                disc.entries[0].name.replace("\\", "/"))

    @contextlib.contextmanager
    def packs(self, packs: List[FoundPack], work: Path, log: Log, cancel: threading.Event
              ) -> Iterator[List[FoundPack]]:
        """The same packs, those in a .7z or .rar as files of their own. A .zip is read by the installers."""
        packed = {pack.path for pack in packs if pack.unpacks_to}
        ready = [pack for pack in packs if not pack.unpacks_to]
        if not packed:
            yield ready
            return
        with self._folder_for(next(iter(packed)), work) as folder:
            for number, path in enumerate(sorted(packed)):
                wanted = [pack for pack in packs if pack.path == path]
                ready += self._unpack_packs(path, wanted, folder / str(number), log, cancel)
            yield ready

    def _unpack_packs(self, path: Path, packs: List[FoundPack], folder: Path, log: Log, cancel: threading.Event
                      ) -> List[FoundPack]:
        archive = self._opened(path, cancel)
        entries = tuple(entry for entry in archive.entries if entry.size in {pack.unpacks_to for pack in packs})
        self._check_room(path, sum(entry.size for entry in entries), folder)
        archive.unpack(entries, PurePosixPath(), folder, self._progress(path, log))
        ready = []
        for file in (file for file in folder.rglob("*") if file.is_file()):
            with open(file, "rb") as opened:
                head = opened.read(PackageHeader.SIZE)
            if head[:4] in PackageHeader.MAGICS:
                content_id = PackageHeader.read(head).content_id
                ready += [dataclasses.replace(pack, path=file, unpacks_to=0) for pack in packs
                          if pack.content_id == content_id]
        return ready

    @contextlib.contextmanager
    def _folder_for(self, path: Path, work: Path) -> Iterator[Path]:
        if is_within(path, work):
            raise SetupError(f"{path.name} lies in the work folder, which is emptied after a build. Move it first.")
        folder = UnpackingFolder(work)
        folder.take()
        try:
            yield folder.path
        finally:
            folder.give_back()

    def _opened(self, path: Path, cancel: threading.Event) -> PackedFile:
        archive = self._archives.opened(path, cancel.is_set)
        if archive is None:
            raise SetupError(f"{path.name} is packed, and opening it needs 7-Zip.")
        return archive

    def _check_room(self, path: Path, size: int, folder: Path) -> None:
        free = free_space(folder)
        if free < size + self.SPARE_ROOM:
            raise SetupError(f"Unpacking {path.name} needs {human(size)}, and only {human(free)} is free where the "
                             f"work folder is ({folder.parent}). Make room, or choose another work folder.")

    @staticmethod
    def _progress(path: Path, log: Log) -> Callable[[float], None]:
        return lambda part: log.progress(part, f"unpacking {path.name}")
