"""Tells what one file is by its first bytes, and hands it to the reader for that kind."""
from __future__ import annotations

from pathlib import Path
from typing import Callable, List

from .. import map_packs
from ..common import SetupError
from .catalog import GameCatalog
from .disc_recogniser import DiscRecogniser
from .file_headers import PackageHeader
from .findings import Finding, FoundPcPatch, NotUsable
from .known_archives import KnownArchives
from .package_recogniser import PackageRecogniser, ZipRecogniser
from .packed_file import PackedFile, SevenZipSource
from .packed_recogniser import PackedRecogniser


class FileRecogniser:
    """Picks the right reader for a file by what it holds; its name says nothing."""
    ZIP_MAGIC = b"PK\x03\x04"
    OTHER_ARCHIVES = (b"7z\xbc\xaf\x27\x1c", b"Rar!\x1a\x07")
    SMALLEST_IMAGE = 256 << 20       # an image under another name is only looked for in files of a disc's size

    def __init__(self, catalog: GameCatalog, seven_zip: SevenZipSource, known: KnownArchives) -> None:
        self._discs = DiscRecogniser(catalog)
        self._packages = PackageRecogniser(catalog)
        self._zips = ZipRecogniser(self._packages)
        self.archives = PackedRecogniser(self._discs, self._packages, seven_zip, known)

    def disc_folder(self, folder: Path) -> List[Finding]:
        return [self._discs.recognise(folder)]

    def recognise(self, path: Path, should_stop: Callable[[], bool] = lambda: False,
                  may_ask: bool = False) -> List[Finding]:
        """What the file is; nothing when it has nothing to do with these games. OSError when it can't be read.
        `may_ask`: whether the player can be asked for something this needs (see PackedRecogniser)."""
        patch = map_packs.identify(path)
        if patch is not None or map_packs.looks_like_patch(path):
            return [FoundPcPatch(path, patch.title if patch else path.name)]
        with open(path, "rb") as opened:
            head = opened.read(PackageHeader.SIZE)
        if head[:4] in PackageHeader.MAGICS:
            return [self._packages.recognise(path, head)]
        is_zip = head[:4] == self.ZIP_MAGIC
        if head.startswith(self.OTHER_ARCHIVES) or (is_zip and self._zips.holds_a_disc(path)):
            return self.archives.recognise(path, should_stop, may_ask)
        if is_zip:
            return self._zips.recognise(path)
        return self._disc_image(path)

    def _disc_image(self, path: Path) -> List[Finding]:
        named_as_image = path.suffix.lower() in PackedFile.IMAGE_ENDINGS
        if not named_as_image and path.stat().st_size < self.SMALLEST_IMAGE:
            return []
        try:
            return [self._discs.recognise(path)]
        except (SetupError, ValueError):
            return [NotUsable(path, "A disc image that isn't an Xbox disc", "Its game files can't be found. It may "
                              "be cut off, or a disc of another kind.")] if named_as_image else []
