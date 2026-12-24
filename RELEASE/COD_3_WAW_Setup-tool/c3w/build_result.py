"""How a game's last build went, as a short file beside the game. [portable-1221] 2026-12-22

A build takes long and often nobody is watching. BUILD RESULT.txt says which step it is at while it runs, and
afterwards whether it went through, what went wrong, what was made and which log tells more. The user's name and
folders are taken out of it (logtools.Scrubber), so it can be handed on as it is."""
from __future__ import annotations

import contextlib
import time
from pathlib import Path
from typing import Callable, Iterator, List, Optional

from . import common, logtools, pc_check
from .common import Cancelled, Log

FILE_NAME = "BUILD RESULT.txt"
# Where a game's folder has its programs: this system's version, and the Windows version made on Linux.
PROGRAM_FOLDERS = ("bin", "bin-windows")

OnStep = Callable[[int, int, str], None]


class BuildResult:
    """One build of one game, followed from its start to its end."""

    def __init__(self, game: str, folder: Path, work: Path, log: Log):
        self.game = game
        self.folder = Path(folder)   # the game's own folder, which a first build makes on its way
        self.work = Path(work)       # where the file is until then, once the folder is this tool's
        self.log = log
        self.last_step = "none yet"
        self._started = time.time()
        self._free_at_start = self._free_space()

    def follow(self, on_step: Optional[OnStep]) -> OnStep:
        """A step callback for the build: notes each step and passes it on to `on_step`."""
        def noted(number: int, count: int, title: str) -> None:
            self.last_step = f"{number + 1} of {count}, {title}"
            self._write("BUILDING")
            if on_step:
                on_step(number, count, title)
        return noted

    @contextlib.contextmanager
    def recording(self) -> Iterator[None]:
        """Keeps the file up to date while the build in the `with` block runs, and says how it ended."""
        self._write("BUILDING")
        try:
            yield
        except (Cancelled, KeyboardInterrupt):
            self._write("STOPPED")
            raise
        except BaseException as problem:
            self._write("NOT BUILT", problem)
            raise
        self._write("BUILT", made=self._programs())

    def _write(self, outcome: str, problem: Optional[BaseException] = None, made: Optional[List[str]] = None) -> None:
        places = [p for p in (self.folder, self.work) if p.is_dir() and (p == self.folder or common.owns_work_dir(p))]
        if not places:
            return
        try:
            (places[0] / FILE_NAME).write_text(self._text(outcome, problem, made or []), encoding="utf-8")
            for earlier in places[1:]:
                (earlier / FILE_NAME).unlink(missing_ok=True)
        except OSError as e:
            self.log.debug(f"{FILE_NAME} couldn't be written in {places[0]}: {e}")

    def _text(self, outcome: str, problem: Optional[BaseException], made: List[str]) -> str:
        minutes = (time.time() - self._started) / 60
        facts = {"Started": time.strftime("%Y-%m-%d %H:%M", time.localtime(self._started)),
                 "Last change": f"{time.strftime('%Y-%m-%d %H:%M')}, after {minutes:.0f} minutes",
                 "Last step": self.last_step,
                 "Free space": f"{self._free_at_start} at the start, {self._free_space()} now",
                 "Log": self._log_name()}
        lines = [f"{self.game}: {outcome}", "", *(f"{name + ':':<13}{value}" for name, value in facts.items())]
        if problem:
            lines += ["", "What went wrong:", str(problem) or type(problem).__name__]
        if made:
            lines += ["", "What was made (SHA-256, size in bytes, file):", *made]
        lines += ["", *pc_check.system_lines()]
        return logtools.scrubber_for(self.folder)("\n".join(lines)) + "\n"

    def _free_space(self) -> str:
        return common.free_text(self.folder)

    def _log_name(self) -> str:
        if not self.log.file:
            return "none"
        try:
            return self.log.file.relative_to(self.folder).as_posix()
        except ValueError:   # the build stopped before the log moved to the game's folder
            return f"{self.log.file.name} in the work folder"

    def _programs(self) -> List[str]:
        files = [f for name in PROGRAM_FOLDERS for f in sorted((self.folder / name).glob("*")) if f.is_file()]
        files += sorted(self.folder.glob("*.AppImage"))
        return [f"{common.sha256_file(f)}  {f.stat().st_size:>10}  {f.relative_to(self.folder).as_posix()}"
                for f in files]


__all__ = ["BuildResult", "FILE_NAME"]
