"""Makes a Picture of an Xbox 360 texture: takes it out of its tiles and turns its bytes round."""
from __future__ import annotations

from typing import Dict, NamedTuple, Tuple

from ...errors import ConversionError
from .. import pixel_format
from ..picture import Picture, check_side
from ..stored_pixels import KeptBlocks, OneChannelBlocks, PlainChannels, StoredPixels, TwoChannelBlocks
from .byte_swap import ByteSwap
from .texture_head import TextureHead
from .tiles import Tiles


class ChipFormat(NamedTuple):
    """One of the ways the chip keeps pixels."""
    name: str
    block_side: int                   # pixels
    block_bytes: int
    channels: Tuple[int, ...]         # the order of the channels in a file; see TextureHead.channels
    stored: StoredPixels


class Xbox360Picture:
    """Reads the full-size level. The smaller ones lie apart from it, some of them packed together; the game makes its
    own from the full size."""
    AS_STORED, BLUE_FIRST = (0, 1, 2, 3), (2, 1, 0, 3)
    FORMATS: Dict[int, ChipFormat] = {
        6: ChipFormat("8888", 1, 4, BLUE_FIRST, PlainChannels("BGRA")),
        18: ChipFormat("DXT1", 4, 8, AS_STORED, KeptBlocks(pixel_format.BC1)),
        19: ChipFormat("DXT3", 4, 16, AS_STORED, KeptBlocks(pixel_format.BC2)),
        20: ChipFormat("DXT5", 4, 16, AS_STORED, KeptBlocks(pixel_format.BC3)),
        49: ChipFormat("DXN", 4, 16, AS_STORED, TwoChannelBlocks()),
        59: ChipFormat("DXT5A", 4, 8, AS_STORED, OneChannelBlocks())}
    PACKED_SIDE = 16                  # a picture with a side of 16 pixels or less lies in the tile of the small levels

    def __init__(self, normal_maps: bool = False) -> None:
        """normal_maps: also take a picture that can only be a normal map. As a colour picture it would be nonsense."""
        self._takes_normal_maps = normal_maps

    @classmethod
    def pitch_of(cls, chip_format: int, width: int) -> int:
        """How wide a picture of this width is kept: in whole tiles."""
        form = cls.FORMATS.get(chip_format)
        unit = Tiles.SIDE * (form.block_side if form else 1)
        return -(-width // unit) * unit

    def read(self, head: TextureHead, pixels: bytes) -> Picture:
        """pixels: from where the full-size level starts."""
        check_side(head.width, head.height)
        if head.kind != TextureHead.FLAT:
            raise ConversionError("a cube or volume map")
        form = self.FORMATS.get(head.format)
        if form is None:
            raise ConversionError(f"Xbox 360 picture format {head.format} is not known")
        if form.stored.is_normal_map and not self._takes_normal_maps:
            raise ConversionError("a two-channel normal map (DXN)")
        if head.channels != form.channels:
            raise ConversionError(f"an Xbox 360 {form.name} picture with its colours in an unknown order")
        level = form.stored.level(self._in_order(head, form, pixels), head.width, head.height)
        return Picture(form.stored.becomes, head.width, head.height, [level], read_as=f"Xbox 360, {form.name}")

    @classmethod
    def _in_order(cls, head: TextureHead, form: ChipFormat, pixels: bytes) -> bytes:
        side, size = form.block_side, form.block_bytes
        width, height = (head.width + side - 1) // side, (head.height + side - 1) // side
        pitch = max(head.pitch // side, width)
        across, down = cls._start(head, side)
        try:
            if head.is_tiled:
                rows = Tiles.in_rows(pixels, width, height, pitch, size, (across, down))
            else:
                rows = b"".join(pixels[(row * pitch + across) * size:][:width * size]
                                for row in range(down, down + height))
                if len(rows) != width * height * size:
                    raise ValueError("a picture that is cut short")
        except ValueError as error:
            raise ConversionError(str(error)) from None
        return ByteSwap.undo(head.byte_order, rows)

    @classmethod
    def _start(cls, head: TextureHead, block_side: int) -> Tuple[int, int]:
        """Where the picture begins in its tile, in blocks. A small one shares the tile with its smaller levels, which
        lie in front of it: to its left, or above it when it is wider than tall."""
        if not head.small_levels_are_packed or min(head.width, head.height) > cls.PACKED_SIDE:
            return 0, 0
        aside = cls.PACKED_SIDE // block_side
        return (0, aside) if (head.width - 1).bit_length() > (head.height - 1).bit_length() else (aside, 0)
