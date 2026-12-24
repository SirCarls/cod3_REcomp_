"""The mean colour of a camo's colour map: the number a version 3 .c3camo file carries.

The game shows the gun's colour times the camo's colour over the camo's mean colour, so the mean decides how bright
a camo looks. For a file that doesn't carry it the game works it out from the full-size picture
(PicturePreparer::MeanOf in recomp/src/game/camo); a file that carries it is believed.

Plain pixels are all counted, which gives the game's number exactly. So is a block-compressed picture up to
1024 x 1024. Decoding every block of a larger one takes too long in Python (about 7 seconds at 4096 x 4096, half a
minute at 8192 x 8192, three times that for BC7), so a larger one is sampled: 65,536 whole blocks spread evenly over
it, each decoded exactly. Measured 2026-12-22 on five 4096 x 4096 test patterns (noise, a gradient, stripes, tiles,
nearly black with a few bright spots): the sampled mean was within 0.31% of the full count's, far less than the eye
can tell in a camo's brightness."""
from __future__ import annotations

import math
from typing import List, Sequence, Tuple

from . import pixel_format
from .bc7_decoder import Bc7Decoder
from .colour_block import ColourBlock
from .picture import Picture

Mean = Tuple[float, float, float]


class FullSizeMean:
    """The mean colour of a camo's colour map, which decides how bright the camo looks."""
    # Blocks decoded for one camo, all its frames together (16 pixels each). A picture with fewer is counted whole.
    MOST_BLOCKS = 65536
    # A flip book's frame still gets this many, however many frames share the budget.
    FEWEST_BLOCKS_A_FRAME = 256

    def of(self, frames: Sequence[Picture]) -> Mean:
        """The mean red, green and blue (0 to 1) of the full-size level of these pictures together. The pictures
        are the frames of one camo, so they are all the same size and count the same."""
        if not frames:
            return 0.0, 0.0, 0.0
        blocks_a_frame = max(self.FEWEST_BLOCKS_A_FRAME, self.MOST_BLOCKS // len(frames))
        means = [self._of_one(frame, blocks_a_frame) for frame in frames]
        return tuple(sum(mean[channel] for mean in means) / len(means) for channel in range(3))

    def _of_one(self, picture: Picture, most_blocks: int) -> Mean:
        level = picture.levels[0]
        if picture.pixel_format is pixel_format.RGBA8:
            pixels = picture.width * picture.height
            return tuple(sum(level[channel::4]) / (255.0 * pixels) for channel in range(3))
        sums, pixels = [0, 0, 0], 0
        for block_column, block_row in self._blocks_to_decode(picture, most_blocks):
            colours = self._block_colours(picture, level, block_column, block_row)
            for pixel, colour in enumerate(colours):
                if block_column * 4 + (pixel & 3) < picture.width and block_row * 4 + (pixel >> 2) < picture.height:
                    sums[0] += colour[0]
                    sums[1] += colour[1]
                    sums[2] += colour[2]
                    pixels += 1
        return tuple(channel_sum / (255.0 * pixels) for channel_sum in sums)

    def _blocks_to_decode(self, picture: Picture, most_blocks: int) -> List[Tuple[int, int]]:
        """(column, row) of the blocks to count: all of them, or one from each cell of an even grid over the
        picture. The place inside a cell is scrambled, so the samples can't fall in step with a repeating pattern."""
        blocks_wide, blocks_high = (picture.width + 3) // 4, (picture.height + 3) // 4
        if blocks_wide * blocks_high <= most_blocks:
            return [(column, row) for row in range(blocks_high) for column in range(blocks_wide)]
        cells_across = min(blocks_wide, max(1, round(math.sqrt(most_blocks * blocks_wide / blocks_high))))
        cells_down = min(blocks_high, max(1, most_blocks // cells_across))
        chosen = []
        for cell_row in range(cells_down):
            top, bottom = cell_row * blocks_high // cells_down, (cell_row + 1) * blocks_high // cells_down
            for cell_column in range(cells_across):
                left = cell_column * blocks_wide // cells_across
                right = (cell_column + 1) * blocks_wide // cells_across
                cell = cell_row * cells_across + cell_column
                chosen.append((left + self._scrambled(2 * cell) % (right - left),
                               top + self._scrambled(2 * cell + 1) % (bottom - top)))
        return chosen

    @staticmethod
    def _scrambled(number: int) -> int:
        """A fixed mix of a number's bits: the same on every machine and every run, but without a pattern."""
        number = ((number ^ (number >> 15)) * 0x2C1B3C6D) & 0xFFFFFFFF
        number = ((number ^ (number >> 12)) * 0x297A2D39) & 0xFFFFFFFF
        return number ^ (number >> 15)

    @staticmethod
    def _block_colours(picture: Picture, level: bytes, block_column: int, block_row: int):
        """The 16 colours of one block, as (red, green, blue, ...) tuples or lists."""
        blocks_wide = (picture.width + 3) // 4
        stored_format = picture.pixel_format
        at = (block_row * blocks_wide + block_column) * stored_format.bytes_per_unit
        if stored_format is pixel_format.BC7:
            rgba, _reserved = Bc7Decoder().decode_block(level[at:at + 16])
            return [rgba[pixel * 4:pixel * 4 + 3] for pixel in range(16)]
        if stored_format is pixel_format.BC1:
            return ColourBlock.colours(level[at:at + 8], four_colours_always=False)
        return ColourBlock.colours(level[at + 8:at + 16], four_colours_always=True)    # BC2, BC3: colour comes last
