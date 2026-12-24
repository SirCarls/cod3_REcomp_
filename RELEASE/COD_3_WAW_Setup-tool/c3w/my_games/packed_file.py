"""A .7z, .rar or .zip with a disc or a map pack in it, read through 7-Zip."""
from __future__ import annotations

import re
import threading
import zlib
from dataclasses import dataclass
from pathlib import Path, PurePosixPath
from typing import BinaryIO, Callable, List, Optional, Tuple

from ..common import Cancelled, SetupError, is_within
from ..seven_zip import NameList, PackedEntry, ProgramOutput, SevenZip, SevenZipError, SevenZipStopped
from ..xiso import XisoImage
from .disc_files import DiscFiles, DiscProgram

MEGABYTE = 1 << 20


class PackedStream:
    """One packed file, read like an opened one. 7-Zip only gives it from its start on, so a step back costs reading
    everything before that place again: read forwards where you can."""

    def __init__(self, seven_zip: SevenZip, archive: Path, name: str) -> None:
        self._seven_zip = seven_zip
        self._archive = archive
        self._name = name
        self._names: Optional[NameList] = None
        self._output: Optional[ProgramOutput] = None
        self._reached = 0            # what 7-Zip has given so far
        self._wanted = 0             # where the next read starts

    def seek(self, place: int) -> None:
        self._wanted = place

    def read(self, count: int) -> bytes:
        if self._output is None or self._wanted < self._reached:
            self._start_again()
        while self._reached < self._wanted:
            if not self._take(min(MEGABYTE, self._wanted - self._reached)):
                return b""           # the file ends before that place
        data = self._take(count)
        self._wanted = self._reached
        return data

    def _take(self, count: int) -> bytes:
        data = self._output.read(count)
        self._reached += len(data)
        return data

    def _start_again(self) -> None:
        self.close()
        self._names = NameList([self._name])
        self._output = self._seven_zip.run("x", "-so", self._names.switch, archive=self._archive)
        self._reached = 0

    def close(self) -> None:
        if self._output is not None:
            self._output.__exit__()
        if self._names is not None:
            self._names.__exit__()
        self._output = self._names = None


class PackedImage(XisoImage):
    """A packed disc image. Only the files at its top are listed: looking into the folders below would mean many
    steps back, and which game it is shows at the top."""

    def __init__(self, path: Path, stream: PackedStream) -> None:
        self._stream = stream
        super().__init__(path)

    def _open(self) -> BinaryIO:
        return self._stream

    def _walk(self, sector: int, size: int, prefix: str, seen: Optional[set] = None):
        return super()._walk(sector, size, prefix, seen) if not prefix else iter(())


@dataclass(frozen=True)
class PackedDisc:
    """The disc in an archive: one image, or the files of a copied disc below `folder`."""
    entries: Tuple[PackedEntry, ...]
    program: Optional[PackedEntry]           # default.xex or default.xbe; None for an image
    folder: PurePosixPath = PurePosixPath()

    @property
    def size(self) -> int:
        """The room it takes once it is unpacked."""
        return sum(entry.size for entry in self.entries)


class PackedFile:
    """One packed file: what is in it, and the disc inside if there is one."""
    IMAGE_ENDINGS = (".iso", ".xiso")
    ARCHIVE_ENDINGS = (".7z", ".rar", ".zip")
    LATER_PART = re.compile(r"\.part0*([2-9]|[1-9][0-9]+)\.rar$", re.IGNORECASE)     # "disc.part2.rar"
    CANT_OPEN = "It can't be opened"

    def __init__(self, path: Path, seven_zip: SevenZip) -> None:
        self.path = Path(path)
        self._seven_zip = seven_zip
        self._archive = seven_zip.open(self.path)

    @classmethod
    def is_later_part(cls, path: Path) -> bool:
        """An archive in several files is opened by its first."""
        return bool(cls.LATER_PART.search(path.name))

    @property
    def entries(self) -> List[PackedEntry]:
        """SetupError when it can't be opened."""
        try:
            return self._archive.entries
        except SevenZipError as error:
            raise SetupError(f"{self.CANT_OPEN}: {error}.") from None
        except SevenZipStopped:
            raise Cancelled() from None

    @staticmethod
    def _inner(entry: PackedEntry) -> PurePosixPath:
        return PurePosixPath(entry.name.replace("\\", "/"))

    def disc(self) -> Optional[PackedDisc]:
        """The disc in it; None when it has none. SetupError when it has several."""
        programs = [entry for entry in self.entries if self._inner(entry).name.lower() in DiscFiles.PROGRAMS]
        images = [entry for entry in self.entries if self._inner(entry).suffix.lower() in self.IMAGE_ENDINGS]
        if len(images) > 1:
            raise SetupError("It has several discs in it. Unpack it, then add them.")
        if images:
            return PackedDisc((images[0],), None)
        if programs:
            program = min(programs, key=lambda entry: len(self._inner(entry).parts))
            folder = self._inner(program).parent
            return PackedDisc(tuple(entry for entry in self.entries if folder in self._inner(entry).parents), program,
                              folder)
        return None

    def read_program(self, disc: PackedDisc) -> Optional[DiscProgram]:
        try:
            if disc.program is not None:
                return DiscProgram(self._inner(disc.program).name.lower(),
                                   self.read_start(disc.program, DiscFiles.MOST_BYTES),
                                   tuple(self._inner(entry).relative_to(disc.folder).as_posix()
                                         for entry in disc.entries))
            stream = PackedStream(self._seven_zip, self.path, disc.entries[0].name)
            with PackedImage(self.path, stream) as image:
                name = next((name for name in DiscFiles.PROGRAMS if image.find(name)), None)
                if name is None:
                    return None
                files = tuple(entry.path for entry in image.files)
                return DiscProgram(name, image.read(name, DiscFiles.MOST_BYTES), files)
        except SevenZipError as error:
            raise SetupError(f"{self.CANT_OPEN}: {error}.") from None
        except SevenZipStopped:
            raise Cancelled() from None

    def read_start(self, entry: PackedEntry, count: int) -> bytes:
        stream = PackedStream(self._seven_zip, self.path, entry.name)
        try:
            return stream.read(min(count, entry.size))
        except SevenZipStopped:
            raise Cancelled() from None
        finally:
            stream.close()

    # ------------------------------------------------------------------ unpacking
    def unpack(self, entries: Tuple[PackedEntry, ...], below: PurePosixPath, folder: Path,
               progress: Callable[[float], None]) -> None:
        """Writes these files into `folder`, named as they are below `below`. 7-Zip gives them one after the other, in
        the archive's order, so the archive is gone through once."""
        chosen = set(entries)
        wanted = [entry for entry in self.entries if entry in chosen]
        whole, done = sum(entry.size for entry in wanted) or 1, 0
        try:
            with NameList(entry.name for entry in wanted) as names, \
                    self._seven_zip.run("x", "-so", names.switch, archive=self.path) as output:
                for entry in wanted:
                    target = folder / self._inner(entry).relative_to(below)
                    if ".." in target.parts or not is_within(target, folder):
                        raise SetupError(f"{self.path.name}: unsafe name in the archive ({entry.name})")
                    self._write(output, entry, target, lambda size, before=done: progress((before + size) / whole))
                    done += entry.size
        except SevenZipError as error:
            raise SetupError(f"{self.path.name}: {error}") from None
        except SevenZipStopped:
            raise Cancelled() from None

    def _write(self, output: ProgramOutput, entry: PackedEntry, target: Path, written: Callable[[int], None]) -> None:
        target.parent.mkdir(parents=True, exist_ok=True)
        checksum, size = 0, 0
        with open(target, "wb") as file:
            while size < entry.size:
                data = output.read(min(8 * MEGABYTE, entry.size - size))
                if not data:
                    break
                file.write(data)
                checksum = zlib.crc32(data, checksum)
                size += len(data)
                written(size)
        if size != entry.size or entry.checksum not in (None, checksum):
            raise SetupError(f"{self.path.name} is damaged: {entry.name} can't be unpacked whole.")


class SevenZipSource:
    """Gives the 7-Zip to use: the one this tool has, the system's, or one downloaded after the player said yes."""

    def __init__(self, find: Callable[[], Optional[Path]], download: Callable[[], Optional[Path]]) -> None:
        self._find = find
        self._download = download
        self._lock = threading.Lock()        # one question, however many archives wait for the answer

    def get(self, should_stop: Callable[[], bool], may_ask: bool) -> Optional[SevenZip]:
        with self._lock:
            program = self._find() or (self._download() if may_ask else None)
        return SevenZip(program, should_stop) if program else None
