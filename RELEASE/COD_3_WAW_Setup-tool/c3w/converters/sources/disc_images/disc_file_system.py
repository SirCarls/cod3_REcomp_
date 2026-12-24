"""What every kind of disc image and console package has in common: a list of files, each somewhere in the image."""
from __future__ import annotations

from typing import BinaryIO, List, NamedTuple, Optional, Sequence

from .file_pieces import FilePieces
from .xbox_360_title import Xbox360Title


class DiscFile(NamedTuple):
    """A file on a disc: its path, and the parts of the image that it lies in."""
    path: str                         # "maps/mp/mp_crash.ff", "/" between folders
    pieces: FilePieces


class DiscFileSystem:
    """One way to keep files in an image. A new kind is one more class like this, named in DiscImages.KINDS."""
    KIND = ""                         # for the log: "an Xbox disc"

    @classmethod
    def is_in(cls, image: BinaryIO) -> bool:
        """Whether this image keeps its files so; told by its bytes, never by its name."""
        raise NotImplementedError

    @classmethod
    def files(cls, image: BinaryIO) -> List[DiscFile]:
        """Every file in it (no folders). Raises ConversionError when the list is damaged."""
        raise NotImplementedError

    @classmethod
    def title(cls, image: BinaryIO, files: Sequence[DiscFile]) -> Optional[Xbox360Title]:
        """What the image says about itself. None when it says nothing; that is no fault.
        files: what files() gave."""
        return None
