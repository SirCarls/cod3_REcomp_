"""Whether a file holds other files, and which reader looks inside it."""
from __future__ import annotations

import posixpath
import zipfile
from enum import Enum
from pathlib import Path
from typing import List, Optional

from ..errors import ConversionError
from .archive_parts import ArchiveParts
from .disc_image_source import DiscImageSource
from .disc_images.disc_images import DiscImages
from .disc_images.package_parts import PackageParts
from .file_kinds import FileKind, FileKinds
from .joined_files import JoinedFiles
from .source_file import SourceFile


class FileHolder(Enum):
    """The readers of files that hold files. The names are those in tables/file_kinds.json."""
    ZIP = "zip"
    RAR = "rar"
    SEVEN_ZIP = "seven_zip"
    DISC_IMAGE = "disc_image"
    PACKAGE_PARTS = "package_parts"
    VPK = "vpk"

    @classmethod
    def on_disk(cls, path: Path) -> Optional["FileHolder"]:
        """By the file's bytes. Its name only says which files need no look: films, programs, pictures."""
        kind = FileKinds.by_ending(path.suffix.lower())
        if cls._needs_no_look(path.as_posix(), kind) or path.is_symlink() or not path.is_file():
            return None
        try:
            with JoinedFiles.opened(cls._cut_plainly(path)) as file:
                if PackageParts.number_of(path.as_posix()) is not None:
                    return cls.PACKAGE_PARTS if PackageParts.is_first_of_a_disc(file) else None
                by_start = FileKinds.by_start(file.read(FileKinds.HEAD))
                if by_start is None and DiscImages.kind_of(file) is not None:
                    return cls.DISC_IMAGE
        except OSError:
            return None
        if by_start is None and kind is not None and kind.holds_files == cls.ZIP.value and zipfile.is_zipfile(path):
            return cls.ZIP                       # with something in front, as a program that unpacks itself has
        return cls._of(by_start)

    @staticmethod
    def _cut_plainly(path: Path) -> List[Path]:
        """All parts of an image that was cut: what tells its kind can lie in a later one."""
        if ArchiveParts.before_the_cut(path.name) == path.name:
            return [path]
        try:
            return ArchiveParts.on_disk(path)
        except ConversionError:
            return [path]                        # the player is told what is missing when it is opened

    @classmethod
    def in_archive(cls, file: SourceFile) -> Optional["FileHolder"]:
        """By its name, as an archive's list has it; by its bytes when the name says nothing and that is quick."""
        by_name = cls.by_name(file.path)
        if by_name is None and file.has_quick_head and FileKinds.tells_nothing(file.ending):
            try:
                return cls._of(FileKinds.by_start(file.read_head(FileKinds.HEAD)))
            except ConversionError:
                return None                      # whoever wants the file is told when it is read
        return by_name

    @classmethod
    def by_name(cls, path: str) -> Optional["FileHolder"]:
        path = path if cls.is_a_later_part(path) else ArchiveParts.before_the_cut(path)
        kind = FileKinds.by_ending(posixpath.splitext(path)[1].lower())
        if PackageParts.number_of(path) == 0:
            return cls.PACKAGE_PARTS
        if DiscImageSource.sounds_like_one(path):
            return cls.DISC_IMAGE
        return None if cls._needs_no_look(path, kind) else cls._of(kind)

    @staticmethod
    def is_a_later_part(path: str) -> bool:
        """True for a file that is opened together with the first of its kind: it is no archive of its own."""
        return ArchiveParts.is_a_later_one(path) or bool(PackageParts.number_of(path))

    @classmethod
    def _needs_no_look(cls, path: str, kind: Optional[FileKind]) -> bool:
        return (posixpath.splitext(path)[1].lower() in FileKinds.LEFT_ALONE or cls.is_a_later_part(path)
                or (kind is not None and kind.holds_files is None))

    @classmethod
    def _of(cls, kind: Optional[FileKind]) -> Optional["FileHolder"]:
        return cls(kind.holds_files) if kind is not None and kind.holds_files is not None else None
