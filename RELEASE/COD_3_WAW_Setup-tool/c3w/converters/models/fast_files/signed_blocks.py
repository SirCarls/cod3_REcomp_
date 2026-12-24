"""Takes the check sums out of a signed fast file. Modern Warfare 2 and 3 cut their files into blocks and put a block
of check sums before every 256 of them, so that the game can tell whether somebody changed them. Nothing is encrypted;
this tool only changes copies of the numbers, so it doesn't check them."""
from __future__ import annotations

from typing import Union

from ...errors import ConversionError


class SignedBlocks:
    """Takes the check sums out of a signed fast file."""
    MAGIC = b"IWffs100"
    BLOCK_BYTES = 0x2000
    IN_A_GROUP = 256                  # blocks behind each one with check sums

    @classmethod
    def start_with(cls, data: Union[bytes, memoryview]) -> bool:
        return bytes(data[:len(cls.MAGIC)]) == cls.MAGIC

    @classmethod
    def content(cls, data: memoryview) -> bytes:
        """data: a file from the head of its signature on. That head fills one block."""
        if not cls.start_with(data):
            raise ConversionError("a signed fast file without its signature")
        size, group = cls.BLOCK_BYTES, cls.BLOCK_BYTES * (1 + cls.IN_A_GROUP)
        return b"".join(data[start + size:start + group] for start in range(size, len(data), group))
