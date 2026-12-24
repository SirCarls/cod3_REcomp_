"""Decodes BC7 texture blocks in plain Python. The tool only needs it to look at a camo's colours (is the picture
black? what is its mean colour?); the blocks themselves go into our file untouched.

Each 16-byte block is decoded from its own bytes alone, so a damaged block gives wrong colours and never a read
outside it. A block of the reserved mode (first byte 0) decodes to transparent black, as the format asks."""
from __future__ import annotations

from typing import List, Tuple

from . import bc7_tables as tables
from ..errors import ConversionError


class BitReader:
    """Takes bit fields one after another from a block, lowest bits first."""

    def __init__(self, block: bytes, start_bit: int) -> None:
        self._bits = int.from_bytes(block, "little")
        self._position = start_bit

    def take(self, count: int) -> int:
        value = (self._bits >> self._position) & ((1 << count) - 1)
        self._position += count
        return value


class Bc7Decoder:
    """Decodes BC7 texture blocks, so that the tool can look at a picture's colours."""
    RESERVED_BLOCK = (0, 0, 0, 0) * 16

    def decode_block(self, block: bytes) -> Tuple[List[int], bool]:
        """16 bytes in; 64 values out (red, green, blue, alpha for the 16 pixels, row by row) and whether the block
        was of the reserved mode."""
        if len(block) != 16:
            raise ConversionError("a BC7 block is 16 bytes")
        first_byte = block[0]
        if first_byte == 0:
            return list(self.RESERVED_BLOCK), True
        mode = (first_byte & -first_byte).bit_length() - 1     # the mode is the place of the lowest set bit
        (subset_count, partition_bits, rotation_bits, selection_bits, colour_bits, alpha_bits,
         has_endpoint_p_bits, has_shared_p_bits, index_bits, second_index_bits) = tables.MODES[mode]
        reader = BitReader(block, mode + 1)
        partition = reader.take(partition_bits)
        rotation = reader.take(rotation_bits)
        second_indices_are_colour = reader.take(selection_bits)

        endpoint_count = 2 * subset_count
        endpoints = [[0, 0, 0, 255] for _ in range(endpoint_count)]
        for channel in range(3):
            for endpoint in endpoints:
                endpoint[channel] = reader.take(colour_bits)
        if alpha_bits:
            for endpoint in endpoints:
                endpoint[3] = reader.take(alpha_bits)
        colour_precision, alpha_precision = colour_bits, alpha_bits
        if has_endpoint_p_bits:                 # one extra low bit per endpoint
            for endpoint in endpoints:
                p_bit = reader.take(1)
                for channel in range(4 if alpha_bits else 3):
                    endpoint[channel] = (endpoint[channel] << 1) | p_bit
            colour_precision += 1
            alpha_precision += 1 if alpha_bits else 0
        elif has_shared_p_bits:                 # one extra low bit per subset, shared by its two endpoints
            for subset in range(subset_count):
                p_bit = reader.take(1)
                for endpoint in (endpoints[2 * subset], endpoints[2 * subset + 1]):
                    for channel in range(3):
                        endpoint[channel] = (endpoint[channel] << 1) | p_bit
            colour_precision += 1
        for endpoint in endpoints:
            for channel in range(3):
                endpoint[channel] = self._to_eight_bits(endpoint[channel], colour_precision)
            endpoint[3] = self._to_eight_bits(endpoint[3], alpha_precision) if alpha_bits else 255

        if subset_count == 1:
            subset_of_pixel, anchors = (0,) * 16, (0,)
        elif subset_count == 2:
            subset_of_pixel = tables.PARTITIONS[2][partition]
            anchors = (0, tables.SECOND_ANCHOR_OF_TWO[partition])
        else:
            subset_of_pixel = tables.PARTITIONS[3][partition]
            anchors = (0, tables.SECOND_ANCHOR_OF_THREE[partition], tables.THIRD_ANCHOR_OF_THREE[partition])
        # an anchor pixel's index is stored with one bit less
        indices = [reader.take(index_bits - 1 if pixel in anchors else index_bits) for pixel in range(16)]
        second_indices = None
        if second_index_bits:
            second_indices = [reader.take(second_index_bits - 1 if pixel == 0 else second_index_bits)
                              for pixel in range(16)]

        first_weights = tables.INDEX_WEIGHTS[index_bits]
        out: List[int] = []
        for pixel in range(16):
            low = endpoints[2 * subset_of_pixel[pixel]]
            high = endpoints[2 * subset_of_pixel[pixel] + 1]
            if second_indices is None:
                colour_weight = alpha_weight = first_weights[indices[pixel]]
            else:
                second_weight = tables.INDEX_WEIGHTS[second_index_bits][second_indices[pixel]]
                first_weight = first_weights[indices[pixel]]
                colour_weight, alpha_weight = ((second_weight, first_weight) if second_indices_are_colour
                                               else (first_weight, second_weight))
            colour = [self._between(low[channel], high[channel], colour_weight) for channel in range(3)]
            colour.append(self._between(low[3], high[3], alpha_weight))
            if rotation:                        # alpha swapped with red, green or blue
                colour[3], colour[rotation - 1] = colour[rotation - 1], colour[3]
            out.extend(colour)
        return out, False

    def decode_level(self, data: bytes, width: int, height: int) -> Tuple[bytes, int]:
        """One BC7 level (blocks row by row) as RGBA8 bytes, and how many of its blocks were reserved."""
        blocks_wide, blocks_high = (width + 3) // 4, (height + 3) // 4
        if width < 1 or height < 1 or len(data) != blocks_wide * blocks_high * 16:
            raise ConversionError("a BC7 level of the wrong size")
        out = bytearray(width * height * 4)
        reserved = 0
        for block_row in range(blocks_high):
            for block_column in range(blocks_wide):
                at = (block_row * blocks_wide + block_column) * 16
                pixels, was_reserved = self.decode_block(data[at:at + 16])
                reserved += 1 if was_reserved else 0
                for row in range(4):
                    y = block_row * 4 + row
                    if y >= height:
                        break
                    columns = min(4, width - block_column * 4)
                    target = (y * width + block_column * 4) * 4
                    out[target:target + columns * 4] = bytes(pixels[row * 16:row * 16 + columns * 4])
        return bytes(out), reserved

    @staticmethod
    def _to_eight_bits(value: int, precision: int) -> int:
        value <<= 8 - precision
        return value | (value >> precision)

    @staticmethod
    def _between(low: int, high: int, weight: int) -> int:
        return ((64 - weight) * low + weight * high + 32) >> 6
