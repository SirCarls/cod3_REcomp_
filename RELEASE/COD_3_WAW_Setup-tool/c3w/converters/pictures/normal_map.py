"""Normal maps: pictures of how a surface leans at each spot, which make a flat sleeve look like folded cloth."""
from __future__ import annotations

from . import pixel_format
from .bc7_decoder import Bc7Decoder
from .number_block import NumberBlock
from .picture import Picture
from .plain_copy import PlainCopy


class NormalMap:
    """Call of Duty's own normal maps keep how far a spot leans to the right in alpha and how far down in green, and
    the game's renderer reads them that way. A normal map that was saved as a common picture has the first in red and
    an alpha that says nothing: 255 everywhere."""

    @classmethod
    def as_the_games_keep_it(cls, picture: Picture) -> Picture:
        """The picture itself or, when its alpha says nothing, one with red's numbers there."""
        if not cls._alpha_is_full(picture):
            return picture
        is_plain = picture.pixel_format is pixel_format.RGBA8
        levels = picture.levels if is_plain else [PlainCopy.of(picture)]
        return Picture(pixel_format.RGBA8, picture.width, picture.height, list(map(cls._red_into_alpha, levels)),
                       picture.read_as, picture.note)

    @staticmethod
    def _red_into_alpha(rgba: bytes) -> bytes:
        turned = bytearray(rgba)
        turned[3::4] = rgba[0::4]
        return bytes(turned)

    @classmethod
    def _alpha_is_full(cls, picture: Picture) -> bool:
        """Whether the alpha of every pixel is 255."""
        level, stored = picture.levels[0], picture.pixel_format
        if stored is pixel_format.RGBA8:
            return level[3::4].count(255) == len(level) // 4
        if stored is pixel_format.BC1:
            return True                                        # at most it cuts holes, which no normal map has
        blocks = {level[at:at + stored.bytes_per_unit] for at in range(0, len(level), stored.bytes_per_unit)}
        if stored is pixel_format.BC2:
            return all(block[:8] == b"\xff" * 8 for block in blocks)
        if stored is pixel_format.BC3:
            return all(min(NumberBlock.numbers(numbers)) == 255 for numbers in {block[:8] for block in blocks})
        # A BC7 block says which of 8 ways it is stored in by the lowest bit it has set; the first 4 have no alpha.
        decoder = Bc7Decoder()
        return all(block[0] & 15 or min(decoder.decode_block(block)[0][3::4]) == 255 for block in blocks)
