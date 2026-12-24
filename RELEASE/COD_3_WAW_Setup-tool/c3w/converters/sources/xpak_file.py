"""Reads a Black Ops III .xpak: the container its PC mod tools keep streamed pictures in.

Layout, read from two workshop mods on 2026-11-23 (docs/formats/camos_and_arms.md says which checks were made on what):
- header, 128 bytes: "KAPI", u16 0, u16 version 10, then 64-bit numbers: 1, the file's size, the entry count, the
  data's offset and size, then count, offset and size of the hash table (24 bytes an entry: key, offset in the data,
  size), of a key table (8 bytes a key) and of the index;
- index: for each entry a 64-bit key, a 64-bit length and that many bytes of text lines "name: value"
  (name, type, width, height, levels, format, semantic, offset0, size0);
- an entry's bytes: sections of up to 256 KB, each a 128-byte header (u32 block count 1 to 8, u32 where the section
  starts in the joined data, then one u32 a block: size in the low 24 bits, a flag in the top 8) and its blocks.
  Flag 0 means stored as it is. Any other flag is a compressed block, which this reader refuses: mod tools builds
  store their blocks, and no decompressor is used here.

Every count, offset and size is checked against the file before it is used."""
from __future__ import annotations

import re
import struct
from pathlib import Path
from typing import BinaryIO, Dict, List, Tuple

from ..errors import ConversionError
from ..format_tables import FormatTables
from ..safety_limits import SafetyLimits


class XpakRecord:
    """One index record: a picture's name and what the index says about it."""
    NUMBER = re.compile(r"^(0|[1-9][0-9]{0,9})$")
    PLAIN_NAME = re.compile(r"^[A-Za-z0-9_$&~.\-]{1,96}$")
    NUMBER_FIELDS = ("width", "height", "levels", "size0", "offset0")

    def __init__(self, key: int, text: bytes) -> None:
        self.key = key
        fields = self._fields(text)
        self.name = fields.get("name", "")
        self.kind = fields.get("type", "")
        self.format_name = fields.get("format", "")
        self.semantic = fields.get("semantic", "")
        self.width = self.height = self.levels = self.size0 = self.offset0 = 0
        if not self.PLAIN_NAME.match(self.name):
            raise ConversionError("its name is not a plain name")
        if self.kind != "image":
            return
        for field in self.NUMBER_FIELDS:
            value = fields.get(field, "")
            if not self.NUMBER.match(value):
                raise ConversionError(f"its {field} is not a number")
            setattr(self, field, int(value))
        if not (1 <= self.width <= SafetyLimits.LARGEST_SIDE and 1 <= self.height <= SafetyLimits.LARGEST_SIDE):
            raise ConversionError("its size is out of range")
        if not 1 <= self.levels <= 16 or self.size0 > SafetyLimits.LARGEST_MAP_BYTES:
            raise ConversionError("its levels or bytes are out of range")

    @staticmethod
    def _fields(text: bytes) -> Dict[str, str]:
        try:
            lines = text.decode("ascii").split("\n")
        except UnicodeDecodeError:
            raise ConversionError("its text is not plain ASCII")
        fields: Dict[str, str] = {}
        for line in lines:
            if not line:
                continue
            if any(not " " <= character <= "~" for character in line):
                raise ConversionError("its text has control characters")
            if ": " not in line:
                raise ConversionError("a line is not 'name: value'")
            name, value = line.split(": ", 1)
            if name in fields and fields[name] != value:
                raise ConversionError(f"two different values for {name}")
            fields[name] = value
        return fields


class XpakFile:
    """Reads a Black Ops III .xpak, in which the PC mod tools keep pictures."""
    MAGIC = b"KAPI"
    VERSION = FormatTables.read("pictures")["xpak"]["version"]       # the one this layout was read from
    HEADER_BYTES = 128
    SECTION_HEADER_BYTES = 128
    MOST_BLOCKS_IN_SECTION = 8
    LARGEST_BLOCK_BYTES = 0x7FF0
    MOST_ENTRIES = 1 << 17                 # the largest seen has 10,624
    LARGEST_INDEX_BYTES = 16 * 1024 * 1024  # the largest seen is about 2 MB
    LARGEST_RECORD_TEXT = 4096

    def __init__(self, path: Path) -> None:
        self.path = Path(path)
        self.records: List[XpakRecord] = []
        self.refused: List[Tuple[str, str]] = []      # (what, why), for the log
        self._entries: Dict[int, Tuple[int, int]] = {}  # key -> (offset in the data, size)
        self._data_offset = 0
        self._version = self.VERSION
        try:
            self._read_tables()
        except ConversionError as error:
            if self._version == self.VERSION:
                raise
            raise ConversionError(f"an .xpak of version {self._version}, which is laid out in a way this tool doesn't "
                                  f"know ({error})")

    def _read_tables(self) -> None:
        if self.path.is_symlink() or not self.path.is_file():
            raise ConversionError("not a plain file")
        file_size = self.path.stat().st_size
        with open(self.path, "rb") as handle:
            header = handle.read(self.HEADER_BYTES)
            if len(header) != self.HEADER_BYTES or header[:4] != self.MAGIC:
                raise ConversionError("not an .xpak file")
            # Another version is read as well when all its numbers fit; the checks below refuse one that is different.
            self._version = struct.unpack_from("<H", header, 6)[0]
            (one, size_field, entry_count, data_offset, data_size, hash_count, hash_offset, hash_size,
             key_count, key_offset, key_size, index_count, index_offset, index_size) = struct.unpack_from(
                "<14Q", header, 8)
            if one != 1 or size_field != file_size:
                raise ConversionError("its size field is not the file's size")
            if not (0 < entry_count <= self.MOST_ENTRIES and hash_count == entry_count and
                    hash_size == 24 * hash_count):
                raise ConversionError("its entry count or hash table is out of range")
            if not (entry_count <= index_count <= self.MOST_ENTRIES and index_size <= self.LARGEST_INDEX_BYTES and
                    key_size == 8 * key_count and key_count <= self.MOST_ENTRIES):
                raise ConversionError("its index or key table is out of range")
            for offset, size in ((data_offset, data_size), (hash_offset, hash_size), (key_offset, key_size),
                                 (index_offset, index_size)):
                if offset < self.HEADER_BYTES or offset + size > file_size:
                    raise ConversionError("a table lies outside the file")
            handle.seek(hash_offset)
            hash_table = handle.read(hash_size)
            handle.seek(index_offset)
            index = handle.read(index_size)
        if len(hash_table) != hash_size or len(index) != index_size:
            raise ConversionError("a table is cut short")
        self._data_offset = data_offset
        self._read_hash_table(hash_table, hash_count, data_size)
        self._read_index(index, index_count)

    def _read_hash_table(self, table: bytes, count: int, data_size: int) -> None:
        seen_twice = set()
        for row in range(count):
            key, offset, size = struct.unpack_from("<3Q", table, 24 * row)
            if key in self._entries:
                seen_twice.add(key)
            self._entries[key] = (offset, size)
        for key, (offset, size) in list(self._entries.items()):
            why = ""
            if key in seen_twice:
                why = "its key is in the table twice"
            elif (size < self.SECTION_HEADER_BYTES or size > SafetyLimits.LARGEST_MAP_BYTES or
                  offset + size > data_size):
                why = "its place or size is outside the data"
            if why:
                self.refused.append((f"entry {key:016x}", why))
                del self._entries[key]

    def _read_index(self, index: bytes, count: int) -> None:
        position = 0
        for _ in range(count):
            if position + 16 > len(index):
                self.refused.append(("index", "it ends inside a record"))
                return
            key, length = struct.unpack_from("<QQ", index, position)
            if length > self.LARGEST_RECORD_TEXT or position + 16 + length > len(index):
                self.refused.append((f"record {key:016x}", "its length is out of range; the rest is not read"))
                return
            try:
                self.records.append(XpakRecord(key, index[position + 16:position + 16 + length]))
            except ConversionError as error:
                self.refused.append((f"record {key:016x}", str(error)))
            position += 16 + length

    def read_entry(self, key: int) -> bytes:
        """One entry's bytes: the blocks of its sections, joined."""
        if key not in self._entries:
            raise ConversionError("no data entry for it")
        offset, size = self._entries[key]
        with open(self.path, "rb") as handle:
            return self._read_sections(handle, self._data_offset + offset, size)

    def _read_sections(self, handle: BinaryIO, start: int, size: int) -> bytes:
        joined = bytearray()
        position = 0
        while position < size:
            if position + self.SECTION_HEADER_BYTES > size:
                raise ConversionError("a section header is cut short")
            handle.seek(start + position)
            header = handle.read(self.SECTION_HEADER_BYTES)
            if len(header) != self.SECTION_HEADER_BYTES:
                raise ConversionError("its data is cut short")
            block_count, starts_at = struct.unpack_from("<II", header, 0)
            if not 1 <= block_count <= self.MOST_BLOCKS_IN_SECTION:
                raise ConversionError("a section's block count is out of range")
            if starts_at != len(joined):
                raise ConversionError("a section doesn't start where the one before it ended")
            position += self.SECTION_HEADER_BYTES
            for word in struct.unpack_from(f"<{block_count}I", header, 8):
                block_size, flag = word & 0xFFFFFF, word >> 24
                if flag:
                    raise ConversionError(f"a compressed block (flag {flag}), which this tool does not unpack")
                if not 0 < block_size <= self.LARGEST_BLOCK_BYTES or position + block_size > size:
                    raise ConversionError("a block's size is out of range")
                block = handle.read(block_size)
                if len(block) != block_size:
                    raise ConversionError("its data is cut short")
                joined += block
                position += block_size
            if len(joined) > SafetyLimits.LARGEST_MAP_BYTES:
                raise ConversionError("too big")
        return bytes(joined)
