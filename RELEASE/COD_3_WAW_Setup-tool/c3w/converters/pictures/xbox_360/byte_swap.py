"""The order of the bytes in the Xbox 360's pictures. Its processor has the highest byte of a number first, so what it
writes for the graphics chip has to be turned round before a PC can use it."""
from __future__ import annotations

from array import array


class ByteSwap:
    """One of the four orders the graphics chip knows, by the number that says so in a texture's head."""
    NONE, IN_PAIRS, IN_FOURS, PAIRS_IN_FOURS = range(4)

    @classmethod
    def undo(cls, order: int, data: bytes) -> bytes:
        """data: a whole number of fours."""
        if order == cls.NONE:
            return data
        if order == cls.IN_PAIRS:                 # 1 2 3 4 -> 2 1 4 3
            return cls._swapped("H", data)
        if order == cls.IN_FOURS:                 # 1 2 3 4 -> 4 3 2 1
            return cls._swapped("I", data)
        return cls._swapped("H", cls._swapped("I", data))         # 1 2 3 4 -> 3 4 1 2

    @staticmethod
    def _swapped(number: str, data: bytes) -> bytes:
        numbers = array(number, data)
        numbers.byteswap()
        return numbers.tobytes()
