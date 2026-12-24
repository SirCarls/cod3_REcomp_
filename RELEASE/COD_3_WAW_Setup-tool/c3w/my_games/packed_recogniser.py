"""Tells what is in a .7z, .rar or .zip without unpacking it."""
from __future__ import annotations

import dataclasses
import threading
from pathlib import Path, PurePosixPath
from typing import Callable, List, Optional

from ..common import SetupError
from .disc_recogniser import DiscRecogniser
from .file_headers import PackageHeader
from .findings import Finding, FoundDisc, FoundPack, NotUsable
from .known_archives import KnownArchives
from .package_recogniser import PackageRecogniser
from .packed_file import PackedDisc, PackedFile, SevenZipSource


class PackedRecogniser:
    """Finds the disc or the map packs inside a packed file."""
    WHAT = "A packed file (.7z or .rar)"
    UNPACK_FIRST = "Unpack it, then add what was in it."
    MOST_PACKAGES = 32               # each one looked at means going through the archive again

    def __init__(self, discs: DiscRecogniser, packages: PackageRecogniser, seven_zip: SevenZipSource,
                 known: KnownArchives) -> None:
        self._discs = discs
        self._packages = packages
        self._seven_zip = seven_zip
        self._known = known
        self._lock = threading.Lock()    # two pages may ask about one file; the second then finds it known

    def recognise(self, path: Path, should_stop: Callable[[], bool], may_ask: bool) -> List[Finding]:
        """`may_ask`: whether the player can be asked to let the tool download 7-Zip."""
        if PackedFile.is_later_part(path):
            return []
        with self._lock:
            found = self._known.recall(path)
            if found is not None:
                return found
            seven_zip = self._seven_zip.get(should_stop, may_ask)
            if seven_zip is None:
                return [NotUsable(path, self.WHAT, "Opening it needs 7-Zip: add the file again and let the tool "
                                  "download it (about 2 MB).")]
            if path.suffix.lower() == ".rar" and not seven_zip.unpacks_rar:
                return [NotUsable(path, "A packed file (.rar)", "This computer's 7-Zip can't open .rar files. "
                                  + self.UNPACK_FIRST)]
            found = self._look_inside(PackedFile(path, seven_zip))
            self._known.remember(path, found)
            return found

    def _look_inside(self, packed: PackedFile) -> List[Finding]:
        try:
            if any(entry.is_locked for entry in packed.entries):
                return [NotUsable(packed.path, "A packed file with a password", self.UNPACK_FIRST)]
            disc = packed.disc()
            found = [self._disc(packed, disc)] if disc else self._packages_in(packed)
        except SetupError as error:
            return [NotUsable(packed.path, self.WHAT, str(error))]
        return found or [self._nothing(packed)]

    def _disc(self, packed: PackedFile, disc: PackedDisc) -> Finding:
        program = packed.read_program(disc)
        if program is None:
            return self._discs.without_a_program(packed.path)
        finding = self._discs.by_program(packed.path, program)
        return dataclasses.replace(finding, unpacks_to=disc.size) if isinstance(finding, FoundDisc) else finding

    def _packages_in(self, packed: PackedFile) -> List[Finding]:
        """Marketplace files have no ending, or one of letters and numbers without a meaning."""
        found = []
        likely = [entry for entry in packed.entries if entry.size >= PackageHeader.SIZE]
        for entry in likely[:self.MOST_PACKAGES]:
            head = packed.read_start(entry, PackageHeader.SIZE)
            if head[:4] in PackageHeader.MAGICS:
                finding = self._packages.recognise(packed.path, head)
                found.append(dataclasses.replace(finding, unpacks_to=entry.size)
                             if isinstance(finding, FoundPack) else finding)
        return found

    def _nothing(self, packed: PackedFile) -> NotUsable:
        nested = any(PurePosixPath(entry.name.lower()).suffix in PackedFile.ARCHIVE_ENDINGS
                     for entry in packed.entries)
        return NotUsable(packed.path, self.WHAT, "Another packed file is in it. " + self.UNPACK_FIRST if nested else
                         "There is no disc, map pack or title update in it.")

    def opened(self, path: Path, should_stop: Callable[[], bool]) -> Optional[PackedFile]:
        """For unpacking; None without a 7-Zip."""
        seven_zip = self._seven_zip.get(should_stop, may_ask=True)
        return PackedFile(path, seven_zip) if seven_zip else None
