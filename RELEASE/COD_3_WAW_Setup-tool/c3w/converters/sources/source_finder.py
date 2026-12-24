"""Sweeps through the folder (or file) the player picked and gives the files a converter wants to look at: loose files,
files inside archives, disc images and console packages (and archives inside those), and pictures inside Black Ops III
.xpak files. What a file is, its bytes say; its name only saves looking at films, sounds and programs."""
from __future__ import annotations

import posixpath
from collections import Counter
from pathlib import Path
from typing import (TYPE_CHECKING, Callable, Collection, Counter as Counted, Dict, Iterable, Iterator, List, NamedTuple,
                    Optional, Tuple)

from ..errors import ConversionError, Fault, ImportEnded
from ..safety_limits import SafetyLimits
from .archive import Archive
from .archive_opener import ArchiveOpener
from .archive_parts import ArchiveParts
from .disc_image_source import DiscImageSource
from .file_holder import FileHolder
from .file_kinds import FileKinds
from .folder_source import FolderSource
from .game_folders import GameFolders
from .known_games import KnownGame, KnownGames
from .pack_names import Pack
from .source_file import SourceFile
from .title_updates import TitleUpdates
from .unfinished_download import UnfinishedDownload
from .valve.vpk_archive import VpkArchive
from .valve.weapon_finishes import WeaponFinishes
from .xpak_source import XpakSource

if TYPE_CHECKING:
    from ..models.fast_files.console_pictures import PicturesInLevels
    from ..rippers.locked_games import LockedGames


class Thing(NamedTuple):
    """Something on the pile of what is still to be looked at."""
    file: SourceFile
    look_inside: Optional[Callable[[], List[SourceFile]]]       # gives the files it holds; None: it holds none
    depth: int                                                  # how many files around it


class SourceFinder:
    """Goes through one place that the player picked, and gives every file that is wanted there."""
    DEEPEST_BESIDE = 2          # exporters keep a model's pictures beside it, in "_images/<material>"
    ASKS_TO_STOP_EVERY = 500    # files of a folder
    DEEPEST_ARCHIVE = 3         # an archive in an archive in an archive

    def __init__(self, picked: Path, wants: Callable[[str], bool],
                 wants_beside: Optional[Callable[[str], bool]] = None, leave_out: Collection[Path] = (),
                 archives: Optional[ArchiveOpener] = None, locked_games: Optional["LockedGames"] = None,
                 levels: Optional["PicturesInLevels"] = None, with_weapon_finishes: bool = False) -> None:
        """wants: says from a file's path alone (small letters, "/" between folders) whether to look at it.
        wants_beside: the same for the other files in the folder of a file that was picked on its own, for a file
        that is no use without them (a model and its pictures). None: only what was picked.
        leave_out: folders in the picked one that are not looked into.
        archives, locked_games: open the archives, and the games that a ripper is needed for; whoever gives them closes
        them when the files have been read.
        levels: gives the pictures in the level files of a console's games; None: those aren't looked into.
        with_weapon_finishes: also give Counter-Strike's (see weapon_finishes.py)."""
        self.picked = Path(picked)
        self._start = ArchiveParts.opened_by(self.picked)            # another file only for a later part of an archive
        self._wants = wants
        self._wants_beside = wants_beside
        self._leave_out = leave_out
        self._archives = archives or ArchiveOpener()
        self._locked_games = locked_games
        self._levels = levels
        self._weapon_finishes = WeaponFinishes() if with_weapon_finishes else None
        self._updates = self._archives.updates
        self.refused: List[Tuple[str, str]] = []     # (what, why), for the log
        self.cut_short = False                       # True when the file limit stopped the search
        self.not_known: Counted[Tuple[str, bytes]] = Counter()       # (ending, first bytes) of files of no known kind
        self._pack = self._archives.pack_names.of(self.picked)
        self._games = games = GameFolders([self.picked]).found
        self._pack_title = next((game.title for folder, game in games if folder == self.picked), "")
        # The folders of games that a ripper opens in this import.
        self._opened_by_rippers = [folder for folder, game in games if folder not in leave_out
                                   and locked_games is not None and locked_games.opens(game)]
        self._places: Dict[str, str] = {             # the first part of a file's path -> the game folder of that name
            folder.relative_to(self.picked).parts[0]: folder.relative_to(self.picked).as_posix()
            for folder, _game in games if folder != self.picked}

    def files(self) -> Iterator[SourceFile]:
        for count, file in enumerate(self._wanted_files()):
            if count == SafetyLimits.MOST_SOURCE_FILES:
                self.cut_short = True
                return
            file.picked, file.pack, file.pack_title = self.picked, self._pack, self._pack_title
            file.place = self._places.get(file.path.split("/", 1)[0], "")
            yield file

    def _wanted_files(self) -> Iterator[SourceFile]:
        """The sweep: a pile of things still to be looked at, which starts with what the player picked. A file that
        holds files puts them on the pile; any other is given on when it is wanted. It ends when the pile is empty."""
        pile = [self._updates_first(self._picked_things())]
        steps = 0
        while pile:
            steps += 1
            if steps % self.ASKS_TO_STOP_EVERY == 0:
                self._archives.stop_when_told()
            thing = next(pile[-1], None)
            if thing is None:
                pile.pop()
            elif thing.look_inside is not None:
                self._archives.stop_when_told()
                pile.append(self._updates_first(self._things_in(thing)))
                if self._is_a_level(thing.file.path) and self._is_wanted(thing.file):
                    yield thing.file                      # besides its pictures it has models
            elif self._is_wanted(thing.file):
                yield thing.file
        if self._wants_beside and self.picked.is_file() and not Pack.holds_files(self._start):
            for path, file in FolderSource(self.picked.parent, self.DEEPEST_BESIDE).files():
                if path != self.picked and self._wants_beside(file.path.lower()):
                    yield file

    def _updates_first(self, things: Iterable[Thing]) -> Iterator[Thing]:
        """Else in their order."""
        def place(thing: Thing) -> int:
            may_be_one = thing.look_inside is not None and not self._is_a_level(thing.file.path)
            return TitleUpdates.place_in_line(thing.file) if may_be_one else 0

        return iter(sorted(things, key=place))

    def _picked_things(self) -> Iterator[Thing]:
        folder = FolderSource(self._start, leave_out=self._leave_out)
        parts: List[str] = []
        for number, (path, file) in enumerate(folder.files(), 1):
            if number % self.ASKS_TO_STOP_EVERY == 0:
                self._archives.stop_when_told()
            parts += [file.path] if ArchiveParts.name_of(file.path) is not None else []
            is_picked = path == self._start
            if UnfinishedDownload.is_one(path, file.size, folder.beside):
                self._refuse_unfinished(file.path)
            elif self._is_for_a_ripper(path):
                continue
            elif (is_picked or not self._is_hidden(file.path)) and not FileHolder.is_a_later_part(path.as_posix()):
                yield Thing(file, self._way_into(path, file), 0)
        self._refuse_without_a_first(parts)
        self.refused.extend((name, "another drive; pick the folder on it to use its files")
                            for name in folder.other_drives)
        yield from self._locked_things()

    def _locked_things(self) -> Iterator[Thing]:
        """What a ripper gets out of the games in the picked folder, as if it lay in the game's folder."""
        for folder, game in self._games:
            if folder in self._opened_by_rippers:
                place = folder.relative_to(self.picked).as_posix()
                yield Thing(SourceFile(place if place != "." else folder.name, 0, bytes),
                            lambda folder=folder, game=game, place=place: self._files_of_locked(folder, game, place), 0)

    def _files_of_locked(self, folder: Path, game: KnownGame, place: str) -> List[SourceFile]:
        files = [file for file in self._locked_games.files_of(folder, game) if self._wants(file.path.lower())]
        for file in files:
            file.path = f"{place}/{file.path}" if place != "." else file.path
        return files

    def _is_for_a_ripper(self, path: Path) -> bool:
        return any(self._locked_games.gets_from(folder, path) for folder in self._opened_by_rippers)

    def _refuse_unfinished(self, path: str) -> None:
        """Said once for each file, and only for those that would have been looked at."""
        name = UnfinishedDownload.name_when_finished(path)
        is_told = any(told == name and why == UnfinishedDownload.WHY for told, why in self.refused)
        if not is_told and (self._wants(name.lower()) or FileHolder.by_name(name) is not None):
            self.refused.append((name, UnfinishedDownload.WHY))

    def _refuse_without_a_first(self, paths: Iterable[str]) -> None:
        self.refused.extend((path, "a part of an archive in several files, and the first of them isn't here: put all "
                                   "of them into one folder") for path in ArchiveParts.without_a_first(paths))

    def _way_into(self, path: Path, file: SourceFile) -> Optional[Callable[[], List[SourceFile]]]:
        """How to get at the files in this file on the disk; None when it holds none."""
        if path.suffix.lower() == XpakSource.ENDING:
            # the mod's name is its folder's; for a lone .xpak file, the file's own name
            mod_name = path.parent.name if path != self._start else path.stem
            return lambda: self._files_of_xpak(XpakSource(path, file.path, mod_name))
        if self._is_a_level(file.path):
            return self._way_into_level(file)
        holder = FileHolder.on_disk(path)
        if holder is None:
            if FileHolder.by_name(path.name) is not None and not DiscImageSource.PACKAGE_NAME.search(path.name):
                self.refused.append((file.path, "no archive or disc image, whatever its name says: a broken "
                                                "download or a saved web page; get it again"))
            return None
        # What is in a picked archive has the same path as in the folder it would be unpacked to.
        shown_as = "" if path == self._start else file.path
        return lambda: self._files_of(self._archives.on_disk(path, holder, shown_as))

    def _is_a_level(self, path: str) -> bool:
        return self._levels is not None and self._levels.may_be_one(path.lower())

    def _way_into_level(self, file: SourceFile) -> Optional[Callable[[], List[SourceFile]]]:
        """None for one that would have to be unpacked first, only to see that it is no console's. (Games come on
        discs and in folders; an archive with level files is a mod for the PC.)"""
        return (lambda: self._levels.files_of(file)) if file.has_quick_head else None

    def _files_of_xpak(self, source: XpakSource) -> List[SourceFile]:
        files = list(source.files())
        self.refused.extend(source.refused)
        return files

    def _files_of(self, archive: Archive) -> List[SourceFile]:
        found = self._weapon_finishes.in_archive(archive) if (
            self._weapon_finishes is not None and isinstance(archive, VpkArchive)) else None
        if found is not None:                        # the game says itself which they are: nothing else in it is one
            finishes, refused = found
            self.refused.extend(refused)
            return finishes

        def is_worth_a_look(path: str) -> bool:
            return not self._is_hidden(path) and (
                self._wants(path) or FileHolder.by_name(path) is not None or FileHolder.is_a_later_part(path)
                or self._is_a_level(path)
                or (archive.HAS_QUICK_HEADS and FileKinds.tells_nothing(posixpath.splitext(path)[1])))
        listed = list(archive.files(is_worth_a_look))
        if archive.title is not None:
            game = KnownGames.with_number(archive.title.game)
            if game is not None and game.is_this_game():
                return []
        return self._updates.without_replaced(archive, listed)

    def _things_in(self, thing: Thing) -> Iterator[Thing]:
        """The files that this one holds, in its own order: files that are read in this order are unpacked in one
        go."""
        try:
            files = thing.look_inside()
        except ImportEnded:
            raise
        except Exception as error:                   # a damaged or unheard-of file costs itself alone
            self.refused.append((thing.file.path, Fault.words(error)))
            return
        self._refuse_without_a_first(file.path for file in files)
        found = [(file, None if file.is_picture or file.known_use is not None or self._is_a_level(file.path)
                  else FileHolder.in_archive(file)) for file in files if not FileHolder.is_a_later_part(file.path)]
        if thing.depth + 1 == self.DEEPEST_ARCHIVE:
            self.refused.extend((file.path, "too deep, in an archive inside others")
                                for file, holder in found if holder)
            found = [(file, holder) for file, holder in found if not holder]
        for file, holder in found:
            if holder:
                file.expect()
        for file, holder in found:
            way_in = (self._way_into_nested(file, holder, files) if holder else
                      self._way_into_level(file) if self._is_a_level(file.path) else None)
            yield Thing(file, way_in, thing.depth + 1)

    def _way_into_nested(self, file: SourceFile, holder: FileHolder,
                         beside: List[SourceFile]) -> Callable[[], List[SourceFile]]:
        return lambda: self._files_of(self._archives.inside(file, holder, beside))

    def _is_wanted(self, file: SourceFile) -> bool:
        """By its name; by its bytes when its name says nothing about it."""
        path = file.path.lower()
        if file.known_use is not None or file.is_picture or self._wants(path):
            return True
        if not file.has_quick_head or not FileKinds.tells_nothing(file.ending):
            return False
        try:
            head = file.read_head(FileKinds.HEAD)
        except ConversionError:
            return False
        kind = FileKinds.by_start(head)
        if kind is None or not self._wants(posixpath.splitext(path)[0] + kind.endings[0]):
            self.not_known[file.ending, head[:4]] += kind is None
            return False
        file.known_ending = kind.endings[0]
        return True

    @staticmethod
    def _is_hidden(path: str) -> bool:
        """Systems hide files whose names start with a dot. In packs they are previews, and what a Mac left there."""
        return path.rsplit("/", 1)[-1].startswith(".")
