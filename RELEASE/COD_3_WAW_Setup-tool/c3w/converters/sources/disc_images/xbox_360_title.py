"""What the programs and packages of an Xbox 360 say about themselves: which game they are of, which edition of it, and
where that was sold. The places are in Xenia's and Free60's descriptions of the two formats."""
from __future__ import annotations

import struct
from typing import Callable, NamedTuple


class Xbox360Title(NamedTuple):
    """The game's number and name, read from the head of its .xex or package."""
    game: str               # Microsoft's number of the game, the same in every region: "415607e6"
    edition: str            # the number of one pressing of a disc; its updates have the same
    version: int            # a later one is higher
    disc: int               # 1 is the first
    discs: int
    region: str = ""        # "Europe"; "" when it doesn't say
    is_update: bool = False

    LAYOUT = struct.Struct(">4I4B")       # the same in programs and packages
    MAKER_OF_THE_CONSOLE = "fffe"         # the first half of a number is its publisher; this one is the console itself

    @classmethod
    def read(cls, data: bytes, at: int, region: str = "", is_update: bool = False) -> "Xbox360Title":
        """Raises struct.error when the data ends before it."""
        edition, version, _oldest, game, _console, _kind, disc, discs = cls.LAYOUT.unpack_from(data, at)
        return cls(f"{game:08x}", f"{edition:08x}", version, disc, discs, region, is_update)

    @property
    def is_of_the_console(self) -> bool:
        """The console's own programs. Most discs bring an update of them along, in the folder $SystemUpdate."""
        return self.game.startswith(self.MAKER_OF_THE_CONSOLE)

    def __str__(self) -> str:
        """What sets it apart from the game's other editions, for the log."""
        words = [self.region] if self.region else []
        words += [f"disc {self.disc} of {self.discs}"] if self.discs > 1 else []
        words += ["an update"] if self.is_update else []
        return ", ".join(words + [f"edition {self.edition}"])


class Xbox360Program:
    """An .xex. Only its head is read, and nothing of it is ever run."""
    NAME = "default.xex"                                   # the one that a disc starts with
    MAGIC = b"XEX2"
    MOST_FACTS = 256
    LARGEST_HEAD = 1 << 20
    HEAD_SIZE_AT, SECURITY_AT, FACTS_COUNT_AT, FACTS_AT = 0x08, 0x10, 0x14, 0x18
    REGION_IN_SECURITY = 0x178
    TITLE_FACT = 0x00040006
    REGIONS = ((0x000000FF, "North America"), (0x0000FF00, "Asia"), (0x00FF0000, "Europe"))
    EVERYWHERE = "every region"

    @classmethod
    def title(cls, read_head: Callable[[int], bytes]) -> Xbox360Title:
        """read_head: gives that many of the program's first bytes. Raises ValueError for no whole .xex."""
        head = read_head(cls.FACTS_AT)
        if len(head) < cls.FACTS_AT or not head.startswith(cls.MAGIC):
            raise ValueError("no Xbox 360 program")
        size, = struct.unpack_from(">I", head, cls.HEAD_SIZE_AT)
        head = read_head(min(size, cls.LARGEST_HEAD))
        try:
            return cls._title_in(head)
        except struct.error:
            raise ValueError("an Xbox 360 program that is cut short") from None

    @classmethod
    def _title_in(cls, head: bytes) -> Xbox360Title:
        security, count = struct.unpack_from(">2I", head, cls.SECURITY_AT)
        for number in range(min(count, cls.MOST_FACTS)):
            fact, at = struct.unpack_from(">2I", head, cls.FACTS_AT + 8 * number)
            if fact == cls.TITLE_FACT:
                regions, = struct.unpack_from(">I", head, security + cls.REGION_IN_SECURITY)
                return Xbox360Title.read(head, at, cls._region(regions))
        raise ValueError("an Xbox 360 program that doesn't say which game it is of")

    @classmethod
    def _region(cls, regions: int) -> str:
        names = [name for bits, name in cls.REGIONS if regions & bits]
        return cls.EVERYWHERE if len(names) == len(cls.REGIONS) else " and ".join(names)
