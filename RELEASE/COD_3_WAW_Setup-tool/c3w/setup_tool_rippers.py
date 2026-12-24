"""The rippers the setup tool starts for games that keep their files locked (converters/tables/rippers.json).

Three places are tried: the player's own version in input/rippers, what was fetched before, and the makers' downloads
(data/dependencies.json). Nothing is downloaded before the player said yes to it.
"""
from __future__ import annotations

import shutil
import threading
from pathlib import Path
from typing import Callable, Dict, Iterator, Optional

from . import common
from .common import Install, Log, NotApproved, SetupError
from .converters.errors import ConversionError
from .converters.rippers.ripper_folders import RipperFolders
from .converters.rippers.ripper_list import KnownRipper
from .converters.rippers.ripper_program import RipperProgram
from .converters.rippers.unpacked_ripper import UnpackedRipper
from .dependency_table import Dependency, DependencyTable, ThisSystem
from .pinned_download import PinnedDownloader
from .ripper_downloads import RipperDownload


class SetupToolRippers:
    """Its folder_of is what LockedGames asks for a ripper. A ripper that can't be had costs only the games that need
    it: the log says why, and the import goes on."""
    WINDOWS = "windows x86_64"
    OWN_FOLDER = "rippers"                      # in the input folder

    def __init__(self, tools_folder: Path, log: Log, cancel: threading.Event, confirm: Callable[[str], bool],
                 input_folder: Optional[Path] = None) -> None:
        """confirm: puts a yes/no question to the player (see RipperDownload)."""
        self._tools_folder = Path(tools_folder)
        self._own_folder = Path(input_folder or common.default_input_dir()) / self.OWN_FOLDER
        self._log = log
        self._download = RipperDownload(PinnedDownloader(log, cancel), confirm)
        self._found: Dict[str, Optional[Path]] = {}

    def folder_of(self, ripper: KnownRipper) -> Optional[Path]:
        """The folder with its program, or None. Camos and gloves both ask; the player is asked only once."""
        if ripper.title not in self._found:
            self._found[ripper.title] = self._own(ripper) or self._fetched(ripper)
        return self._found[ripper.title]

    def _own(self, ripper: KnownRipper) -> Optional[Path]:
        """The player's own version, unpacked or as it was downloaded. Whatever version it is: they put it there."""
        if not self._own_folder.is_dir():
            return None
        folder = RipperFolders([self._own_folder, *self._own_archives()]).folder_of(ripper)
        if folder is not None:
            self._log.info(f"{ripper.title}: your own version from {self._own_folder} is used.")
        return folder

    def _own_archives(self) -> Iterator[Path]:
        for archive in sorted(self._own_folder.iterdir()):
            if archive.is_file() and archive.name.lower().endswith(UnpackedRipper.ENDINGS):
                try:
                    yield self._unpacked(archive)
                except ConversionError as problem:
                    self._log.warn(str(problem))

    def _fetched(self, ripper: KnownRipper) -> Optional[Path]:
        dependency = DependencyTable.of_this_tool().programs[ripper.download]
        system = self._system_for(dependency)
        if system is None:
            self._log.warn(self._why_it_cannot_start(ripper, dependency))
            return None
        try:
            archive = self._download.fetch(dependency, system, self._tools_folder / "downloads",
                                           self._approval(dependency, system))
            return self._program_in(self._unpacked(archive), ripper)
        except NotApproved:
            self._log.info(f"{ripper.title} wasn't allowed, so nothing was downloaded. The games that need it wait.")
        except (SetupError, ConversionError) as problem:
            self._log.warn(f"{ripper.title}: {problem}")
        return None

    def _program_in(self, unpacked: Path, ripper: KnownRipper) -> Optional[Path]:
        folder = RipperFolders([unpacked]).folder_of(ripper)
        if folder is None:
            shutil.rmtree(unpacked, ignore_errors=True)          # so the next run unpacks it again
            self._log.warn(f"{ripper.title}: its program is missing after unpacking. Antivirus programs often take "
                           f"such tools away. If yours did and you trust {ripper.page}, allow the folder "
                           f"{unpacked.parent} there and press the button again.")
        return folder

    def _unpacked(self, archive: Path) -> Path:
        return UnpackedRipper(archive, self._tools_folder / self.OWN_FOLDER).folder()

    @classmethod
    def _system_for(cls, dependency: Dependency) -> Optional[str]:
        """Whose files are fetched: this system's, else Windows' when Wine is there to start them."""
        own = ThisSystem.name()
        if dependency.has(own):
            return own
        return cls.WINDOWS if dependency.has(cls.WINDOWS) and RipperProgram.wine() else None

    @classmethod
    def _why_it_cannot_start(cls, ripper: KnownRipper, dependency: Dependency) -> str:
        if dependency.has(cls.WINDOWS) and not ThisSystem.name().startswith("windows"):
            return (f"{ripper.title} is a Windows program, and Wine, which starts those on other systems, isn't "
                    "installed. Install Wine with your system's package manager and press the button again.")
        return f"{ripper.title} isn't made for this computer ({ThisSystem.name()})."

    def _approval(self, dependency: Dependency, system: str) -> Install:
        """What the player sees and says yes or no to."""
        return Install(f"ripper {dependency.name}", dependency.what(system),
                       str(self._tools_folder / self.OWN_FOLDER), dependency.size_text(system),
                       dependency.file(system).sites_text())
