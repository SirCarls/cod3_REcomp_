"""Files inside disc images and the packages an Xbox 360 downloads (see disc_images). What an image is, its bytes say:
an ending such as .iso only says where to look."""
from __future__ import annotations

import re
from pathlib import Path
from typing import BinaryIO, Callable, Iterator, Optional

from ..errors import ConversionError
from .archive import Archive, ArchiveEntry
from .disc_images.disc_images import DiscImages
from .disc_images.file_view import FileView
from .disc_images.xbox_360_title import Xbox360Title
from .source_file import SourceFile


class DiscImageSource(Archive):
    """The files in a disc image or in a package an Xbox 360 downloaded."""
    ENDINGS = (".iso", ".img", ".xiso")
    # An Xbox 360 keeps a package under its game's number and the number of its kind, and the package has no ending:
    # "415607e6/00000002/4a3c...". Downloads of map packs keep these folders.
    IN_CONSOLE_FOLDERS = re.compile(r"(?:^|/)[0-9a-f]{8}/[0-9a-f]{8}/[^/]+$", re.IGNORECASE)
    READS_ANYWHERE = True
    PACKAGE_NAME = re.compile(r"(?:^|/)[0-9a-f]{16,42}$", re.IGNORECASE)

    def __init__(self, shown_as: str, get_image: Callable[[], BinaryIO], lies_in: Optional[SourceFile] = None,
                 note_title: Callable[[Xbox360Title], None] = lambda _title: None, stays_open: bool = False) -> None:
        """get_image: gives the opened image, each time a file of it is read (see kept_open.py).
        note_title: is told what the image says it is, when it says so.
        stays_open: the image is kept open for the whole import, so its files can be read where they lie."""
        super().__init__(shown_as, lies_in)
        self._get_image = get_image
        self._note_title = note_title
        self._stays_open = stays_open

    @classmethod
    def sounds_like_one(cls, path: str) -> bool:
        return (path.lower().endswith(cls.ENDINGS) or bool(cls.IN_CONSOLE_FOLDERS.search(path))
                or bool(cls.PACKAGE_NAME.search(path)))

    @classmethod
    def is_archive(cls, path: Path) -> bool:
        """Whether this file on the disk is an image or a package that can be opened."""
        if not cls.sounds_like_one(path.as_posix()) or path.is_symlink() or not path.is_file():
            return False
        try:
            with open(path, "rb") as image:
                return DiscImages.kind_of(image) is not None
        except OSError:
            return False

    def _entries(self) -> Iterator[ArchiveEntry]:
        image = self._get_image()
        try:
            kind = DiscImages.kind_of(image)
            if kind is None:
                raise ConversionError("is no disc image or Xbox 360 package this tool knows")
            files = kind.files(image)
            self.title = kind.title(image, files)
            if self.title is not None:
                self._note_title(self.title)
            for file in files:
                yield ArchiveEntry(file.path, file.pieces.size, file.pieces)
        except OSError as error:
            raise ConversionError(f"can't be read ({error.strerror})") from None

    def _source_file(self, path: str, entry: ArchiveEntry) -> SourceFile:
        file = super()._source_file(path, entry)
        if self._stays_open:
            file.open_view = lambda: FileView(self._get_image(), entry.own)
        return file

    def _pieces(self, entry: ArchiveEntry) -> Iterator[bytes]:
        for start in range(0, entry.size, self.PIECE):
            yield self._read_part(entry, start, self.PIECE)

    def _read(self, entry: ArchiveEntry, count: int) -> bytes:
        return self._read_part(entry, 0, count)

    def _read_part(self, entry: ArchiveEntry, start: int, count: int) -> bytes:
        try:
            return entry.own.read(self._get_image(), start, count)
        except OSError as error:
            raise ConversionError(f"can't be read ({error.strerror})") from None
