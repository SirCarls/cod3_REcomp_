"""Turns the folder (or file) the player picked into the list of files a converter wants to look at: loose files,
files inside .iwd/.pk3/.zip archives, and pictures inside Black Ops III .xpak files."""
from __future__ import annotations

from pathlib import Path
from typing import Callable, Collection, Iterator, List, Optional, Tuple

from ..safety_limits import SafetyLimits
from .archive_source import ArchiveSource
from .folder_source import FolderSource
from .game_folders import GameFolders
from .source_file import SourceFile
from .xpak_source import XpakSource


class SourceFinder:
    DEEPEST_BESIDE = 2          # exporters keep a model's pictures beside it, in "_images/<material>"

    def __init__(self, picked: Path, wants: Callable[[str], bool],
                 wants_beside: Optional[Callable[[str], bool]] = None, leave_out: Collection[Path] = ()) -> None:
        """wants: says from a file's path alone (small letters, "/" between folders) whether to look at it.
        wants_beside: the same for the other files in the folder of a file that was picked on its own, for a file
        that is no use without them (a model and its pictures). None: only what was picked.
        leave_out: folders in the picked one that are not looked into."""
        self.picked = Path(picked)
        self._wants = wants
        self._wants_beside = wants_beside
        self._leave_out = leave_out
        self.refused: List[Tuple[str, str]] = []     # (what, why), for the log
        self.cut_short = False                       # True when the file limit stopped the search
        # A picture picked on its own belongs to the pack its folder is, just as when the folder is picked.
        self._pack = self.picked.name if self.picked.is_dir() else (
            self.picked.stem if self._holds_files(self.picked) else self.picked.absolute().parent.name)
        self._pack_title = next((game.title for folder, game in GameFolders([self.picked]).found
                                 if folder == self.picked), "")

    def files(self) -> Iterator[SourceFile]:
        for count, file in enumerate(self._wanted_files()):
            if count == SafetyLimits.MOST_SOURCE_FILES:
                self.cut_short = True
                return
            file.picked, file.pack, file.pack_title = self.picked, self._pack, self._pack_title
            yield file

    def _wanted_files(self) -> Iterator[SourceFile]:
        folder = FolderSource(self.picked, leave_out=self._leave_out)
        for path, file in folder.files():
            yield from self._files_of(path, file)
        self.refused.extend((name, "another drive; pick the folder on it to use its files")
                            for name in folder.other_drives)
        if self._wants_beside and self.picked.is_file() and not self._holds_files(self.picked):
            for path, file in FolderSource(self.picked.parent, self.DEEPEST_BESIDE).files():
                if path != self.picked and self._wants_beside(file.path.lower()):
                    yield file

    @staticmethod
    def _holds_files(path: Path) -> bool:
        return path.suffix.lower() == XpakSource.ENDING or ArchiveSource.is_archive(path)

    def _files_of(self, path: Path, file: SourceFile) -> Iterator[SourceFile]:
        ending = path.suffix.lower()
        if ending == XpakSource.ENDING:
            # the mod's name is its folder's; for a lone .xpak file, the file's own name
            mod_name = path.parent.name if path != self.picked else path.stem
            source = XpakSource(path, file.path, mod_name)
            yield from source.files()
            self.refused.extend(source.refused)
        elif ArchiveSource.is_archive(path):
            yield from ArchiveSource(path, file.path).files(self._wants)
        elif self._wants(file.path.lower()):
            yield file
