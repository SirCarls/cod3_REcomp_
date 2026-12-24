"""Made-up disc images and console packages for the tests: no byte of them comes from a game."""
from __future__ import annotations

import struct
from typing import Dict, List, Tuple

SECTOR = 2048


def padded(data: bytes, size: int) -> bytes:
    """Up to the next multiple of `size`, with zeros."""
    return data + bytes(-len(data) % size)


class Folders:
    """Turns {"a/b.txt": bytes} into folders of folders and files, the way discs keep them."""

    @staticmethod
    def of(files: Dict[str, bytes]) -> dict:
        top: dict = {}
        for path, data in files.items():
            *folders, name = path.split("/")
            place = top
            for folder in folders:
                place = place.setdefault(folder, {})
            place[name] = data
        return top


class MadeUpXboxDisc:
    """An Xbox disc image. partition: where its game part starts; the film part in front is left empty."""
    MAGIC = b"MICROSOFT*XBOX*MEDIA"
    DESCRIPTOR, FIRST_FREE = 32, 40                          # sectors
    IS_FOLDER = 0x10

    def __init__(self, files: Dict[str, bytes], partition: int = 0) -> None:
        self._sectors = bytearray()
        start, size = self._put_folder(Folders.of(files))
        head = self.MAGIC + struct.pack("<II", start, size)
        head = head.ljust(0x7EC, b"\0") + self.MAGIC
        self.data = bytes(partition + self.DESCRIPTOR * SECTOR) + head.ljust((self.FIRST_FREE - self.DESCRIPTOR) *
                                                                            SECTOR, b"\0") + bytes(self._sectors)

    def _put(self, data: bytes) -> int:
        start = self.FIRST_FREE + len(self._sectors) // SECTOR
        self._sectors += padded(data, SECTOR)
        return start

    def _put_folder(self, folder: dict) -> Tuple[int, int]:
        rows: List[bytes] = []
        for name, content in folder.items():
            is_folder = isinstance(content, dict)
            start, size = self._put_folder(content) if is_folder else (self._put(content), len(content))
            rows.append(struct.pack("<IIBB", start, size, self.IS_FOLDER * is_folder, len(name)) + name.encode())
        table = b""
        for number, row in enumerate(rows):                  # each row's right branch is the next row
            length = len(padded(bytes(4) + row, 4))
            right = (len(table) + length) // 4 if number + 1 < len(rows) else 0
            table += padded(struct.pack("<HH", 0, right) + row, 4)
        return self._put(table), len(table)


class MadeUpDvd:
    """A disc as PCs and PlayStations use them. long_names: with the second list of names that Windows reads."""
    FIRST_DESCRIPTOR, FIRST_FREE = 16, 24

    def __init__(self, files: Dict[str, bytes], long_names: bool = False, piece: int = 1 << 20) -> None:
        """piece: files longer than this lie on the disc in pieces of this size."""
        self._sectors = bytearray()
        self._piece = piece
        folders = Folders.of(files)
        descriptors = [self._descriptor(1, self._folder(folders, "ascii"), b"")]
        if long_names:
            descriptors.append(self._descriptor(2, self._folder(folders, "utf-16-be"), b"%/E"))
        descriptors.append((b"\xffCD001\1").ljust(SECTOR, b"\0"))
        front = bytes(self.FIRST_DESCRIPTOR * SECTOR) + b"".join(descriptors)
        self.data = front.ljust(self.FIRST_FREE * SECTOR, b"\0") + bytes(self._sectors)

    def _put(self, data: bytes) -> int:
        start = self.FIRST_FREE + len(self._sectors) // SECTOR
        self._sectors += padded(data, SECTOR)
        return start

    @staticmethod
    def _row(name: bytes, start: int, size: int, flags: int) -> bytes:
        row = struct.pack("<BIIII", 0, start, 0, size, 0) + bytes(7) + bytes([flags]) + bytes(6)
        row += bytes([len(name)]) + name
        row += bytes(len(row) % 2 == 0)                      # with its length in front, an even number of bytes
        return bytes([len(row) + 1]) + row

    def _folder(self, folder: dict, encoding: str) -> bytes:
        """The row that names this folder; its name is that of the top folder."""
        rows = [self._row(b"\0", 0, 0, 2), self._row(b"\1", 0, 0, 2)]
        for name, content in folder.items():
            if isinstance(content, dict):
                row = self._folder(content, encoding)
                start, size = struct.unpack_from("<I", row, 2)[0], struct.unpack_from("<I", row, 10)[0]
                rows.append(self._row(name.encode(encoding), start, size, 2))
                continue
            shown = (name if encoding != "ascii" else name.upper() + ";1").encode(encoding)
            pieces = [content[at:at + self._piece] for at in range(0, len(content), self._piece)] or [b""]
            for number, data in enumerate(pieces):
                rows.append(self._row(shown, self._put(data), len(data), 0x80 * (number + 1 < len(pieces))))
        table = b""
        for row in rows:                                     # no row crosses a sector
            if len(table) % SECTOR + len(row) > SECTOR:
                table = padded(table, SECTOR)
            table += row
        return self._row(b"\0", self._put(table), len(padded(table, SECTOR)), 2)

    @staticmethod
    def _descriptor(kind: int, top_folder: bytes, escape: bytes) -> bytes:
        data = bytearray(SECTOR)
        data[0:7] = bytes([kind]) + b"CD001\1"
        data[88:88 + len(escape)] = escape
        struct.pack_into("<H", data, 128, SECTOR)
        data[156:156 + len(top_folder)] = top_folder
        return bytes(data)


def made_up_title(game: int, edition: int = 1, version: int = 1, disc: int = 1, discs: int = 1) -> bytes:
    """What Xbox 360 programs and packages have in them about their game."""
    return struct.pack(">4I4B", edition, version, 0, game, 0, 0, disc, discs)


def made_up_xex(title: bytes, regions: int = 0xFFFFFFFF, facts: int = 3) -> bytes:
    """An Xbox 360 program's head: a list of facts, one of which is the title, and the security part with the
    regions."""
    security, title_at = 0x100, 0x400
    head = bytearray(0x1000)
    struct.pack_into(">4s5I", head, 0, b"XEX2", 1, len(head), 0, security, facts)
    for number in range(facts):
        fact = (0x00040006, title_at) if number == facts - 1 else (0x00010001 + number, 7)
        struct.pack_into(">2I", head, 0x18 + 8 * number, *fact)
    struct.pack_into(">I", head, security + 0x178, regions)
    head[title_at:title_at + len(title)] = title
    return bytes(head)


class MadeUpXboxPackage:
    """What an Xbox 360 downloads. scattered: each file's blocks lie apart, and the package's table says where."""
    BLOCK, FIRST = 0x1000, 0xA000
    HEADER_SIZE = 0x971A
    IN_ONE_PIECE = 0x40
    END = 0xFFFFFF

    MAP_PACK, UPDATE = 0x00000002, 0x000B0000

    def __init__(self, files: Dict[str, bytes], scattered: bool = False, magic: bytes = b"LIVE", kind: int = MAP_PACK,
                 title: bytes = bytes(24)) -> None:
        """title: what made_up_title gives."""
        self._kind, self._title = kind, title
        self._blocks: List[bytes] = [b""]                    # the first holds the list of files
        self._next: List[int] = [self.END]
        rows: List[bytes] = []
        folders: Dict[str, int] = {}
        for path, data in files.items():
            *above, name = path.split("/")
            parent = -1
            for depth, folder in enumerate(above):
                key = "/".join(above[:depth + 1])
                if key not in folders:
                    folders[key] = len(rows)
                    rows.append(self._row(folder, 0x80, 0, 0, parent, 0))
                parent = folders[key]
            pieces = [data[at:at + self.BLOCK] for at in range(0, len(data), self.BLOCK)]
            start = self._put(pieces, scattered)
            rows.append(self._row(name, 0 if scattered else self.IN_ONE_PIECE, len(pieces), start, parent, len(data)))
        self._blocks[0] = b"".join(rows)
        self.data = self._head(magic) + self._table() + b"".join(padded(block, self.BLOCK) or bytes(self.BLOCK)
                                                                 for block in self._blocks)

    def _put(self, pieces: List[bytes], scattered: bool) -> int:
        start = len(self._blocks)
        for number, piece in enumerate(pieces):
            self._blocks.append(piece)
            step = 2 if scattered else 1
            self._next.append(len(self._blocks) - 1 + step if number + 1 < len(pieces) else self.END)
            if scattered:
                self._blocks.append(b"something else")
                self._next.append(self.END)
        return start

    @staticmethod
    def _row(name: str, kind: int, blocks: int, start: int, parent: int, size: int) -> bytes:
        count = blocks.to_bytes(3, "little")
        return (name.encode().ljust(0x28, b"\0") + bytes([kind | len(name)]) + count + count +
                start.to_bytes(3, "little") + struct.pack(">hI", parent, size)).ljust(0x40, b"\0")

    def _head(self, magic: bytes) -> bytes:
        head = bytearray(self.FIRST)
        head[:4] = magic
        struct.pack_into(">2I", head, 0x340, self.HEADER_SIZE, self._kind)
        head[0x354:0x354 + len(self._title)] = self._title
        head[0x379], head[0x37B] = 0x24, 1                   # 1: one copy of each table
        struct.pack_into("<H", head, 0x37C, 1)               # the list of files has one block, the first
        struct.pack_into(">I", head, 0x379 + 0x1C, len(self._blocks))
        return bytes(head)

    def _table(self) -> bytes:
        rows = b"".join(bytes(21) + following.to_bytes(3, "big") for following in self._next)
        return rows.ljust(self.BLOCK, b"\0")


class MadeUpPackageParts:
    """An Xbox disc as an Xbox 360 keeps it: a label, and a folder of parts with checksums among the data.
    starts_at: how much of the disc's empty start the package leaves out."""

    def __init__(self, disc: bytes, run: int, runs_in_part: int, starts_at: int = 0) -> None:
        data, checksums, part_size = disc[starts_at:], b"\xcc" * 0x1000, run * runs_in_part
        self.parts = [checksums + b"".join(checksums + data[at:at + run]
                                           for at in range(start, min(len(data), start + part_size), run))
                      for start in range(0, len(data), part_size)]
        label = bytearray(0x971A)
        label[:4] = b"LIVE"
        struct.pack_into(">I", label, 0x344, 0x7000)
        struct.pack_into(">I", label, 0x3A9, 1)
        self.label = bytes(label)

    def files(self, name: str) -> Dict[str, bytes]:
        return {name: self.label, **{f"{name}.data/Data{number:04}": part for number, part in enumerate(self.parts)}}
