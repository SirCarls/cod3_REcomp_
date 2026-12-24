"""Says what kind of disc image or console package a file is, by its bytes."""
from __future__ import annotations

from typing import BinaryIO, Optional, Tuple, Type

from .disc_file_system import DiscFileSystem
from .iso9660_disc import Iso9660Disc
from .xbox_disc import XboxDisc
from .xbox_package import XboxPackage


class DiscImages:
    """Says what kind of disc image or console package a file is, by its bytes."""
    # An Xbox disc also has a small DVD film in front, for people who put it into a DVD player: so it is asked first.
    KINDS: Tuple[Type[DiscFileSystem], ...] = (XboxPackage, XboxDisc, Iso9660Disc)

    @classmethod
    def kind_of(cls, image: BinaryIO) -> Optional[Type[DiscFileSystem]]:
        """None: it is no disc image this tool knows."""
        return next((kind for kind in cls.KINDS if kind.is_in(image)), None)
