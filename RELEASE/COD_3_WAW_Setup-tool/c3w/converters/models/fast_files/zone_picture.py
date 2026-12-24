"""One picture as a zone has it: its name, and on a console what its graphics chip needs to know to read it."""
from __future__ import annotations

from typing import List, NamedTuple, Optional, Tuple

from ...errors import ConversionError
from ...pictures.xbox_360.texture_head import TextureHead
from ...pictures.xbox_360.xbox_360_picture import Xbox360Picture
from .model_walk import ModelWalk
from .zone_format import ZoneFormat
from .zone_pointer import ZonePointer


class LargerSize(NamedTuple):
    """A size of a picture that is kept outside of the zone, in one of the picture's parts."""
    width: int
    height: int
    bytes_so_far: int                 # of this part and those with the smaller sizes, which lie behind it


class ZonePicture(NamedTuple):
    """One picture's structure in a zone: its size, its form, and where its pixels are."""
    name: str
    head: Optional[TextureHead] = None        # None on a PC
    pixel_bytes: int = 0
    pixels_at: Optional[int] = None           # where in the zone; None: not known, or not in the zone
    comes_late: bool = False                  # its pixels are at the end of the zone, with those of the others
    larger: Optional[Tuple[LargerSize, ...]] = None           # one for each part; None: all of it is in the zone


class ZonePictureReader:
    """Steps over one picture of a zone."""
    LARGEST_PIXELS = 64 * 1024 * 1024
    BYTES_SO_FAR = (1 << 26) - 1              # above it in the same number: how many levels
    CHIP_HEAD_STARTS_ON = 4

    def __init__(self, form: ZoneFormat) -> None:
        self._format = form

    def read(self, walk: ModelWalk, needs_name: bool = True) -> ZonePicture:
        """needs_name: refuses a picture that only has the address of its name, because something before it has the same
        one. Else its name is ""."""
        image = self._format.image.read(walk.stream)
        if needs_name:
            ZonePointer.must_follow(image.name, "pictures' names")
        name = walk.text() if ZonePointer.follows(image.name) else ""
        if not self._format.is_of_a_console:
            if self._follows(image.pixels_part, walk):
                self._step_over(self._format.pixel_head.read(walk.stream).pixel_bytes, name, walk)
            return ZonePicture(name)
        comes_late, larger = bool(getattr(image, "comes_late", 0)), self._larger(image)
        pixels_at = None
        if ZonePointer.follows(image.pixels_part) and not comes_late:
            pixels_at = walk.stream.at
            self._step_over(image.pixel_bytes, name, walk)
        words = image.texture if self._format.chip_texture is None else self._texture_behind(image, walk)
        head = TextureHead.read(words, (image.width, image.height)) if words else None
        if (head is not None and head.format == 0 and head.kind == 0
                and larger is not None and hasattr(image, "d3d_format")):
            fmt = image.d3d_format & 0x3F
            if fmt in Xbox360Picture.FORMATS:
                head = TextureHead(
                    is_tiled=True, pitch=0, format=fmt, byte_order=1,
                    width=image.width, height=image.height,
                    channels=Xbox360Picture.BLUE_FIRST if fmt == 6 else Xbox360Picture.AS_STORED,
                    kind=TextureHead.FLAT, small_levels_are_packed=False)
        if comes_late and not ZonePointer.follows(image.pixels_part):
            comes_late = False                        # it is only named here
        return ZonePicture(name, head, image.pixel_bytes, pixels_at, comes_late, larger)

    def _texture_behind(self, image, walk: ModelWalk) -> Optional[tuple]:
        """The chip's six numbers, in the games that write them behind the picture's pixels."""
        if not self._follows(image.chip_part, walk):
            return None
        head = self._format.chip_head.read(walk.stream)
        if not ZonePointer.follows(head.texture_part):
            return None
        layout = self._format.chip_texture
        walk.plan.place(layout.size, self.CHIP_HEAD_STARTS_ON)
        return layout.read(walk.stream).texture

    @staticmethod
    def _follows(pointer: int, walk: ModelWalk) -> bool:
        if pointer == ZonePointer.FOLLOWS_AND_IS_KEPT:
            walk.plan.place(4, 4)                     # where the game will keep the address of what follows
        return ZonePointer.follows(pointer)

    def _step_over(self, size: int, name: str, walk: ModelWalk) -> None:
        if size > self.LARGEST_PIXELS:
            raise ConversionError(f"picture {name} of {size} bytes")
        walk.stream.skip(size)

    @classmethod
    def _larger(cls, image) -> Optional[Tuple[LargerSize, ...]]:
        if not getattr(image, "is_in_parts", 0):
            return None
        sizes: List[LargerSize] = [LargerSize(one.width, one.height, one.levels_and_bytes & cls.BYTES_SO_FAR)
                                   for one in image.larger]
        return tuple(sizes)
