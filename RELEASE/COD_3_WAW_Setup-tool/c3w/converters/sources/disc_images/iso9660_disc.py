"""CDs and DVDs as PCs and PlayStations use them (ISO 9660, with the longer names of Joliet where there are some)."""
from __future__ import annotations

import struct
from itertools import islice
from typing import BinaryIO, Iterator, List, NamedTuple, Optional, Set, Tuple

from ...errors import ConversionError
from ...safety_limits import SafetyLimits
from .disc_file_system import DiscFile, DiscFileSystem
from .file_pieces import FilePieces


class FolderRow(NamedTuple):
    """One row of a folder's table."""
    name: bytes
    start: int                        # in the image, in bytes
    size: int
    is_folder: bool
    goes_on: bool                     # the next row is another piece of the same file

    IS_FOLDER, GOES_ON = 0x02, 0x80   # bits of the row's flags
    NAME_AT = 33

    @classmethod
    def read(cls, data: bytes, at: int, block: int) -> "FolderRow":
        start, = struct.unpack_from("<I", data, at + 2)
        size, = struct.unpack_from("<I", data, at + 10)
        flags, name_length = data[at + 25], data[at + 32]
        # A row can have a block of its own in front of the file; no disc seen so far has one.
        return cls(data[at + cls.NAME_AT:at + cls.NAME_AT + name_length], (start + data[at + 1]) * block, size,
                   bool(flags & cls.IS_FOLDER), bool(flags & cls.GOES_ON))


class FolderTables:
    """Reads the folders' tables of one disc. A damaged disc can have a folder inside itself, or thousands that claim to
    be huge: each table is read once, and all of them together only up to a limit."""

    def __init__(self, image: BinaryIO, most_bytes: int) -> None:
        self._image = image
        self._bytes_left = most_bytes
        self._read: Set[int] = set()                         # where the tables start that were read

    def read(self, folder: FolderRow) -> bytes:
        """Nothing for a folder that was read before."""
        if folder.start in self._read:
            return b""
        self._read.add(folder.start)
        self._image.seek(folder.start)
        table = self._image.read(min(folder.size, self._bytes_left + 1))
        self._bytes_left -= len(table)
        if self._bytes_left < 0:
            raise ConversionError("a damaged CD or DVD image (its list of files is larger than any disc's)")
        return table


class Iso9660Disc(DiscFileSystem):
    """Lists the files of an ordinary disc image."""
    KIND = "a CD or DVD"
    SECTOR = 2048
    FIRST_DESCRIPTOR, MOST_DESCRIPTORS = 16, 32
    MAGIC = b"CD001"
    MAIN, WITH_LONG_NAMES, LAST = 1, 2, 255                 # kinds of descriptors
    JOLIET = (b"%/@", b"%/C", b"%/E")
    SMALLEST_ROW = 34
    ITSELF_AND_PARENT = (b"\0", b"\1")
    MOST_TABLE_BYTES = 64 * 1024 * 1024                     # of all folders; a full DVD's take less than one
    DEEPEST = 32

    @classmethod
    def is_in(cls, image: BinaryIO) -> bool:
        image.seek(cls.FIRST_DESCRIPTOR * cls.SECTOR + 1)
        return image.read(len(cls.MAGIC)) == cls.MAGIC

    @classmethod
    def files(cls, image: BinaryIO) -> List[DiscFile]:
        descriptor, encoding = cls._descriptor(image)
        block, = struct.unpack_from("<H", descriptor, 128)
        if not block:
            raise ConversionError("a damaged CD or DVD image")
        root = FolderRow.read(descriptor, 156, block)
        tables = FolderTables(image, cls.MOST_TABLE_BYTES)
        files = list(islice(cls._in_folder(tables, root, "", encoding, block), SafetyLimits.MOST_ARCHIVE_ENTRIES))
        if not files:
            raise ConversionError("a CD or DVD image without files in it that this tool can list")
        return files

    @classmethod
    def _descriptor(cls, image: BinaryIO) -> Tuple[bytes, str]:
        """The best descriptor of the disc, and how it writes names."""
        main: Optional[bytes] = None
        for number in range(cls.MOST_DESCRIPTORS):
            image.seek((cls.FIRST_DESCRIPTOR + number) * cls.SECTOR)
            data = image.read(cls.SECTOR)
            if len(data) < cls.SECTOR or data[1:6] != cls.MAGIC or data[0] == cls.LAST:
                break
            if data[0] == cls.WITH_LONG_NAMES and data[88:91] in cls.JOLIET:
                return data, "utf-16-be"
            if data[0] == cls.MAIN and main is None:
                main = data
        if main is None:
            raise ConversionError("a damaged CD or DVD image")
        return main, "latin-1"

    @classmethod
    def _in_folder(cls, tables: "FolderTables", folder: FolderRow, path: str, encoding: str,
                   block: int) -> Iterator[DiscFile]:
        if path.count("/") >= cls.DEEPEST:
            return
        pieces: List[Tuple[int, int]] = []
        for row in cls._rows(tables.read(folder), block):
            name = path + cls._name(row.name, encoding)
            if row.is_folder:
                yield from cls._in_folder(tables, row, name + "/", encoding, block)
                continue
            pieces.append((row.start, row.size))
            if not row.goes_on:
                yield DiscFile(name, FilePieces(pieces))
                pieces = []

    @classmethod
    def _rows(cls, data: bytes, block: int) -> Iterator[FolderRow]:
        at = 0
        while at + cls.SMALLEST_ROW <= len(data):
            length = data[at]
            if not length:                                  # no row crosses a sector: the rest of this one is empty
                at = (at // cls.SECTOR + 1) * cls.SECTOR
                continue
            if length < cls.SMALLEST_ROW or at + length > len(data) or FolderRow.NAME_AT + data[at + 32] > length:
                raise ConversionError("a damaged CD or DVD image")
            row = FolderRow.read(data, at, block)
            if row.name not in cls.ITSELF_AND_PARENT:
                yield row
            at += length

    @staticmethod
    def _name(raw: bytes, encoding: str) -> str:
        """The name without the version number that these discs put behind it ("GAME.DAT;1")."""
        name = raw.decode(encoding, errors="replace").rsplit(";", 1)[0]
        return (name[:-1] if name.endswith(".") else name).replace("/", "_").replace("\\", "_")
