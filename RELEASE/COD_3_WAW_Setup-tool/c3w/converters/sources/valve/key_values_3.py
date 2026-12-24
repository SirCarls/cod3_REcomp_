"""Reads the packed lists of settings in the files of Valve's second Source engine ("binary KeyValues3"): a material's
colors and pictures, and what a weapon finish is made of.

The numbers of all values lie sorted by their size, each size in a row of its own. A stream of types says of what kind
the next value is, and so from which row it comes. Versions 4 and 5 are read; both were checked on Counter-Strike 2."""
from __future__ import annotations

import struct
from typing import Any, Callable, Dict, List, Optional

from ...byte_cursor import ByteCursor
from ...errors import ConversionError
from ...pictures.packs.lz4_block import Lz4Block


class NumberRows:
    """The rows of one part of the file, by the bytes of a number, and how far each has been read."""
    NAME = "a list of settings"

    def __init__(self, rows: Dict[int, bytes]) -> None:
        self._rows = {size: ByteCursor(row, self.NAME) for size, row in rows.items()}
        self._at = dict.fromkeys(rows, 0)

    def next(self, layout: str):
        """The next number of this kind, as struct writes it ("i")."""
        size = struct.calcsize("<" + layout)
        at = self._at[size]
        self._at[size] = at + size
        return self._rows[size].unpack("<" + layout, at)[0]

    @classmethod
    def cut(cls, data: ByteCursor, at: int, counts: Dict[int, int]) -> tuple:
        """(the rows, where the bytes behind them start). counts: how many numbers of each size, the smallest first."""
        rows = {}
        for size, count in counts.items():
            if count:
                at = (at + size - 1) // size * size
            rows[size] = data.take(at, count * size)
            at += count * size
        return cls(rows), at


class KeyValues3:
    """One list, read whole into dicts, lists, numbers and texts."""
    MAGIC = b"3VK"                                # behind the version's byte
    VERSIONS = {4: 72, 5: 120}                    # with the bytes of their headers
    PLAIN, LZ4 = 0, 1
    LARGEST = 64 * 1024 * 1024
    END = b"\x00\xdd\xee\xff"
    DEEPEST = 64
    LONGEST_LIST = 1_000_000
    HAS_A_FLAG = 0x80

    CONSTANTS = {1: None, 13: True, 14: False, 15: 0, 16: 1, 17: 0.0, 18: 1.0}      # that need no number
    NUMBERS = {2: "?", 3: "q", 4: "Q", 5: "d", 11: "i", 12: "I", 19: "f", 20: "b", 23: "B"}
    TEXT, LIST, OBJECT, LIST_OF_ONE_TYPE, SHORT_LIST_OF_ONE_TYPE, SHORT_LIST_ELSEWHERE = 6, 8, 9, 10, 24, 25

    def __init__(self, data: bytes) -> None:
        header = ByteCursor(data, NumberRows.NAME)
        version, magic = header.unpack("<B3s", 0)
        if magic != self.MAGIC or version not in self.VERSIONS:
            raise ConversionError("a list of settings of a version that is not known")
        self._object_sizes: Optional[List[int]] = None       # version 5 has them apart
        (self._read_4 if version == 4 else self._read_5)(header, self.VERSIONS[version])
        self._type_at = self._object_at = 0

    @classmethod
    def read(cls, data: bytes) -> Any:
        return cls(data)._value()

    # ---- the two versions
    def _read_4(self, header: ByteCursor, header_bytes: int) -> None:
        packing, = header.unpack("<I", 20)
        ones, fours, eights, texts_and_types = header.unpack("<4I", 28)
        size, packed_size = header.unpack("<2I", 48)
        twos, = header.unpack("<I", 64)
        data = self._unpacked(header, header_bytes, packing, size, packed_size)
        self._rows, at = NumberRows.cut(data, 0, {1: ones, 2: twos, 4: fours, 8: eights})
        self._rows_elsewhere = self._rows
        if not eights and data.data[at + texts_and_types:][:len(self.END)] != self.END:
            at = (at + 7) // 8 * 8                       # room is kept for the largest numbers without any
        texts_and_types_end = at + texts_and_types
        self._texts, at = self._read_texts(data, at, self._rows.next("I") if fours else 0)
        self._types = self._read_types(data, at, texts_and_types_end)

    def _read_5(self, header: ByteCursor, header_bytes: int) -> None:
        packing, = header.unpack("<I", 20)
        text_bytes, _fours, eights, type_count = header.unpack("<4I", 28)
        object_count, = header.unpack("<H", 44)
        size_1, packed_1, size_2, packed_2 = header.unpack("<4I", 72)
        ones, twos, fours, more_eights = header.unpack("<4I", 88)
        first = self._unpacked(header, header_bytes, packing, size_1, packed_1)
        second = self._unpacked(header, header_bytes + (size_1 if packing == self.PLAIN else packed_1), packing,
                                size_2, packed_2)
        fours_at, eights_at = (text_bytes + 3) // 4 * 4, size_1 - 8 * eights
        if eights_at < fours_at:
            raise ConversionError("a damaged list of settings")
        self._texts = [text.decode("utf-8", "replace") for text in first.take(0, text_bytes).split(b"\0")[:-1]]
        fours_at += 4                                    # the first is how many texts there are
        self._rows_elsewhere = NumberRows({1: b"", 2: b"", 4: first.take(fours_at, max(0, eights_at - fours_at)),
                                           8: first.take(eights_at, 8 * eights)})
        self._object_sizes = list(second.unpack(f"<{object_count}I", 0))
        self._rows, at = NumberRows.cut(second, 4 * object_count, {1: ones, 2: twos, 4: fours, 8: more_eights})
        self._types = self._read_types(second, at, at + type_count)

    def _unpacked(self, header: ByteCursor, at: int, packing: int, size: int, packed_size: int) -> ByteCursor:
        if size > self.LARGEST:
            raise ConversionError("a list of settings that is far too long: a damaged file")
        if packing == self.PLAIN:
            data = header.take(at, size)
        elif packing == self.LZ4:
            data = Lz4Block.unpack(header.take(at, packed_size), size)
        else:
            raise ConversionError(f"a list of settings packed in a way that is not known ({packing})")
        return ByteCursor(data, NumberRows.NAME)

    @staticmethod
    def _read_texts(data: ByteCursor, at: int, count: int) -> tuple:
        texts = []
        for _number in range(count):
            end = data.data.find(b"\0", at)
            if end < 0:
                raise ConversionError("a damaged list of settings")
            texts.append(data.data[at:end].decode("utf-8", "replace"))
            at = end + 1
        return texts, at

    def _read_types(self, data: ByteCursor, at: int, end: int) -> bytes:
        if data.take(end, len(self.END)) != self.END:
            raise ConversionError("a damaged list of settings")
        return data.take(at, end - at)

    # ---- the values
    def _next_type(self) -> int:
        types, at = self._types, self._type_at
        if at + 1 > len(types):
            raise ConversionError(f"cut off in {NumberRows.NAME}")
        has_a_flag = types[at] & self.HAS_A_FLAG         # what the text is of: a file's path, a color. Not needed
        self._type_at += 2 if has_a_flag else 1
        return types[at] & ~self.HAS_A_FLAG

    def _value(self, depth: int = 0) -> Any:
        return self._of_type(self._next_type(), self._rows, depth)

    def _of_type(self, kind: int, rows: NumberRows, depth: int) -> Any:
        if depth > self.DEEPEST:
            raise ConversionError("a list of settings with too many in each other")
        if kind in self.CONSTANTS:
            return self.CONSTANTS[kind]
        if kind in self.NUMBERS:
            return rows.next(self.NUMBERS[kind])
        if kind == self.TEXT:
            return self._text(rows)
        if kind == self.OBJECT:
            return self._object(depth)
        if kind == self.LIST:
            return self._list(self._rows.next("I"), lambda: self._value(depth + 1))
        if kind in (self.LIST_OF_ONE_TYPE, self.SHORT_LIST_OF_ONE_TYPE, self.SHORT_LIST_ELSEWHERE):
            count = self._rows.next("I" if kind == self.LIST_OF_ONE_TYPE else "B")
            own_kind = self._next_type()
            own_rows = self._rows_elsewhere if kind == self.SHORT_LIST_ELSEWHERE else self._rows
            return self._list(count, lambda: self._of_type(own_kind, own_rows, depth + 1))
        raise ConversionError(f"a list of settings with a value of an unknown kind ({kind})")

    def _list(self, count: int, get_next: Callable[[], Any]) -> list:
        if count > self.LONGEST_LIST:
            raise ConversionError("a damaged list of settings")
        return [get_next() for _number in range(count)]

    def _object(self, depth: int) -> dict:
        if self._object_sizes is None:
            count = self._rows.next("I")
        else:
            if self._object_at == len(self._object_sizes):
                raise ConversionError("a damaged list of settings")
            count = self._object_sizes[self._object_at]
            self._object_at += 1
        found = {}
        for _number in range(count):                     # (each takes a name, so a wrong count ends soon)
            name = self._text(self._rows)
            found[name] = self._value(depth + 1)
        return found

    def _text(self, rows: NumberRows) -> str:
        number = rows.next("i")
        if number == -1:
            return ""
        if not 0 <= number < len(self._texts):
            raise ConversionError("a damaged list of settings")
        return self._texts[number]
