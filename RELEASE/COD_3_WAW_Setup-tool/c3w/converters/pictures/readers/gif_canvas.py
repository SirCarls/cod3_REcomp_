"""The picture a .gif's images are drawn on, one over the other, to make its frames."""
from __future__ import annotations

from typing import List

from .. import pixel_format
from ..picture import Picture
from .gif_file import GifControl, GifImage
from .gif_lzw import GifLzwDecoder


class GifCanvas:
    """Red, green, blue and alpha are kept apart, a byte a pixel. Whole rows are recoloured with bytes.translate and
    whole planes are mixed as one long number, so no step here works pixel by pixel."""
    CHANNELS = range(4)
    # The rows of an interlaced image are stored in four passes: (first row, step).
    PASSES = ((0, 8), (4, 8), (2, 4), (1, 2))

    def __init__(self, width: int, height: int) -> None:
        self.width, self.height = width, height
        self._planes: List[bytes] = [bytes(width * height) for _ in self.CHANNELS]     # see-through at first

    def frame_of(self, image: GifImage) -> Picture:
        """Draws the image and returns what the canvas then shows. Then does what the image asks for once its time is
        over: leave it, clear its place, or bring back what was there before."""
        before = list(self._planes)
        rows = self._rows(image)
        mask = self._on_canvas(image, [row.translate(self._mask_table(image)) for row in rows])
        for channel in self.CHANNELS:
            colours = self._on_canvas(image, [row.translate(self._colour_table(image, channel)) for row in rows])
            self._planes[channel] = self._mixed(before[channel], colours, mask)
        shown = self._as_picture()
        if image.control.afterwards == GifControl.BRING_BACK:
            self._planes = before
        elif image.control.afterwards == GifControl.CLEAR:
            place = self._on_canvas(image, [b"\xff" * image.width] * image.height)
            nothing = bytes(self.width * self.height)
            self._planes = [self._mixed(plane, nothing, place) for plane in self._planes]
        return shown

    def _rows(self, image: GifImage) -> List[bytes]:
        """The image's rows from top to bottom, a colour number a pixel."""
        numbers = GifLzwDecoder().decode(image.packed_pixels, image.pixel_bits, image.width * image.height)
        stored = [numbers[at:at + image.width] for at in range(0, len(numbers), image.width)]
        if not image.is_interlaced:
            return stored
        rows = [b""] * image.height
        order = [row for first, step in self.PASSES for row in range(first, image.height, step)]
        for row, content in zip(order, stored):
            rows[row] = content
        return rows

    @staticmethod
    def _mask_table(image: GifImage) -> bytes:
        """Colour number -> 255 where the image is drawn, 0 where the canvas shows through."""
        table = bytearray(b"\xff" * 256)
        if image.control.transparent_colour is not None:
            table[image.control.transparent_colour] = 0
        return bytes(table)

    @staticmethod
    def _colour_table(image: GifImage, channel: int) -> bytes:
        """Colour number -> the red, green, blue or alpha of that colour. Numbers past the table are black."""
        if channel == 3:
            return b"\xff" * 256
        return image.colours[channel::3].ljust(256, b"\0")

    def _on_canvas(self, image: GifImage, rows: List[bytes]) -> bytes:
        """The rows at the image's place on a plane that is 0 everywhere else."""
        if image.width == self.width and image.height == self.height:
            return b"".join(rows)
        plane = bytearray(self.width * self.height)
        for number, row in enumerate(rows):
            start = (image.top + number) * self.width + image.left
            plane[start:start + image.width] = row
        return bytes(plane)

    @staticmethod
    def _mixed(below: bytes, above: bytes, mask: bytes) -> bytes:
        """above where the mask is 255, below where it is 0."""
        mask_bits = int.from_bytes(mask, "little")
        below_bits, above_bits = int.from_bytes(below, "little"), int.from_bytes(above, "little")
        return (below_bits ^ ((below_bits ^ above_bits) & mask_bits)).to_bytes(len(below), "little")

    def _as_picture(self) -> Picture:
        rgba = bytearray(self.width * self.height * 4)
        for channel in self.CHANNELS:
            rgba[channel::4] = self._planes[channel]
        return Picture(pixel_format.RGBA8, self.width, self.height, [bytes(rgba)], read_as="gif")
