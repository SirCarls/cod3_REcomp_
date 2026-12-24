"""The ways a picture file can keep its pixels, each with its way into one of the formats our own files hold."""
from __future__ import annotations

from . import pixel_format
from .number_block import NumberBlock
from .pixel_format import PixelFormat
from .plain_copy import PlainCopy
from .plain_pixels import PlainPixels


class StoredPixels:
    is_normal_map = False             # True when pixels kept this way can be nothing else

    def __init__(self, becomes: PixelFormat) -> None:
        self.becomes = becomes        # the format of ours that `level` gives

    def level_bytes(self, width: int, height: int) -> int:
        """The bytes that one level of width x height takes in the file."""
        raise NotImplementedError

    def level(self, data: bytes, width: int, height: int) -> bytes:
        """That level in our format."""
        raise NotImplementedError


class KeptBlocks(StoredPixels):
    """Blocks that our files hold too: nothing is changed."""

    def level_bytes(self, width: int, height: int) -> int:
        return self.becomes.level_bytes(width, height)

    def level(self, data: bytes, width: int, height: int) -> bytes:
        return bytes(data)


class PlainChannels(StoredPixels):
    """Uncompressed pixels, their channels in any order ("BGRA", "L")."""

    def __init__(self, order: str) -> None:
        super().__init__(pixel_format.RGBA8)
        self._order = order

    def level_bytes(self, width: int, height: int) -> int:
        return PlainPixels.source_bytes(self._order, width, height)

    def level(self, data: bytes, width: int, height: int) -> bytes:
        return PlainPixels.to_rgba8(data, width, height, self._order)


class TwoChannelBlocks(StoredPixels):
    """The blocks of a normal map that has nothing but its two directions (BC5; .iwi files call it DXN). No format of
    ours does, so they are unpacked: how far a spot leans to the right into red and how far down into green, where
    any picture of a normal map has them."""

    is_normal_map = True
    BLOCK_BYTES = 16

    def __init__(self) -> None:
        super().__init__(pixel_format.RGBA8)

    def level_bytes(self, width: int, height: int) -> int:
        return ((width + 3) // 4) * ((height + 3) // 4) * self.BLOCK_BYTES

    def level(self, data: bytes, width: int, height: int) -> bytes:
        return PlainCopy.of_blocks(data, width, height, self.BLOCK_BYTES, self._pixels)

    @staticmethod
    def _pixels(block: bytes) -> bytes:
        across, down = NumberBlock.numbers(block[:8]), NumberBlock.numbers(block[8:])
        return bytes([number for pixel in zip(across, down) for number in (*pixel, 255, 255)])
