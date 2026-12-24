"""Small made-up files of Valve's games for the converter tests. Nothing here comes from a game: every byte is built
below."""
import struct
import zlib
from typing import Any, Dict, List, Tuple


class TestVpk:
    """A .vpk archive: all in one file, or a list and numbered parts beside it."""

    @classmethod
    def file(cls, files: Dict[str, bytes], version: int = 2, first_bytes: int = 0) -> bytes:
        return cls._list(files, version, first_bytes, 0x7FFF)[0]

    @classmethod
    def with_part(cls, files: Dict[str, bytes], version: int = 2, first_bytes: int = 0) -> Tuple[bytes, bytes]:
        """("pak01_dir.vpk", "pak01_000.vpk")"""
        return cls._list(files, version, first_bytes, 0)

    @classmethod
    def _list(cls, files, version, first_bytes, part) -> Tuple[bytes, bytes]:
        by_place: Dict[str, Dict[str, Dict[str, bytes]]] = {}
        for path, data in files.items():
            folder, _, name = path.rpartition("/")
            stem, dot, ending = name.rpartition(".")
            by_place.setdefault(ending if dot else " ", {}).setdefault(folder or " ", {})[stem if dot else name] = data
        tree, body = b"", b""
        for ending, folders in by_place.items():
            tree += cls._text(ending)
            for folder, names in folders.items():
                tree += cls._text(folder)
                for name, data in names.items():
                    rest = data[first_bytes:]
                    tree += cls._text(name) + struct.pack("<IHHIIH", zlib.crc32(data), len(data) - len(rest), part,
                                                          len(body), len(rest), 0xFFFF) + data[:first_bytes]
                    body += rest
                tree += b"\0"
            tree += b"\0"
        tree += b"\0"
        header = struct.pack("<III", 0x55AA1234, version, len(tree))
        if version == 2:
            header += struct.pack("<4I", len(body) if part else 0, 0, 0, 0)
        return header + tree + (body if part else b""), body

    @staticmethod
    def _text(text: str) -> bytes:
        return text.encode() + b"\0"


class TestVtf:
    """A .vtf picture. levels: the smallest first, each with all its frames."""
    RGBA, BC1, BGRA, BC3 = 0, 13, 12, 15

    @staticmethod
    def file(width: int, height: int, picture_format: int, levels: List[bytes], frames: int = 1, flags: int = 0,
             version: int = 2) -> bytes:
        header = bytearray(80)
        header[:4] = b"VTF\0"
        struct.pack_into("<3I", header, 4, 7, version, 80)
        struct.pack_into("<HHIHH", header, 16, width, height, flags, frames, 0)
        struct.pack_into("<f3f", header, 32, 0.0, 0.5, 0.5, 0.5)
        struct.pack_into("<fIBIBB", header, 48, 1.0, picture_format, len(levels), 0xFFFFFFFF, 0, 0)
        struct.pack_into("<H", header, 63, 1)
        return bytes(header) + b"".join(levels)


class TestLz4:
    """Packs a block: what the last bytes were is repeated, all else kept."""
    WINDOW, SHORTEST = 65535, 4

    @classmethod
    def block(cls, data: bytes) -> bytes:
        out, kept_from, at, seen = bytearray(), 0, 0, {}
        while at + 12 < len(data):
            key = data[at:at + cls.SHORTEST]
            before, seen[key] = seen.get(key), at
            if before is None or at - before > cls.WINDOW:
                at += 1
                continue
            count = cls.SHORTEST
            while at + count < len(data) - 5 and data[before + count] == data[at + count]:
                count += 1
            out += cls._step(data[kept_from:at], at - before, count)
            at += count
            kept_from = at
        return bytes(out + cls._step(data[kept_from:], 0, 0))

    @classmethod
    def _step(cls, kept: bytes, back: int, count: int) -> bytes:
        repeat = count - cls.SHORTEST if back else 0
        out = bytes([min(15, len(kept)) << 4 | min(15, repeat)]) + cls._more(len(kept)) + kept
        return out + struct.pack("<H", back) + cls._more(repeat) if back else out

    @staticmethod
    def _more(count: int) -> bytes:
        return b"" if count < 15 else b"\xff" * ((count - 15) // 255) + bytes([(count - 15) % 255])


class TestResource:
    """The outside of a file of the Source 2 engine."""

    @staticmethod
    def file(blocks: Dict[bytes, bytes], behind: bytes = b"") -> bytes:
        rows, body, at = b"", b"", 16 + 12 * len(blocks)
        for number, (name, data) in enumerate(blocks.items()):
            row = 16 + 12 * number
            rows += name + struct.pack("<II", at + len(body) - (row + 4), len(data))
            body += data
        whole = struct.pack("<HHII", 12, 1, 8, len(blocks)) + rows + body
        return struct.pack("<I", len(whole) + 4) + whole + behind


class TestVtex:
    """A .vtex_c picture. levels: the full-size one first."""
    BC1, BC3, RGBA, BC7, TWO_CHANNELS = 1, 2, 4, 20, 21

    @staticmethod
    def file(width: int, height: int, picture_format: int, levels: List[bytes], pack: bool = False, flags: int = 0,
             depth: int = 1) -> bytes:
        kept = [TestLz4.block(level) if pack else level for level in levels]
        header = struct.pack("<HH4f", 1, flags, 0.5, 0.5, 0.5, 1.0) + struct.pack(
            "<HHHBBIII", width, height, depth, picture_format, len(levels), 0, 8 if pack else 0, 1 if pack else 0)
        if pack:                              # one extra: the levels' packed sizes, placed from its own field on
            header += struct.pack("<III", 4, 8, 12 + 4 * len(kept))
            header += struct.pack("<III", 1, 8, len(kept)) + struct.pack(f"<{len(kept)}I", *map(len, kept))
        return TestResource.file({b"RERL": b"\0" * 8, b"DATA": header}, b"".join(reversed(kept)))


class ShortList(list):
    """A list of numbers of one kind with less than 256 of them, which is kept in a shorter way."""


class ListElsewhere(list):
    """The same, its numbers kept in the first of version 5's two parts."""


class TestKeyValues3:
    """A packed list of settings, version 4 or 5, from dicts, lists, texts and numbers."""
    END = b"\x00\xdd\xee\xff"

    def __init__(self, version: int) -> None:
        self._version = version
        self._rows: Dict[int, bytes] = {1: b"", 2: b"", 4: b"", 8: b""}
        self._elsewhere: Dict[int, bytes] = {4: b"", 8: b""}
        self._types = b""
        self._texts: List[str] = []
        self._object_sizes: List[int] = []

    @classmethod
    def file(cls, value: Any, version: int = 5, pack: bool = True) -> bytes:
        writer = cls(version)
        writer._add(value)
        return (writer._whole_4 if version == 4 else writer._whole_5)(pack)

    def _add(self, value: Any) -> None:
        if value is None:
            self._types += b"\x01"
        elif value is True or value is False:
            self._types += b"\x0d" if value else b"\x0e"
        elif isinstance(value, str):
            self._types += b"\x86\x01" if value.endswith((".vmat", ".vtex")) else b"\x06"     # (a path is marked)
            self._add_text(value)
        elif isinstance(value, int):
            self._types += b"\x0b"
            self._rows[4] += struct.pack("<i", value)
        elif isinstance(value, float):
            self._types += {0.0: b"\x11", 1.0: b"\x12"}.get(value, b"\x05")
            self._rows[8] += b"" if value in (0.0, 1.0) else struct.pack("<d", value)
        elif isinstance(value, dict):
            self._add_object(value)
        elif isinstance(value, (ShortList, ListElsewhere)):
            is_elsewhere = isinstance(value, ListElsewhere)
            self._types += (b"\x19" if is_elsewhere else b"\x18") + b"\x13"
            self._rows[1] += bytes([len(value)])
            (self._elsewhere if is_elsewhere else self._rows)[4] += struct.pack(f"<{len(value)}f", *value)
        else:
            self._types += b"\x08"
            self._rows[4] += struct.pack("<I", len(value))
            for one in value:
                self._add(one)

    def _add_object(self, value: dict) -> None:
        self._types += b"\x09"
        if self._version == 4:
            self._rows[4] += struct.pack("<I", len(value))
        else:
            self._object_sizes.append(len(value))
        for name, one in value.items():
            self._add_text(name)
            self._add(one)

    def _add_text(self, text: str) -> None:
        if text not in self._texts:
            self._texts.append(text)
        self._rows[4] += struct.pack("<i", self._texts.index(text) if text else -1)

    @staticmethod
    def _joined(start: bytes, rows: List[Tuple[int, bytes]]) -> bytes:
        for size, row in rows:
            if row:
                start += b"\0" * (-len(start) % size) + row
        return start

    def _texts_as_bytes(self) -> bytes:
        return b"".join(text.encode() + b"\0" for text in self._texts)

    def _whole_4(self, pack: bool) -> bytes:
        self._rows[4] = struct.pack("<I", len(self._texts)) + self._rows[4]
        data = self._joined(b"", list(self._rows.items()))
        data += self._texts_as_bytes() + self._types + self.END
        packed = TestLz4.block(data) if pack else data
        header = bytearray(72)
        header[:4] = b"\x043VK"
        struct.pack_into("<I", header, 20, 1 if pack else 0)
        struct.pack_into("<4I", header, 28, len(self._rows[1]), len(self._rows[4]) // 4, len(self._rows[8]) // 8,
                         len(self._texts_as_bytes()) + len(self._types))
        struct.pack_into("<2I", header, 48, len(data), len(packed) if pack else 0)
        struct.pack_into("<I", header, 64, len(self._rows[2]) // 2)
        return bytes(header) + packed

    def _whole_5(self, pack: bool) -> bytes:
        texts = self._texts_as_bytes()
        first = self._joined(texts, [(4, struct.pack("<I", len(self._texts)) + self._elsewhere[4]),
                                     (8, self._elsewhere[8])])
        sizes = struct.pack(f"<{len(self._object_sizes)}I", *self._object_sizes)
        second = self._joined(sizes, list(self._rows.items()))
        second += self._types + self.END
        parts = [TestLz4.block(part) if pack else part for part in (first, second)]
        header = bytearray(120)
        header[:4] = b"\x053VK"
        struct.pack_into("<I", header, 20, 1 if pack else 0)
        struct.pack_into("<4I", header, 28, len(texts), 1 + len(self._elsewhere[4]) // 4, len(self._elsewhere[8]) // 8,
                         len(self._types))
        struct.pack_into("<H", header, 44, len(self._object_sizes))
        struct.pack_into("<4I", header, 72, len(first), len(parts[0]) if pack else 0, len(second),
                         len(parts[1]) if pack else 0)
        struct.pack_into("<4I", header, 88, len(self._rows[1]), len(self._rows[2]) // 2, len(self._rows[4]) // 4,
                         len(self._rows[8]) // 8)
        return bytes(header) + b"".join(parts)
