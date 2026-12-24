"""What the Xbox 360's graphics chip is told about a texture: six numbers of 32 bits (its "fetch constant").

The places of the parts are those the Xenia emulator documents (xe_gpu_texture_fetch_t); the project's own reader of
Call of Duty 3's pictures (engine/crates/xenos) was checked with them on that game's and World at War's files."""
from __future__ import annotations

from typing import NamedTuple, Optional, Sequence, Tuple


class TextureHead(NamedTuple):
    """What the Xbox 360's graphics chip is told about a texture: its size, its format and where it is."""
    is_tiled: bool
    pitch: int                        # how wide the picture is kept, in pixels
    format: int                       # the chip's number for how the pixels are kept
    byte_order: int                   # see ByteSwap
    width: int
    height: int
    channels: Tuple[int, ...]         # where red, green, blue and alpha come from: 0 to 3 as stored, 4: 0, 5: 1
    kind: int
    small_levels_are_packed: bool

    WORDS = 6
    FLAT = 1                          # kinds: a plain picture; others are cubes and volumes

    @classmethod
    def read(cls, words: Sequence[int], size: Optional[Tuple[int, int]] = None) -> "TextureHead":
        """size: the picture's width and height, where the file also has them elsewhere. Call of Duty 4 and World at War
        have these six numbers with the lowest byte first, though everything else in their files has the highest first:
        the order that gives the right size is taken."""
        head = cls._of(words)
        if size and size != (head.width, head.height):
            other = cls._of([int.from_bytes(word.to_bytes(4, "little"), "big") for word in words])
            head = other if size == (other.width, other.height) else head
        return head

    @classmethod
    def _of(cls, words: Sequence[int]) -> "TextureHead":
        channels = words[3] >> 1
        return cls(is_tiled=bool(words[0] >> 31), pitch=(words[0] >> 22 & 0x1FF) * 32, format=words[1] & 0x3F,
                   byte_order=words[1] >> 6 & 3, width=(words[2] & 0x1FFF) + 1, height=(words[2] >> 13 & 0x1FFF) + 1,
                   channels=tuple(channels >> 3 * number & 7 for number in range(4)), kind=words[5] >> 9 & 3,
                   small_levels_are_packed=bool(words[5] >> 11 & 1))
