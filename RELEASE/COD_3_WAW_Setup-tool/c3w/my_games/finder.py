"""Goes through the files and folders the player picked."""
from __future__ import annotations

import os
import threading
from pathlib import Path
from typing import Callable, Collection, Iterable, Iterator, List, Optional, Tuple

from ..common import Cancelled
from ..converters.sources.drive_borders import DriveBorders
from .disc_files import DiscFiles
from .file_recogniser import FileRecogniser
from .findings import Finding, NotUsable


class Finder:
    """Only what was picked is looked at: links aren't followed and another drive below a picked folder isn't
    entered. Files are opened to read, never to write."""

    DEEPEST = 8                      # folder levels below a picked folder

    def __init__(self, recogniser: FileRecogniser, cancel: Optional[threading.Event] = None,
                 leave_out: Collection[Path] = (), looking_at: Callable[[Path], None] = lambda path: None,
                 may_ask: bool = False) -> None:
        """`may_ask`: see FileRecogniser.recognise."""
        self._recogniser = recogniser
        self._cancel = cancel or threading.Event()
        self._leave_out = frozenset(os.path.realpath(folder) for folder in leave_out)
        self._looking_at = looking_at
        self._may_ask = may_ask

    def look(self, picked: Iterable[Path]) -> Iterator[Finding]:
        for path in picked:
            path = Path(path)
            if self._is_left_out(path):
                yield NotUsable(path, "This tool's own folder", "Pick your discs and downloads, not what was made "
                                "from them.")
            elif path.is_dir():
                yield from self._folder(path)
            elif path.is_file():
                yield from self._picked_file(path)
            else:
                yield NotUsable(path, "A file that isn't there", "It was moved, or its drive isn't connected.")

    def _is_left_out(self, path: Path) -> bool:
        place = Path(os.path.realpath(path))
        return any(Path(folder) in (place, *place.parents) for folder in self._leave_out)

    def _picked_file(self, path: Path) -> Iterator[Finding]:
        if path.name.lower() in DiscFiles.PROGRAMS:
            yield from self._ask(self._recogniser.disc_folder, path.parent)
            return
        found = self._ask(self._recognise, path)
        yield from found or [NotUsable(path, "Not a game file", "It's neither a disc, a map pack nor a title "
                                       "update.")]

    def _folder(self, picked: Path) -> Iterator[Finding]:
        borders = DriveBorders(picked)
        waiting: List[Tuple[Path, int]] = [(picked, 0)]
        while waiting:
            folder, depth = waiting.pop()
            if DiscFiles.is_disc_folder(folder):
                yield from self._ask(self._recogniser.disc_folder, folder)
                continue                         # a disc's own files aren't other finds
            files, folders = self._contents(folder)
            for file in files:
                yield from self._ask(self._recognise, file)
            if depth < self.DEEPEST:
                waiting += [(inner, depth + 1) for inner in reversed(folders)
                            if not borders.is_another_drive(inner)]

    def _contents(self, folder: Path) -> Tuple[List[Path], List[Path]]:
        files, folders = [], []
        try:
            with os.scandir(folder) as entries:
                for entry in sorted(entries, key=lambda e: e.name.lower()):
                    path = Path(entry.path)
                    if entry.is_symlink():
                        continue
                    if entry.is_file(follow_symlinks=False):
                        files.append(path)
                    elif entry.is_dir(follow_symlinks=False) and os.path.realpath(path) not in self._leave_out:
                        folders.append(path)
        except OSError:
            pass                                 # a folder the player may not open has nothing for them
        return files, folders

    def _recognise(self, path: Path) -> List[Finding]:
        return self._recogniser.recognise(path, self._cancel.is_set, self._may_ask)

    def _ask(self, recognise: Callable[[Path], List[Finding]], path: Path) -> List[Finding]:
        if self._cancel.is_set():
            raise Cancelled()
        self._looking_at(path)
        try:
            return recognise(path)
        except Cancelled:
            raise
        except Exception as error:  # noqa: BLE001 - one odd file must not end the look through all the others
            return [NotUsable(path, "A file that can't be read", str(error) or type(error).__name__)]
