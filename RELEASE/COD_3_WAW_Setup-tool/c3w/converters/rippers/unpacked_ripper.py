"""A ripper's download, unpacked once into a folder of our own."""
from __future__ import annotations

import hashlib
import os
import posixpath
import shutil
import tarfile
import tempfile
import zipfile
from fnmatch import fnmatchcase
from pathlib import Path
from typing import BinaryIO, Callable, Iterator, Tuple

from ..errors import ConversionError
from ..safety_limits import SafetyLimits


class UnpackedRipper:
    """Each download gets a folder named after its content, so a newer version lies beside an older one."""
    # Of no use for what this tool does with a ripper: what helps its makers find faults, and what fetches or starts
    # something by itself.
    LEFT_OUT = ("*.pdb", "*updater*.exe")
    ENDINGS = (".zip", ".tar.gz", ".tgz", ".tar.xz", ".tar.bz2", ".tar")          # what makers pack rippers in
    UNREADABLE = (OSError, EOFError, tarfile.TarError, zipfile.BadZipFile, RuntimeError, ValueError)
    PROGRAM_STARTS = (b"\x7fELF", b"#!", b"\xcf\xfa\xed\xfe", b"\xca\xfe\xba\xbe")     # Linux, script, macOS

    def __init__(self, archive: Path, rippers: Path) -> None:
        """rippers: where the folders of all rippers are."""
        self._archive = archive
        self._rippers = rippers
        self._unpacked_bytes = 0

    def folder(self) -> Path:
        """The folder with its files; they are unpacked when they aren't there yet."""
        try:
            with open(self._archive, "rb") as file:
                digest = hashlib.sha256()
                for piece in iter(lambda: file.read(1 << 20), b""):
                    digest.update(piece)
        except OSError as error:
            raise ConversionError(f"{self._archive.name} can't be read ({error.strerror})") from None
        folder = self._rippers / digest.hexdigest()[:16]
        if not folder.is_dir():
            self._unpack_to(folder)
        return folder

    def _unpack_to(self, folder: Path) -> None:
        """Into a folder of another name first: one that was stopped half-way is never taken for a whole one."""
        self._rippers.mkdir(parents=True, exist_ok=True)
        unfinished = Path(tempfile.mkdtemp(prefix="unfinished-", dir=self._rippers))
        self._unpacked_bytes = 0
        try:
            for count, (name, copy_to) in enumerate(self._files()):
                if count == SafetyLimits.MOST_ARCHIVE_ENTRIES:
                    raise ValueError("it holds far more files than any ripper")
                target = unfinished.joinpath(*name.split("/"))
                target.parent.mkdir(parents=True, exist_ok=True)
                with open(target, "wb") as file:
                    copy_to(file)
                if os.name != "nt" and self._is_a_program(target):
                    target.chmod(0o755)           # some makers' archives don't say that a program is one
            os.replace(unfinished, folder)
        except self.UNREADABLE as error:
            reason = "it is no .zip or .tar archive" if isinstance(error, tarfile.ReadError) else error
            raise ConversionError(f"{self._archive.name} can't be unpacked ({reason}): download it again") from None
        finally:
            shutil.rmtree(unfinished, ignore_errors=True)

    def _files(self) -> Iterator[Tuple[str, Callable[[BinaryIO], None]]]:
        """(name, what copies its content into an open file) of the plain files; links and the like are left out."""
        if zipfile.is_zipfile(self._archive):
            with zipfile.ZipFile(self._archive) as archive:
                for entry in archive.infolist():
                    if not entry.is_dir() and self._is_wanted(entry.filename):
                        yield entry.filename, lambda file, entry=entry: self._copy(archive.open(entry), file)
            return
        with tarfile.open(self._archive) as archive:
            for member in archive:
                if member.isfile() and self._is_wanted(member.name):
                    yield member.name, lambda file, member=member: self._copy(archive.extractfile(member), file)

    def _copy(self, packed: BinaryIO, file: BinaryIO) -> None:
        """Counts what really comes out: what an archive says of its sizes may not be true."""
        with packed:
            for piece in iter(lambda: packed.read(1 << 20), b""):
                self._unpacked_bytes += len(piece)
                if self._unpacked_bytes > SafetyLimits.LARGEST_RIPPER_BYTES:
                    raise ValueError("it unpacks to far more than any ripper")
                if shutil.disk_usage(self._rippers).free - len(piece) < SafetyLimits.LEAST_FREE_ON_DISK:
                    raise ValueError("there isn't room on the disk")
                file.write(piece)

    @classmethod
    def _is_a_program(cls, path: Path) -> bool:
        with open(path, "rb") as file:
            return file.read(4).startswith(cls.PROGRAM_STARTS)

    @classmethod
    def _is_wanted(cls, name: str) -> bool:
        parts = name.split("/")
        if name.startswith("/") or ".." in parts or "\\" in name or ":" in name:
            raise ValueError(f"{name} leads out of its folder")
        return not any(fnmatchcase(posixpath.basename(name).lower(), pattern) for pattern in cls.LEFT_OUT)
