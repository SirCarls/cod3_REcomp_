"""The few header fields that tell what an Xbox 360 file is."""
from __future__ import annotations

import struct
from dataclasses import dataclass
from typing import ClassVar, Tuple


class NotThatKind(Exception):
    """The bytes aren't the kind of file the reader is for."""


@dataclass(frozen=True)
class PackageHeader:
    """A marketplace download: a map pack, a title update, an avatar shirt."""
    content_type: int
    title_id: int
    content_id: str
    display_name: str

    MAGICS: ClassVar[Tuple[bytes, ...]] = (b"LIVE", b"PIRS", b"CON ")
    SIZE: ClassVar[int] = 0x971A
    ADD_ON: ClassVar[int] = 0x00000002
    AVATAR_ITEM: ClassVar[int] = 0x00009000
    TITLE_UPDATE: ClassVar[int] = 0x000B0000
    ARCADE_GAME: ClassVar[int] = 0x000D0000

    @classmethod
    def read(cls, head: bytes) -> "PackageHeader":
        if len(head) < cls.SIZE or head[:4] not in cls.MAGICS:
            raise NotThatKind("no Xbox 360 package header")
        name = head[0x411:0x411 + 0x80].decode("utf-16-be", "replace").split("\0")[0]
        return cls(struct.unpack_from(">I", head, 0x344)[0], struct.unpack_from(">I", head, 0x360)[0],
                   head[0x32C:0x32C + 20].hex().upper(), "".join(c for c in name if c.isprintable()).strip()[:64])


class XexTitle:
    """The title id an Xbox 360 program carries, which stays the same over a game's releases."""

    MAGIC = b"XEX2"
    HEADER_COUNT_AT = 0x14
    HEADERS_AT = 0x18
    EXECUTION_INFO = 0x00040006      # media id, version, base version, title id: 4 bytes each
    MOST_HEADERS = 256

    @classmethod
    def read(cls, program: bytes) -> int:
        try:
            if program[:4] != cls.MAGIC:
                raise NotThatKind("no Xbox 360 program header")
            count = min(struct.unpack_from(">I", program, cls.HEADER_COUNT_AT)[0], cls.MOST_HEADERS)
            for number in range(count):
                key, place = struct.unpack_from(">II", program, cls.HEADERS_AT + 8 * number)
                if key == cls.EXECUTION_INFO:
                    return struct.unpack_from(">I", program, place + 12)[0]
        except struct.error:
            pass
        raise NotThatKind("the program doesn't say which game it is")
