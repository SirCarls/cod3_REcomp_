"""Looks at a picture's colours, quickly: about how bright it is and how much its brightness varies.

The camo pass in the game multiplies the gun by the camo's colour over its mean colour, so a camo whose colour map is
black (or missing) would turn the gun black. The converter uses these numbers to catch that before the game does.
They are taken from a small level, so they are close, not exact: the mean a camo file carries comes from
full_size_mean.py."""
from __future__ import annotations

import math
from typing import List

from . import pixel_format
from .bc7_decoder import Bc7Decoder
from .colour_block import Colour, ColourBlock
from .picture import Picture


class PictureColours:
    # The numbers are taken on the first level this small, so a big picture costs no more time than a small one.
    LEVEL_SIDE = 256
    # A picture without such a level is sampled at about this many evenly spaced pixels.
    MOST_SAMPLES = 65536
    # The game refuses a colour map whose mean is under this in every channel (camo_limits.h kDarkestMean).
    DARKEST_MEAN = 4.0 / 255.0
    # A map whose brightness varies less than this (standard deviation) has no pattern to show.
    FLATTEST_SPREAD = 2.0 / 255.0

    def __init__(self, picture: Picture) -> None:
        samples = self._samples(picture)
        count = max(1, len(samples))
        self.mean = tuple(sum(sample[channel] for sample in samples) / (255.0 * count) for channel in range(3))
        brightness = [(0.299 * red + 0.587 * green + 0.114 * blue) / 255.0 for red, green, blue in samples]
        average = sum(brightness) / count
        self.spread = math.sqrt(sum((value - average) ** 2 for value in brightness) / count)

    @property
    def is_black(self) -> bool:
        return max(self.mean) < self.DARKEST_MEAN

    @property
    def has_pattern(self) -> bool:
        return not self.is_black and self.spread >= self.FLATTEST_SPREAD

    def _samples(self, picture: Picture) -> List[Colour]:
        sizes = picture.pixel_format.chain(picture.width, picture.height, len(picture.levels))
        level = next((index for index, size in enumerate(sizes) if max(size[0], size[1]) <= self.LEVEL_SIDE),
                     len(sizes) - 1)
        width, height, _ = sizes[level]
        data = picture.levels[level]
        if picture.pixel_format is pixel_format.RGBA8:
            return self._every_nth_pixel(data, width, height)
        if picture.pixel_format is pixel_format.BC7:
            if width * height > self.MOST_SAMPLES * 16:     # a huge single-level BC7 map: its first rows of blocks
                height = max(4, (self.MOST_SAMPLES * 16 // width) & ~3)
                data = data[:pixel_format.BC7.level_bytes(width, height)]
            rgba, _reserved = Bc7Decoder().decode_level(data, width, height)
            return self._every_nth_pixel(rgba, width, height)
        return self._block_colours(data, width, height, picture.pixel_format is pixel_format.BC1)

    def _every_nth_pixel(self, rgba: bytes, width: int, height: int) -> List[Colour]:
        step = max(1, (width * height) // self.MOST_SAMPLES)
        return [(rgba[at], rgba[at + 1], rgba[at + 2]) for at in range(0, width * height * 4, 4 * step)]

    def _block_colours(self, data: bytes, width: int, height: int, is_bc1: bool) -> List[Colour]:
        """The colours of BC1, BC2 and BC3 blocks. BC2 and BC3 keep their colour in the block's last 8 bytes."""
        block_bytes = 8 if is_bc1 else 16
        blocks_wide, blocks_high = max(1, (width + 3) // 4), max(1, (height + 3) // 4)
        step = max(1, (blocks_wide * blocks_high * 16) // self.MOST_SAMPLES)
        samples: List[Colour] = []
        for block in range(0, blocks_wide * blocks_high, step):
            block_row, block_column = divmod(block, blocks_wide)
            at = block * block_bytes + (0 if is_bc1 else 8)
            for pixel, colour in enumerate(ColourBlock.colours(data[at:at + 8], four_colours_always=not is_bc1)):
                if block_column * 4 + (pixel & 3) < width and block_row * 4 + (pixel >> 2) < height:
                    samples.append(colour)
        return samples
