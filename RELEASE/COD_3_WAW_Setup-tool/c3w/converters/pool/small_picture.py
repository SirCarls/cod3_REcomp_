"""The small picture that stands beside a found thing."""
from __future__ import annotations

from typing import Tuple

from ..errors import ConversionError
from ..pictures.readers.picture_reader import PictureReader
from ..pictures.thumbnail import Thumbnail
from ..safety_limits import SafetyLimits
from ..sources.source_file import SourceFile
from .stored_size import StoredSize


class SmallPicture:
    """What can be shown of one source picture: the bytes to keep for it, and what reading it told."""
    # The window shrinks these itself, far quicker than this tool can read them.
    SHOWN_AS_IT_IS = (b"\x89PNG\r\n\x1a\n",)
    LARGEST_SHOWN_AS_IT_IS = 8_000_000

    def __init__(self) -> None:
        self._reader = PictureReader()

    def of(self, file: SourceFile, data: bytes) -> Tuple[bytes, int]:
        """(a .png to show, b"" for none; how many frames the file has). Raises ConversionError when the picture can't
        be read at all. data: the file's bytes."""
        if not file.is_picture and data.startswith(self.SHOWN_AS_IT_IS):
            width, height = StoredSize.sides(data) or (0, 0)
            if not 0 < width <= SafetyLimits.LARGEST_SIDE or not 0 < height <= SafetyLimits.LARGEST_SIDE:
                raise ConversionError(f"size {width}x{height}")
            return (data if len(data) <= self.LARGEST_SHOWN_AS_IT_IS else b""), 1
        frames = file.read_small_frames(self._reader, Thumbnail.LONGEST_SIDE)
        return Thumbnail().png_of(frames.first), len(frames.frames)
