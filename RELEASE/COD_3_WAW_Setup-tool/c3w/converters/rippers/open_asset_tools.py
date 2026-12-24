"""OpenAssetTools (Unlinker): Black Ops II.

Used: "--list" for the names in a level file, and "--include-assets" to write one kind of thing. It can't be asked for
single names, so it writes all pictures or models of a level into a folder beside, and what was asked for is taken out
of there. (All of Black Ops II's models alone are more than 11 GB.)

For each level it opens only some of the game's picture packs, and never those of the game's updates. So most pictures
are taken from the packs themselves (PicturePacks), and only what no pack has is asked of the ripper."""
from __future__ import annotations

import os
import posixpath
import shutil
from pathlib import Path
from typing import Iterable, Iterator, Set

from ..errors import ConversionError
from ..pictures.packs.picture_pack import PicturePack
from ..pictures.packs.picture_packs import PicturePacks
from ..sources.files_by_ending import FilesByEnding
from .level_content import LevelContent
from .ripper import Ripper


class OpenAssetTools(Ripper):
    """Starts OpenAssetTools (Unlinker), which opens Black Ops II, and keeps what is wanted of what it writes."""
    TITLE = "OpenAssetTools"
    CAMO_LIST = "camo"            # its word for a WeaponCamo, as "--list" prints it (not the game's own word)
    # It writes "images/skin_c.dds", "materials/skin.json", and a model once for every distance it is seen from:
    # "model_export/hands_lod0.xmodel_export" is the one seen up close.
    CLOSE_UP = "_lod0"

    def contents(self) -> Iterator[LevelContent]:
        for path in self._level_files().all():
            level = path.relative_to(self._game_folder).as_posix()[:-len(self.LEVEL_ENDING)]
            try:
                printed = self._run(["--no-color", "--list", self._program.written_for_it(path)])
            except ConversionError as error:
                self.refused.append((level, str(error)))
                continue
            yield LevelContent.from_lines(level, printed)

    def _level_files(self) -> FilesByEnding:
        return FilesByEnding(self._game_folder, self.LEVEL_ENDING)

    def write(self, level: str, kind: str, names: Iterable[str]) -> Set[str]:
        wanted = {self._in_files(name): name for name in names}
        kept, everything = self.written / level.replace("/", "~"), self._work / "everything"
        try:
            self._unpack(level, kind, everything)
            # (It also ends well when the picture packs it opened for this level don't have a picture.)
            return set(wanted.values()) - {wanted[name] for name in self._keep(wanted, everything, kept)}
        except OSError as error:
            self.refused.append((level, f"can't be kept: {error.strerror or error}"))
            return set(wanted.values())
        finally:
            shutil.rmtree(everything, ignore_errors=True)

    def _unpack(self, level: str, kind: str, everything: Path) -> None:
        """All of one kind, or as much of it as goes well."""
        place = self._program.written_for_it
        try:
            self._run(["--no-color", "--image-format", "DDS", "--model-format", "XMODEL_EXPORT",
                       "--include-assets", kind, "--search-path", self._search_path(),
                       "--output-folder", place(everything), place(self._level_files().without_ending(level))])
        except ConversionError as error:
            self.refused.append((level, str(error)))
            self._drop_the_last_one(everything)

    def write_loose_pictures(self, names: Iterable[str]) -> Set[str]:
        self._check_room()
        folder, written = self.written / "picture packs" / "images", set()
        folder.mkdir(parents=True, exist_ok=True)
        for name, data in PicturePacks(self._game_folder).pictures(sorted(filter(self._is_safe, names))):
            if self._stop_or_full():
                break
            try:
                (folder / (self._in_files(name) + PicturePacks.PICTURE_ENDING)).write_bytes(data)
                written.add(name)
            except (OSError, ValueError):              # not a name for a file here: the ripper may know another one
                continue
        return written

    @staticmethod
    def _in_files(name: str) -> str:
        """A thing's name as its file has it."""
        return name.replace("*", "_").lower()

    @staticmethod
    def _drop_the_last_one(everything: Path) -> None:
        """What it wrote before it went wrong is whole, but for the file that it was at."""
        files = [path for path in everything.rglob("*") if path.is_file()]
        if files:
            max(files, key=lambda path: path.stat().st_mtime_ns).unlink()

    def _keep(self, wanted: Iterable[str], everything: Path, kept: Path) -> Set[str]:
        """Moves the files of these things; gives back the names of which there were any."""
        found: Set[str] = set()
        for path in sorted(everything.glob("*/**/*")):
            _kind, _slash, name = path.relative_to(everything).as_posix().lower().partition("/")
            name = posixpath.splitext(name)[0]
            name = name[:-len(self.CLOSE_UP)] if name.endswith(self.CLOSE_UP) else name
            if name in wanted and path.is_file():
                target = kept / path.relative_to(everything)
                target.parent.mkdir(parents=True, exist_ok=True)
                os.replace(path, target)
                found.add(name)
        return found

    def _search_path(self) -> str:
        """The folders with the game's picture packs (.ipak)."""
        folders = sorted({path.parent for path in FilesByEnding(self._game_folder, PicturePack.ENDING).all()})
        return ";".join(map(self._program.written_for_it, folders or [self._game_folder]))

    @property
    def written(self) -> Path:
        return self._work / "written"
