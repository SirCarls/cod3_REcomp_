"""World at War's six marketplace downloads: which files are the real ones and what may be in them."""
from __future__ import annotations

import contextlib
import threading
from dataclasses import dataclass
from pathlib import Path, PurePosixPath
from typing import Dict, Iterator, List, Tuple

from .. import addons
from ..common import Log, SetupError
from ..stfs import Entry, StfsError, StfsPackage
from .catalog import GameCatalog
from .file_headers import PackageHeader


@dataclass(frozen=True)
class WawPackage:
    """One of the six downloads: its name, its size and its maps."""
    name: str
    package_name: str
    size: int
    maps: Tuple[str, ...] = ()


class WawPackages:
    """The list of the six, and the check of a file against it."""
    # By the SHA-1 of the whole file, as the marketplace served it.
    KNOWN: Dict[str, WawPackage] = {
        "748df8d0fa1635c67243ad618e8e7a3804c7bc9b": WawPackage(
            "Map Pack 1", "8BCE7252243411E912CB52E1935328F29BEB1AF441", 443641856,
            ("mp_kneedeep", "mp_nachtfeuer", "mp_subway", "nazi_zombie_asylum")),
        "308aabbdd5154d15a7a2f53f2111ba438450b8b3": WawPackage(
            "Map Pack 2", "2CF93973C9A1CEA807FD0A2F99E2B0791E1E569541", 479760384,
            ("mp_docks", "mp_kwai", "mp_stalingrad", "nazi_zombie_sumpf")),
        "de45202f7fe29ee570297ba46205e9f59138f314": WawPackage(
            "Map Pack 3", "EB02D36E09E9878FC1F3966F2B1A93F9226F28D241", 585826304,
            ("mp_bgate", "mp_drum", "mp_vodka", "nazi_zombie_factory")),
        "097264f2314db515649afb753ad901e70c204d78": WawPackage(
            "Makin", "E12D7B2C95F3A88CCB65B3DA0A65F8A377E077A841", 72310784, ("mp_makin_day",)),
        "121f2c6ab8304c80131c7909f0374b6ddc7b48a6": WawPackage(
            "FG-42 rifle", "033D68B96472D92C6B05D304663409CC0498448B41", 57344),
        "d668d6e0402b3d0eba86163357344ed82e30d5bc": WawPackage(
            "M1A1 carbine", "8FF8044D6B46601C981E10D44B3691A757846D9841", 57344),
    }
    TOP_ENDINGS = frozenset({".ff", ".id", ".tok", ".bik"})      # levels, the pack's id, unlock tokens, films
    TOP_NAMES = frozenset({"spa.bin"})
    PICTURE_FOLDER = "highmip"
    SOUND_FOLDERS = frozenset({"sfx", "stream", "voiceovers"})
    SOUND_ENDING = ".xma"

    @contextlib.contextmanager
    def in_file(self, path: Path, scratch: Path, cancel: threading.Event, log: Log
                ) -> Iterator[List[Tuple[Path, str]]]:
        """The packages in a file, each with its checksum. Those in a zip are copied to
        `scratch` for as long as they are in use."""
        with open(path, "rb") as opened:
            is_package = opened.read(4) in PackageHeader.MAGICS
        if is_package:
            yield [(path, addons.sha1_of(path, cancel))]
            return
        copies = addons.packages_in_zip(path, scratch, cancel, log)
        try:
            yield copies
        finally:
            for copy, _ in copies:
                Path(copy).unlink(missing_ok=True)

    def check(self, file: Path, checksum: str, shown_as: str) -> WawPackage:
        """The package, when it is one of the six and holds only what those hold."""
        known = self.KNOWN.get(checksum)
        if known is None or file.stat().st_size != known.size:
            raise SetupError(f"{shown_as} isn't a World at War download this tool knows, or it is damaged. Only "
                             "unchanged ones are added.")
        try:
            with StfsPackage(file) as package:
                if package.title_id != GameCatalog.WAW.title_id or package.content_type != PackageHeader.ADD_ON:
                    raise SetupError(f"{shown_as} isn't a World at War add-on.")
                entries = package.entries()
        except StfsError as error:
            raise SetupError(f"{shown_as}: {error}") from None
        self._check_contents(entries, known, shown_as)
        return known

    def _check_contents(self, entries: List[Entry], known: WawPackage, shown_as: str) -> None:
        odd = next((entry.path for entry in entries if not self._belongs(entry)), None)
        if odd is not None:
            raise SetupError(f"{shown_as}: unexpected file {odd}")
        there = {entry.path.lower() for entry in entries}
        lacking = [level for level in known.maps if f"{level}.ff" not in there]
        if lacking:
            raise SetupError(f"{shown_as}: {', '.join(lacking)} isn't in it, as it should be in {known.name}")

    def _belongs(self, entry: Entry) -> bool:
        path = PurePosixPath(entry.path.lower())
        top, depth = path.parts[0], len(path.parts)
        if depth == 1 and entry.is_dir:
            return top == self.PICTURE_FOLDER or top in self.SOUND_FOLDERS
        if depth == 1:
            return path.suffix in self.TOP_ENDINGS or path.name in self.TOP_NAMES
        if top == self.PICTURE_FOLDER:
            return depth == 2 and not entry.is_dir
        return top in self.SOUND_FOLDERS and (entry.is_dir or path.suffix == self.SOUND_ENDING)
