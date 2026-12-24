"""Cuts a sprite sheet (one picture holding a grid of frames) into its frames, each a picture of its own.

The game shows a flip book as one texture per frame, so a frame never bleeds into its neighbour and each has its own
smaller levels. Nothing is decoded or compressed again here: a frame's bytes are copied out of the sheet's."""
from __future__ import annotations

from typing import List

from ..errors import ConversionError
from .picture import Picture


class FlipBookCutter:
    """Cuts a sheet with a grid of frames into its frames, each a picture of its own."""
    MOST_GRID_CELLS = 64          # columns or rows of a sheet

    def cut(self, sheet: Picture, columns: int, rows: int, frame_count: int = 0) -> List[Picture]:
        """The frames, left to right and top row first. frame_count is for a sheet whose last row isn't full
        (0 = every cell). Raises ConversionError when the sheet can't be cut that way."""
        if not (1 <= columns <= self.MOST_GRID_CELLS and 1 <= rows <= self.MOST_GRID_CELLS):
            raise ConversionError(f"a flip book grid of {columns} x {rows}")
        frame_count = frame_count or columns * rows
        if not 2 <= frame_count <= columns * rows:
            raise ConversionError(f"{frame_count} frames in a {columns} x {rows} grid")
        if sheet.width % columns or sheet.height % rows:
            raise ConversionError(f"a {sheet.width}x{sheet.height} picture can't be cut into {columns} x {rows} "
                            "equal frames")
        frame_width, frame_height = sheet.width // columns, sheet.height // rows
        level_count = self._levels_that_cut_cleanly(sheet, frame_width, frame_height)
        if level_count == 0:
            raise ConversionError(f"its {frame_width}x{frame_height} frames don't end on its 4-pixel blocks, so they "
                            "can't be cut out without decoding")
        frames = []
        for index in range(frame_count):
            column, row = index % columns, index // columns
            levels = [self._cut_level(sheet, level, column, row, frame_width >> level, frame_height >> level)
                      for level in range(level_count)]
            frames.append(Picture(sheet.pixel_format, frame_width, frame_height, levels, sheet.read_as, sheet.note))
        return frames

    @staticmethod
    def _levels_that_cut_cleanly(sheet: Picture, frame_width: int, frame_height: int) -> int:
        """How many of the sheet's levels hold every frame as whole pixels (and whole blocks, in a block format).
        The game makes the smaller levels a frame is left without."""
        unit = sheet.pixel_format.block_side or 1
        count = 0
        for level in range(len(sheet.levels)):
            width, height = frame_width >> level, frame_height >> level
            exact = width << level == frame_width and height << level == frame_height
            if not exact or width % unit or height % unit or width == 0 or height == 0:
                break
            count += 1
        return count

    @staticmethod
    def _cut_level(sheet: Picture, level: int, column: int, row: int, width: int, height: int) -> bytes:
        """One frame's part of one level of the sheet: rows of pixels, or rows of blocks."""
        pixel_format = sheet.pixel_format
        unit = pixel_format.block_side or 1                   # pixels to a stored unit, each way
        sheet_units_across = max(1, sheet.width >> level) // unit
        units_across, units_down = width // unit, height // unit
        row_bytes = units_across * pixel_format.bytes_per_unit
        data, cut = sheet.levels[level], []
        for unit_row in range(units_down):
            start = ((row * units_down + unit_row) * sheet_units_across + column * units_across) * \
                pixel_format.bytes_per_unit
            cut.append(data[start:start + row_bytes])
        return b"".join(cut)
