"""Reads the structure of a .gif file: its size, its colour tables, and its images with their timing.
The images' pixels stay packed here; gif_lzw.py unpacks them and gif_canvas.py draws them.
Written from the GIF89a specification (CompuServe, 1990)."""
from __future__ import annotations

from typing import List, Optional

from ...errors import ConversionError
from ..picture import check_side
from ...safety_limits import SafetyLimits
from ...byte_cursor import ByteCursor


class GifControl:
    """What the file says about how the next image is shown."""
    # What happens to an image's place on the canvas once its time is over.
    LEAVE, CLEAR, BRING_BACK = 1, 2, 3
    # A delay of 0 or 1 hundredth of a second means "as fast as you can". Browsers show such images for a tenth of a
    # second, so that is the speed people know those files by.
    SHORTEST_DELAY, DELAY_WHEN_SHORTER = 2, 10

    def __init__(self, flags: int = 0, delay: int = 0, transparent_colour: int = 0) -> None:
        self.afterwards = (flags >> 2) & 7
        self.hundredths = delay if delay >= self.SHORTEST_DELAY else self.DELAY_WHEN_SHORTER     # of a second
        self.transparent_colour: Optional[int] = transparent_colour if flags & 1 else None


class GifImage:
    """One image: its place on the canvas, its colours (red, green, blue, ...), and its packed pixels."""

    def __init__(self, left: int, top: int, width: int, height: int, is_interlaced: bool, colours: bytes,
                 pixel_bits: int, packed_pixels: bytes, control: GifControl) -> None:
        self.left, self.top, self.width, self.height = left, top, width, height
        self.is_interlaced = is_interlaced
        self.colours = colours
        self.pixel_bits = pixel_bits
        self.packed_pixels = packed_pixels
        self.control = control


class GifFile:
    """Reads the structure of a .gif: its size, its colour tables, and its images with their timing."""
    MAGICS = (b"GIF87a", b"GIF89a")
    EXTENSION, IMAGE, END = 0x21, 0x2C, 0x3B
    CONTROL_EXTENSION = 0xF9

    def __init__(self, data: bytes) -> None:
        self._cursor = ByteCursor(data, "a .gif file")
        self.width, self.height, flags = self._cursor.unpack("<HHB", 6)
        check_side(self.width, self.height)
        self._at = 13
        self._shared_colours = self._colour_table(flags)
        self.images: List[GifImage] = []
        self._read_blocks()
        if not self.images:
            raise ConversionError("a .gif without an image")

    def _read_blocks(self) -> None:
        control = GifControl()
        pixels = 0
        while self._at < len(self._cursor.data):      # some programs leave the end mark out
            block = self._cursor.take(self._at, 1)[0]
            self._at += 1
            if block == self.END:
                return
            if block == self.EXTENSION:
                kind = self._cursor.take(self._at, 1)[0]
                self._at += 1
                content = self._sub_blocks()
                if kind == self.CONTROL_EXTENSION and len(content) >= 4:
                    control = GifControl(content[0], content[1] | content[2] << 8, content[3])
            elif block == self.IMAGE:
                image = self._image(control)
                control = GifControl()                # it counts for one image only
                pixels += image.width * image.height + self.width * self.height
                if pixels > SafetyLimits.MOST_GIF_PIXELS:
                    raise ConversionError("a .gif with more pixels than this tool unpacks")
                self.images.append(image)
            else:
                raise ConversionError("a .gif with a block that isn't one")

    def _image(self, control: GifControl) -> GifImage:
        left, top, width, height, flags = self._cursor.unpack("<HHHHB", self._at)
        self._at += 9
        if width < 1 or height < 1 or left + width > self.width or top + height > self.height:
            raise ConversionError("a .gif image outside its picture")
        colours = self._colour_table(flags) or self._shared_colours
        if not colours:
            raise ConversionError("a .gif image without colours")
        pixel_bits = self._cursor.take(self._at, 1)[0]
        self._at += 1
        return GifImage(left, top, width, height, bool(flags & 0x40), colours, pixel_bits, self._sub_blocks(), control)

    def _colour_table(self, flags: int) -> bytes:
        """The colour table at the current place, if the flags say there is one: 2 to 256 colours, 3 bytes each."""
        if not flags & 0x80:
            return b""
        colours = self._cursor.take(self._at, 3 << ((flags & 7) + 1))
        self._at += len(colours)
        return colours

    def _sub_blocks(self) -> bytes:
        """A block's content: pieces of up to 255 bytes, each after its length; a length of 0 ends it."""
        pieces = []
        while True:
            length = self._cursor.take(self._at, 1)[0]
            self._at += 1
            if length == 0:
                return b"".join(pieces)
            pieces.append(self._cursor.take(self._at, length))
            self._at += length
