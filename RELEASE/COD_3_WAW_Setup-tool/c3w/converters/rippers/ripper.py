"""What this tool wants from every ripper."""
from __future__ import annotations

import shutil
from abc import ABC, abstractmethod
from pathlib import Path
from typing import Callable, Iterable, Iterator, List, Optional, Set, Tuple

from ..errors import ConversionError, ImportEnded
from .level_content import LevelContent
from .ripper_program import RipperProgram
from .started_program import StartedProgram


class Ripper(ABC):
    """One ripper at work on one game's folder. It writes only into the folder it is given."""
    TITLE = ""
    MODEL, MATERIAL, PICTURE = "xmodel", "material", "image"     # what the rippers call them, all the same
    CAMO_LIST: Optional[str] = None        # its word for a game's own list of camos (see CamoList), if it writes them
    LEVEL_ENDING = ".ff"
    LONGEST_SILENCE = 600                  # seconds; reading a large level takes a while, and not every ripper says so

    def __init__(self, program: RipperProgram, game: str, game_folder: Path, work: Path, keep_free: int,
                 should_stop: Optional[Callable[[], bool]] = None) -> None:
        """game: what the ripper calls the game. work: an empty folder of our own; everything it writes lands there.
        keep_free: bytes that must stay free on that disk, for a game's pictures can be larger than the game."""
        self._program = program
        self._game = game
        self._game_folder = game_folder
        self._work = work
        self._keep_free = keep_free
        self._should_stop = should_stop
        self.refused: List[Tuple[str, str]] = []            # (level, why): what the ripper could not open

    @abstractmethod
    def contents(self) -> Iterator[LevelContent]:
        """What the game's level files hold, one after the other. Nothing is unpacked for it. A level that can't be
        opened goes to `refused` and costs only itself."""

    @abstractmethod
    def write(self, level: str, kind: str, names: Iterable[str]) -> Set[str]:
        """Writes these things of a level file, pictures as .dds and models as a file this tool reads. Nothing else of
        the level stays on the disk. Gives back the names that went wrong; why is in `refused`."""

    def write_loose_pictures(self, names: Iterable[str]) -> Set[str]:
        """Writes those of these pictures that can be had without opening a level, which is quicker by far. Gives back
        the names of those written."""
        return set()

    @property
    def written(self) -> Path:
        """The folder to look for them in: it has a folder for each level."""
        return self._work

    @staticmethod
    def _is_safe(name: str) -> bool:
        """Files are named after the things, and a ripper takes what starts with a dash for an option. So a name out of
        a mod must not lead out of the folder, and must not be an option."""
        parts = Path(name.replace("\\", "/")).parts
        return not name.startswith(("-", "/", "\\")) and ".." not in parts and ":" not in name and name != "*"

    def close(self) -> None:
        """Called before its folder is deleted."""

    def _run(self, arguments: Iterable[str]) -> List[str]:
        """Starts the ripper once and gives what it printed."""
        self._check_room()
        with StartedProgram(self._program.command(arguments), self._work, self._stop_or_full, self._program.environment,
                            self._written_so_far, self.LONGEST_SILENCE) as program:
            try:
                printed = list(program.lines())
            except ImportEnded:
                self._check_room()                    # says so when that was the cause
                raise
            if not program.ended_well:
                said = next((line for line in reversed(program.last_lines) if line.strip()), "it gave no reason")
                raise ConversionError(f"{self.TITLE} couldn't do it: {said}")
        return printed

    def _stop_or_full(self) -> bool:
        return self._is_full() or bool(self._should_stop and self._should_stop())

    def _is_full(self) -> bool:
        return shutil.disk_usage(self._work).free < self._keep_free

    def _written_so_far(self) -> int:
        """Bytes: a ripper that says nothing but writes is at work."""
        return sum(path.stat().st_size for path in self._work.rglob("*") if path.is_file())

    def _check_room(self) -> None:
        if self._is_full():
            raise ImportEnded(f"the disk with {self._work} has too little room left")
