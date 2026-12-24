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
from .vtex_reader import VtexReader
from .vtf_reader import VtfReader


class PictureReader:
    """Picks the right reader for a picture file by its first bytes, never by its name."""
    # File endings worth opening. A file with another ending is not a picture this tool reads.
    # When two files differ only in their ending, the one named first here wins: the game's own format before an
    # export of it, a moving picture before a still one.
    ENDINGS = (".iwi", ".dds", ".vtf", ".vtex_c", ".tga", ".gif", ".png", ".bmp")
    # Endings that are pictures, but not ones this tool reads: the player is told how to get one it does.
    NOT_READ = {ending: f"a {ending} picture (save it as .png, .tga or .dds)"
                for ending in (".jpg", ".jpeg", ".tif", ".tiff", ".webp")}
    # How those start, for one that has another ending: (its ending, where in the file, the bytes there).
    STARTS_NOT_READ = ((".jpg", 0, b"\xff\xd8\xff"), (".tif", 0, b"II*\0"), (".tif", 0, b"MM\0*"),
                       (".webp", 8, b"WEBP"))

    def __init__(self, normal_maps: bool = False) -> None:
        """normal_maps: also read the pictures that can only be normal maps."""
        self.takes_normal_maps = normal_maps
        self._readers_of_frames = (GifReader(), VtfReader(normal_maps))
        self._vtex_reader = VtexReader(normal_maps)
        # A .tga has no magic, so its reader is asked last.
        self._still_readers = (IwiReader(normal_maps), DdsReader(normal_maps), PngReader(), BmpReader(),
                               self._vtex_reader, TgaReader())

    def read_frames(self, data: bytes) -> FrameSequence:
        """Every picture of the file: one for a still picture, several for an animated .gif."""
        if len(data) > SafetyLimits.LARGEST_SOURCE_BYTES:
            raise ConversionError(f"over {SafetyLimits.LARGEST_SOURCE_BYTES >> 20} MB")
        for reader in self._readers_of_frames:
            if reader.can_read(data):
                return reader.read_frames(data)
        for ending, start, magic in self.STARTS_NOT_READ:
            if data.startswith(magic, start):
                raise ConversionError("whatever its name says, " + self.NOT_READ[ending])
        for reader in self._still_readers:
            if reader.can_read(data):
                return FrameSequence.still(reader.read(data))
        raise ConversionError("damaged, or not a picture this tool reads (" + ", ".join(self.ENDINGS) + ")")

    def read_small_frames(self, data: bytes, side: int) -> FrameSequence:
        """The same, for showing it `side` pixels wide: a smaller copy that the file has is enough, where only that
        can be read."""
        if VtexReader.can_read(data):
            return FrameSequence.still(self._vtex_reader.read(data, side))
        return self.read_frames(data)

    def read(self, data: bytes) -> Picture:
        """The file's picture; the first one of a moving picture."""
        return self.read_frames(data).first
