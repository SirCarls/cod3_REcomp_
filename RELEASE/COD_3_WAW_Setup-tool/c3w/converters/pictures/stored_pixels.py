"""The ways a picture file can keep its pixels, each with its way into one of the formats our own files hold."""
from __future__ import annotations

from . import pixel_format
from .number_block import NumberBlock
from .pixel_format import PixelFormat
from .plain_copy import PlainCopy
from .plain_pixels import PlainPixels


class StoredPixels:
    """The ways a picture file can keep its pixels, each with its way into one of our own formats."""
    is_normal_map = False             # True when pixels kept this way can be nothing else

    def __init__(self, becomes: PixelFormat) -> None:
        self.becomes = becomes        # the format of ours that `level` gives

    @staticmethod
    def named(name: str) -> "StoredPixels":
        """By the words of tables/pictures.json: a kind of blocks, "two channels", or the order of the channels."""
        if name == TwoChannelBlocks.NAME:
            return TwoChannelBlocks()
        blocks = pixel_format.BY_NAME.get(name)
        return KeptBlocks(blocks) if blocks is not None else PlainChannels(name)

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

    NAME = "two channels"
    is_normal_map = True
    BLOCK_BYTES = 16

    def __init__(self) -> None:
        super().__init__(pixel_format.RGBA8)

    def level_bytes(self, width: int, height: int) -> int:
        return ((width + 3) // 4) * ((height + 3) // 4) * self.BLOCK_BYTES

    def level(self, data: bytes, width: int, height: int) -> bytes:
        # Fast direct-into-bytearray BC5/DXN decoder (avoids millions of per-block bytes/list allocations).
        blocks_x = (width + 3) // 4
        blocks_y = (height + 3) // 4
        if len(data) < blocks_x * blocks_y * self.BLOCK_BYTES:
            return PlainCopy.of_blocks(data, width, height, self.BLOCK_BYTES, self._pixels)
        row_stride = width * 4
        out = bytearray(height * row_stride)
        mv = memoryview(data)
        pos = 0
        for by in range(blocks_y):
            base_y = by * 4
            rows_here = min(4, height - base_y)
            for bx in range(blocks_x):
                # Channel 0 (across / R)
                f0, s0 = mv[pos], mv[pos + 1]
                c0 = (mv[pos + 2] | (mv[pos + 3] << 8) | (mv[pos + 4] << 16)
                      | (mv[pos + 5] << 24) | (mv[pos + 6] << 32) | (mv[pos + 7] << 40))
                if f0 > s0:
                    st0 = (f0, s0, (6 * f0 + s0) // 7, (5 * f0 + 2 * s0) // 7,
                           (4 * f0 + 3 * s0) // 7, (3 * f0 + 4 * s0) // 7,
                           (2 * f0 + 5 * s0) // 7, (f0 + 6 * s0) // 7)
                else:
                    st0 = (f0, s0, (4 * f0 + s0) // 5, (3 * f0 + 2 * s0) // 5,
                           (2 * f0 + 3 * s0) // 5, (f0 + 4 * s0) // 5, 0, 255)
                # Channel 1 (down / G)
                p1 = pos + 8
                f1, s1 = mv[p1], mv[p1 + 1]
                c1 = (mv[p1 + 2] | (mv[p1 + 3] << 8) | (mv[p1 + 4] << 16)
                      | (mv[p1 + 5] << 24) | (mv[p1 + 6] << 32) | (mv[p1 + 7] << 40))
                if f1 > s1:
                    st1 = (f1, s1, (6 * f1 + s1) // 7, (5 * f1 + 2 * s1) // 7,
                           (4 * f1 + 3 * s1) // 7, (3 * f1 + 4 * s1) // 7,
                           (2 * f1 + 5 * s1) // 7, (f1 + 6 * s1) // 7)
                else:
                    st1 = (f1, s1, (4 * f1 + s1) // 5, (3 * f1 + 2 * s1) // 5,
                           (2 * f1 + 3 * s1) // 5, (f1 + 4 * s1) // 5, 0, 255)
                pos += 16
                base_x = bx * 4
                cols_here = min(4, width - base_x)
                x_off = base_x * 4
                for ry in range(rows_here):
                    dst = (base_y + ry) * row_stride + x_off
                    shift = ry * 12
                    for rx in range(cols_here):
                        s = shift + rx * 3
                        out[dst] = st0[(c0 >> s) & 7]
                        out[dst + 1] = st1[(c1 >> s) & 7]
                        out[dst + 2] = 255
                        out[dst + 3] = 255
                        dst += 4
        return bytes(out)

    @staticmethod
    def _pixels(block: bytes) -> bytes:
        across, down = NumberBlock.numbers(block[:8]), NumberBlock.numbers(block[8:])
        return bytes([number for pixel in zip(across, down) for number in (*pixel, 255, 255)])


class OneChannelBlocks(StoredPixels):
    """Xbox 360 DXT5A / BC4 single-channel compressed blocks expanded to opaque grayscale RGBA8."""
    BLOCK_BYTES = 8

    def __init__(self) -> None:
        super().__init__(pixel_format.RGBA8)

    def level_bytes(self, width: int, height: int) -> int:
        return ((width + 3) // 4) * ((height + 3) // 4) * self.BLOCK_BYTES

    def level(self, data: bytes, width: int, height: int) -> bytes:
        blocks_x = (width + 3) // 4
        blocks_y = (height + 3) // 4
        if len(data) < blocks_x * blocks_y * self.BLOCK_BYTES:
            raise ValueError("a picture that is cut short")
        row_stride = width * 4
        out = bytearray(height * row_stride)
        mv = memoryview(data)
        pos = 0
        for by in range(blocks_y):
            base_y = by * 4
            rows_here = min(4, height - base_y)
            for bx in range(blocks_x):
                f0, s0 = mv[pos], mv[pos + 1]
                c0 = (mv[pos + 2] | (mv[pos + 3] << 8) | (mv[pos + 4] << 16)
                      | (mv[pos + 5] << 24) | (mv[pos + 6] << 32) | (mv[pos + 7] << 40))
                if f0 > s0:
                    st0 = (f0, s0, (6 * f0 + s0) // 7, (5 * f0 + 2 * s0) // 7,
                           (4 * f0 + 3 * s0) // 7, (3 * f0 + 4 * s0) // 7,
                           (2 * f0 + 5 * s0) // 7, (f0 + 6 * s0) // 7)
                else:
                    st0 = (f0, s0, (4 * f0 + s0) // 5, (3 * f0 + 2 * s0) // 5,
                           (2 * f0 + 3 * s0) // 5, (f0 + 4 * s0) // 5, 0, 255)
                pos += 8
                base_x = bx * 4
                cols_here = min(4, width - base_x)
                x_off = base_x * 4
                for ry in range(rows_here):
                    dst = (base_y + ry) * row_stride + x_off
                    shift = ry * 12
                    for rx in range(cols_here):
                        v = st0[(c0 >> (shift + rx * 3)) & 7]
                        out[dst] = v
                        out[dst + 1] = v
                        out[dst + 2] = v
                        out[dst + 3] = 255
                        dst += 4
        return bytes(out)
