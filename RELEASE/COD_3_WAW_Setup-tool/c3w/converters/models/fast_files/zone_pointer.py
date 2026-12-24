"""What a pointer in a zone says. The games write their memory out as it will be: where a structure points at something
that follows right behind it, the pointer is a mark; where it points at something written earlier, it is that thing's
place in memory (MemoryBlocks)."""
from __future__ import annotations

from ...errors import ConversionError


class ZonePointer:
    NOTHING = 0
    FOLLOWS = 0xFFFFFFFF
    FOLLOWS_AND_IS_KEPT = 0xFFFFFFFE  # follows as well; the game also remembers where, for later pointers

    @classmethod
    def follows(cls, pointer: int) -> bool:
        return pointer in (cls.FOLLOWS, cls.FOLLOWS_AND_IS_KEPT)

    @classmethod
    def is_earlier(cls, pointer: int) -> bool:
        return pointer != cls.NOTHING and not cls.follows(pointer)

    @classmethod
    def must_follow(cls, pointer: int, what: str) -> None:
        if not cls.follows(pointer):
            raise ConversionError(f"its {what} are not with it in the fast file")
