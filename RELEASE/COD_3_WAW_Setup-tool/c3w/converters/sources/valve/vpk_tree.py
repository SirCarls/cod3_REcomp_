"""The list of files at the start of a .vpk archive ("pak01_dir.vpk").

Its layout is Valve's own description (docs/SOURCES.md). The files are sorted by ending, then by folder, then by name,
and each of these is written once: a row of texts, each ended by a 0 byte, with an empty one behind the last of its
kind. A name is followed by where the file lies."""
from __future__ import annotations

import struct
from typing import BinaryIO, Iterator, NamedTuple

from ...errors import ConversionError


class VpkPlace(NamedTuple):
    """Where one file of the archive lies."""
    checksum: int                 # CRC-32 of the whole file
    first_bytes: bytes            # kept in the list itself, so a game can see what the file is without opening a part
    part: int                     # the number of the part that holds the rest; IN_THE_LIST_FILE: behind the list
    start: int
    count: int

    @property
    def size(self) -> int:
        return len(self.first_bytes) + self.count


class VpkTree:
    """The list of one archive, held in memory."""
    MAGIC = b"\x34\x12\xaa\x55"
    IN_THE_LIST_FILE = 0x7FFF
    HEADER_BYTES = {1: 12, 2: 28}
    TITANFALL = 0x00030002        # Respawn's own kind: the same first bytes, and another layout behind them
    LARGEST = 256 * 1024 * 1024   # Counter-Strike 2's is about 10 MB
    NOTHING = b" "                # how a file without an ending, or outside every folder, is written
    ROW = struct.Struct("<IHHIIH")
    ROW_END = 0xFFFF

    def __init__(self, tree: bytes, files_start: int) -> None:
        self._tree = tree
        self.files_start = files_start             # in the list's own file, of what lies behind the list

    @classmethod
    def read(cls, file: BinaryIO) -> "VpkTree":
        file.seek(0)
        head = file.read(12)
        if len(head) < 12 or not head.startswith(cls.MAGIC):
            raise ConversionError("no .vpk archive's list of files")
        version, tree_bytes = struct.unpack_from("<II", head, 4)
        if version == cls.TITANFALL:
            raise ConversionError("a .vpk of Titanfall or Apex Legends, which are packed in a way of their own that "
                                  "this tool doesn't open: export the pictures and pick the folder they were saved in")
        if version not in cls.HEADER_BYTES:
            raise ConversionError(f"a .vpk of version {version}, which is not known")
        if tree_bytes > cls.LARGEST:
            raise ConversionError("a .vpk whose list is far too long: a damaged file")
        file.seek(cls.HEADER_BYTES[version])
        tree = file.read(tree_bytes)
        if len(tree) < tree_bytes:
            raise ConversionError("a .vpk that is cut off in its list of files")
        return cls(tree, cls.HEADER_BYTES[version] + tree_bytes)

    def files(self) -> Iterator[tuple]:
        """(path, VpkPlace) of each file."""
        try:
            yield from self._files()
        except (ValueError, struct.error):                     # a text without an end; a row that is cut off
            raise ConversionError("a .vpk with a damaged list of files") from None

    def _files(self) -> Iterator[tuple]:
        at = 0
        while True:
            ending, at = self._text(at)
            if not ending:
                return
            dot_and_ending = "" if ending == self.NOTHING else "." + self._as_text(ending)
            while True:
                folder, at = self._text(at)
                if not folder:
                    break
                start = "" if folder == self.NOTHING else self._as_text(folder) + "/"
                while True:
                    name, at = self._text(at)
                    if not name:
                        break
                    place, at = self._place(at)
                    yield start + ("" if name == self.NOTHING else self._as_text(name)) + dot_and_ending, place

    def _text(self, at: int) -> tuple:
        end = self._tree.index(b"\0", at)
        return self._tree[at:end], end + 1

    @staticmethod
    def _as_text(name: bytes) -> str:
        return name.decode("utf-8", "replace")

    def _place(self, at: int) -> tuple:
        checksum, first_count, part, start, count, row_end = self.ROW.unpack_from(self._tree, at)
        at += self.ROW.size
        first_bytes = self._tree[at:at + first_count]
        if row_end != self.ROW_END or len(first_bytes) < first_count:
            raise ValueError
        return VpkPlace(checksum, first_bytes, part, start, count), at + first_count
