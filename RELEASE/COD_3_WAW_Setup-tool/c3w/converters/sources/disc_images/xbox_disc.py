"""The discs of the Xbox and the Xbox 360."""
from __future__ import annotations

from typing import BinaryIO, List, Optional, Sequence

from ....common import SetupError
from ....xiso import MAGIC, PARTITIONS, SECTOR, XisoImage
from ...errors import ConversionError
from .disc_file_system import DiscFile, DiscFileSystem
from .file_pieces import FilePieces
from .xbox_360_title import Xbox360Program, Xbox360Title


class OpenedXboxDisc(XisoImage):
    """The setup tool's reader of these discs, on an image that is open already."""

    def __init__(self, image: BinaryIO) -> None:
        self._image = image
        super().__init__(getattr(image, "name", "disc image"))

    def _open(self) -> BinaryIO:
        return self._image

    def close(self) -> None:
        """Whoever opened the image closes it."""


class XboxDisc(DiscFileSystem):
    """Lists the files of an Xbox or Xbox 360 disc image."""
    KIND = "an Xbox disc"

    @classmethod
    def is_in(cls, image: BinaryIO) -> bool:
        for _name, start in PARTITIONS:
            image.seek(start + 32 * SECTOR)
            if image.read(len(MAGIC)) == MAGIC:
                return True
        return False

    @classmethod
    def files(cls, image: BinaryIO) -> List[DiscFile]:
        try:
            disc = OpenedXboxDisc(image)
        except SetupError as error:
            raise ConversionError(str(error)) from None
        if not disc.files:
            raise ConversionError("an Xbox disc image without files in it; it is damaged or cut short")
        return [DiscFile(entry.path, FilePieces([(disc.base + entry.sector * SECTOR, entry.size)]))
                for entry in disc.files]

    @classmethod
    def title(cls, image: BinaryIO, files: Sequence[DiscFile]) -> Optional[Xbox360Title]:
        """What the program says that the disc starts with. An older Xbox's is no .xex and says nothing."""
        program = next((file for file in files if file.path.lower() == Xbox360Program.NAME), None)
        if program is None:
            return None
        try:
            return Xbox360Program.title(lambda count: program.pieces.read(image, 0, count))
        except (ConversionError, ValueError, OSError):
            return None
