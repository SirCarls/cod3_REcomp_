"""What an Xbox 360 downloads: map packs, small games and updates, each a package that holds files."""
from __future__ import annotations

import io
import struct
from typing import BinaryIO, List, Optional, Sequence

from ....stfs import BLOCK, MAGICS, StfsError, StfsPackage
from ...errors import ConversionError
from ...format_tables import FormatTables
from ..source_file import SourceFile
from .disc_file_system import DiscFile, DiscFileSystem
from .file_pieces import FilePieces
from .xbox_360_title import Xbox360Title


class PackageLabel:
    """The first part of every package: what kind it is, before anything in it is looked at."""
    WITHOUT_GUNS = FormatTables.read("file_kinds")["packages_without_guns"]
    KIND_AT, TITLE_AT, DATA_KIND_AT = 0x344, 0x354, 0x3A9
    SIZE = DATA_KIND_AT + 4
    DATA_IN_PARTS = 1
    UPDATE = "000b0000"

    def __init__(self, label: bytes) -> None:
        """label: the package's first SIZE bytes."""
        if len(label) < self.SIZE:
            raise ConversionError("an Xbox 360 package that is cut short")
        self.kind = f"{struct.unpack_from('>I', label, self.KIND_AT)[0]:08x}"
        self.is_in_parts = struct.unpack_from(">I", label, self.DATA_KIND_AT)[0] == self.DATA_IN_PARTS
        self.title = Xbox360Title.read(label, self.TITLE_AT, is_update=self.kind == self.UPDATE)

    @classmethod
    def of(cls, image: BinaryIO) -> "PackageLabel":
        image.seek(0)
        return cls(image.read(cls.SIZE))

    @classmethod
    def title_of(cls, file: SourceFile) -> Optional[Xbox360Title]:
        """What it says when the file is a package; None for any other file."""
        try:
            label = file.read_head(cls.SIZE)
            return cls(label).title if label.startswith(MAGICS) else None
        except ConversionError:
            return None

    @property
    def why_not_opened(self) -> str:
        """"" for one to be opened."""
        if self.kind in self.WITHOUT_GUNS:
            return f"an Xbox 360 package with {self.WITHOUT_GUNS[self.kind]}: there are no guns or arms in it"
        if self.is_in_parts:
            return ("only the label of an Xbox 360 package. What it holds is in the folder beside it that has the same "
                    "name with .data at its end; copy that one too")
        return ""


class OpenedPackage(StfsPackage):
    """The setup tool's reader of these packages, on a file that is open already."""

    def __init__(self, image: BinaryIO) -> None:
        self.f = image
        self.file_size = image.seek(0, io.SEEK_END)
        self._read_header()

    def pieces_of(self, entry) -> FilePieces:
        left, pieces = entry.size, []
        for block in self._chain(entry.start, entry.blocks, entry.consecutive):
            pieces.append((self._addr(block), min(BLOCK, left)))
            left -= pieces[-1][1]
            if not left:
                break
        if left:
            raise StfsError(f"{entry.path}: its blocks end {left} bytes early")
        return FilePieces(pieces)


class XboxPackage(DiscFileSystem):
    """Lists the files of a package from the Xbox marketplace."""
    KIND = "an Xbox 360 package"

    @classmethod
    def is_in(cls, image: BinaryIO) -> bool:
        image.seek(0)
        return image.read(4) in MAGICS

    @classmethod
    def files(cls, image: BinaryIO) -> List[DiscFile]:
        why = PackageLabel.of(image).why_not_opened
        if why:
            raise ConversionError(why)
        try:
            package = OpenedPackage(image)
            return [DiscFile(entry.path, package.pieces_of(entry)) for entry in package.entries() if not entry.is_dir]
        except StfsError as error:
            raise ConversionError(str(error)) from None

    @classmethod
    def title(cls, image: BinaryIO, files: Sequence[DiscFile]) -> Optional[Xbox360Title]:
        return PackageLabel.of(image).title
