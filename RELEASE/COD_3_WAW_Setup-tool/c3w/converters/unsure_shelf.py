"""What was found but may not be what the player wants: a uniform with "camo" in its name, say. Nothing gets lost and
nobody is asked: it is made ready and laid on a shelf beside the game's own folder, and the setup tool's page shows it
with a picture. "Add" moves it into the game as it is; nothing has to be read again.

    data/cod3/unsure/camos/        files and index.tsv as in data/cod3/camos (the game doesn't look here)
                           notes.json      id -> why it is unsure
                           <id>.png        its small picture"""
from __future__ import annotations

import json
from pathlib import Path
from typing import Dict, Iterable, List, NamedTuple

from .asset_library import AssetLibrary
from .pictures.picture import Picture
from .pictures.thumbnail import Thumbnail


class UnsureThing(NamedTuple):
    """One thing on the shelf, for a person to look at."""
    asset_id: str
    name: str
    about: str                    # its size and such
    why: str
    picture: Path                 # a small .png; may be missing


class UnsureShelf:
    """What was found but may not be what the player wants, ready to be looked at and added."""
    FOLDER = "unsure"
    NOTES = "notes.json"
    # The page can show and search this many. What doesn't fit is told in the log, by name.
    MOST = 10_000
    MOST_BYTES = 2_000_000_000

    def __init__(self, library: AssetLibrary) -> None:
        """library: the game's own, which the things may go to."""
        self._game = library
        self.library = type(library)(self.folder_for(library.folder))
        self._why: Dict[str, str] = self._read_notes()
        self._sizes = {asset_id: self._size_of(asset_id) for asset_id in self.library.ids()}
        self._bytes = sum(self._sizes.values())
        self._is_changed = False

    @classmethod
    def folder_for(cls, library_folder: Path) -> Path:
        return library_folder.parent / cls.FOLDER / library_folder.name

    @property
    def has_room(self) -> bool:
        return len(self.library) < self.MOST and self._bytes < self.MOST_BYTES

    def things(self) -> List[UnsureThing]:
        return [UnsureThing(entry.asset_id, entry.name, entry.about, self._why.get(entry.asset_id, ""),
                            self._picture_file(entry.asset_id)) for entry in self.library.entries()]

    def keep(self, asset_id: str, why: str, picture: Picture) -> None:
        """To be called when the thing has been stored in `library`."""
        self._why[asset_id] = why
        self.library.write_whole(self._picture_file(asset_id), Thumbnail().png_of(picture))
        self._bytes -= self._sizes.get(asset_id, 0)
        self._sizes[asset_id] = self._size_of(asset_id)
        self._bytes += self._sizes[asset_id]
        self._is_changed = True

    def add_to_game(self, asset_ids: Iterable[str]) -> int:
        """Returns how many it moved. When it ends early, what it has moved is in the game and the rest still here."""
        moved = 0
        try:
            for asset_id in self._game.take_from(self.library, asset_ids):
                self.drop([asset_id])
                moved += 1
        finally:
            self.save()
        return moved

    def drop(self, asset_ids: Iterable[str]) -> None:
        for asset_id in asset_ids:
            if asset_id in self._why or asset_id in self._sizes:
                self._bytes -= self._sizes.pop(asset_id, 0)
                self.library.remove(asset_id)
                self._why.pop(asset_id, None)
                self._picture_file(asset_id).unlink(missing_ok=True)
                self._is_changed = True

    def save(self) -> None:
        if self._is_changed:
            self.library.save_index()
            self.library.write_whole(self.library.folder / self.NOTES,
                                     json.dumps(self._why, indent=1).encode("utf-8"))
            self._is_changed = False

    def _read_notes(self) -> Dict[str, str]:
        try:
            notes = json.loads((self.library.folder / self.NOTES).read_text(encoding="utf-8"))
            return {asset_id: str(why) for asset_id, why in notes.items() if asset_id in self.library}
        except (OSError, ValueError, AttributeError):
            return {}                                 # none yet, or damaged: the things are shown without their reasons

    def _picture_file(self, asset_id: str) -> Path:
        return self.library.folder / f"{asset_id}.png"

    def _size_of(self, asset_id: str) -> int:
        return sum(path.stat().st_size for path in self.library.files_of(asset_id) if path.is_file())
