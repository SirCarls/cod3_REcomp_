"""The list of places the player's camos and gloves come from, and which of them are done.

The list is kept in the game's folder, so the next time one press is enough. A place that hasn't changed since it was
done is not gone through again."""
from __future__ import annotations

import hashlib
import json
import os
from pathlib import Path
from typing import Dict, Iterable, List, Optional

from .folder_source import FolderSource
from .pack_names import PackNames


class SourceStamp:
    """A short text that is another one as soon as a file in the place is new, gone, larger, smaller or changed."""
    # To be raised when the converters make something else, or more, of the same files: then every place is done anew.
    CONVERTERS = 2

    @classmethod
    def of(cls, place: Path) -> str:
        stamp = hashlib.sha1(f"{cls.CONVERTERS}\n".encode())
        for _path, file in FolderSource(place).files():
            stamp.update(f"{file.path}\t{file.size}\t{file.changed}\n".encode("utf-8", "surrogateescape"))
        return stamp.hexdigest()


class SourceList:
    """The player's list of places, kept in the game's folder, and which of them are done."""
    FILE = ("data", "cod3", "camo_and_glove_sources.json")
    SET_ASIDE = ".damaged"                            # added to the name of a list that makes no sense

    def __init__(self, file: Path) -> None:
        self._file = Path(file)
        self._read()

    @classmethod
    def in_game_folder(cls, game_folder: Path) -> "SourceList":
        return cls(Path(game_folder).joinpath(*cls.FILE))

    def places(self) -> List[Path]:
        return [Path(place) for place in self._stamps]

    def add(self, places: Iterable[Path]) -> None:
        """One that is in the list already stays where it is, and is done anew the next time."""
        self._read_again()
        self._stamps.update({str(place): "" for place in places})
        self._save()

    def remove(self, places: Iterable[Path]) -> None:
        self._read_again()
        for place in places:
            self._stamps.pop(str(place), None)
        self._save()

    def is_done(self, place: Path, stamp: str) -> bool:
        return self._stamps.get(str(place)) == stamp

    def set_done(self, place: Path, stamp: str) -> None:
        self._read_again()
        if str(place) in self._stamps:
            self._stamps[str(place)] = stamp
            self._save()

    def pack_names(self) -> PackNames:
        """What the places are called, no two of them the same."""
        if self._pack_names is None:
            self._pack_names = PackNames(self.places(), self._longer_names)
        return self._pack_names

    def _read(self) -> None:
        self._stamps: Dict[str, str] = {}             # place -> its stamp when it was done; "": not done yet
        self._longer_names: Dict[Path, str] = {}      # see PackNames
        self._pack_names: Optional[PackNames] = None
        self._is_damaged = False
        self._not_read: Optional[OSError] = None      # why the list that is there couldn't be read now
        try:
            rows = json.loads(self._file.read_text(encoding="utf-8"))["sources"]
        except FileNotFoundError:
            return                                    # no list yet
        except OSError as error:
            self._not_read = error
            return
        except (ValueError, KeyError, TypeError, RecursionError):
            rows = None
        self._is_damaged = not isinstance(rows, list)
        for row in rows if isinstance(rows, list) else ():
            if isinstance(row, dict) and isinstance(row.get("place"), str):
                self._stamps[row["place"]] = str(row.get("done", ""))
                if row.get("called"):
                    self._longer_names[Path(row["place"])] = str(row["called"])

    def _read_again(self) -> None:
        """Before every change: another window of the tool, or its command line, may have changed the list meanwhile.
        Raises OSError when it can't be read, for then writing one would lose what it has."""
        self._read()
        if self._not_read is not None:
            raise self._not_read

    def _save(self) -> None:
        self._file.parent.mkdir(parents=True, exist_ok=True)
        if self._is_damaged:                          # kept, for someone who can mend it
            os.replace(self._file, self._file.with_name(self._file.name + self.SET_ASIDE))
        temporary = self._file.with_name(self._file.name + ".tmp")
        longer_names = self.pack_names().longer
        rows = []
        for place, stamp in self._stamps.items():
            rows.append({"place": place, "done": stamp})
            if Path(place) in longer_names:
                rows[-1]["called"] = longer_names[Path(place)]
        try:
            temporary.write_text(json.dumps({"sources": rows}, indent=1), encoding="utf-8")
            os.replace(temporary, self._file)
        finally:
            temporary.unlink(missing_ok=True)          # still there only when the drive is full or locked
