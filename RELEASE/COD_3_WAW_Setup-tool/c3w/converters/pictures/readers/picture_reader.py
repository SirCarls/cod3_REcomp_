"""Picks the right reader for a picture file by looking at its first bytes, never by trusting its name."""
from __future__ import annotations

from ...errors import ConversionError
from ..frame_sequence import FrameSequence
from ..picture import Picture
from ...safety_limits import SafetyLimits
from .bmp_reader import BmpReader
from .dds_reader import DdsReader
from .gif_reader import GifReader
from .iwi_reader import IwiReader
from .png_reader import PngReader
from .tga_reader import TgaReader


class PictureReader:
    # File endings worth opening. A file with another ending is not a picture this tool reads.
    # When two files differ only in their ending, the one named first here wins: the game's own format before an
    # export of it, a moving picture before a still one.
    ENDINGS = (".iwi", ".dds", ".tga", ".gif", ".png", ".bmp")
    # Endings that are pictures, but not ones this tool reads: the player is told how to get one it does.
    NOT_READ = {ending: f"a {ending} picture (save it as .png, .tga or .dds)"
                for ending in (".jpg", ".jpeg", ".tif", ".tiff", ".webp")}

    def __init__(self, normal_maps: bool = False) -> None:
        """normal_maps: also read the pictures that can only be normal maps."""
        self._gif_reader = GifReader()
        # A .tga has no magic, so its reader is asked last.
        self._still_readers = (IwiReader(normal_maps), DdsReader(normal_maps), PngReader(), BmpReader(),
                               TgaReader())

    def read_frames(self, data: bytes) -> FrameSequence:
        """Every picture of the file: one for a still picture, several for an animated .gif."""
        if len(data) > SafetyLimits.LARGEST_SOURCE_BYTES:
            raise ConversionError(f"over {SafetyLimits.LARGEST_SOURCE_BYTES >> 20} MB")
        if self._gif_reader.can_read(data):
            return self._gif_reader.read_frames(data)
        for reader in self._still_readers:
            if reader.can_read(data):
                return FrameSequence.still(reader.read(data))
        raise ConversionError("not a picture this tool reads (" + ", ".join(self.ENDINGS) + ")")

    def read(self, data: bytes) -> Picture:
        """The file's picture; the first one of a moving picture."""
        return self.read_frames(data).first
