"""Another program at work: started without a window, listened to line by line, and always ended with this tool."""
from __future__ import annotations

import os
import subprocess
import threading
import time
from collections import deque
from pathlib import Path
from typing import Callable, Deque, Iterator, Mapping, Optional, Sequence

from ...common import kill_tree
from ..errors import ConversionError, ImportEnded


class StartedProgram:
    """with StartedProgram(command, folder, should_stop) as program:
           for line in program.lines(): ..."""
    STOP_IS_ASKED_EVERY = 0.2          # seconds
    LONGEST_TURN = 5.0                 # seconds of silence that count between two of these questions
    LAST_LINES_KEPT = 20               # for the log, when it fails

    def __init__(self, command: Sequence[str], folder: Path, should_stop: Optional[Callable[[], bool]] = None,
                 environment: Optional[Mapping[str, str]] = None, shows_life: Optional[Callable[[], object]] = None,
                 longest_silence: Optional[float] = None) -> None:
        """folder: where it works; what it writes with a relative path lands there.
        environment: its environment variables; None: those of this tool.
        longest_silence: seconds after which a program that does nothing is taken for stuck; None: it may take
        forever. Doing something is printing a line, or a change in what shows_life gives."""
        self._should_stop = should_stop or (lambda: False)
        self._shows_life = shows_life or (lambda: None)
        self._longest_silence = longest_silence
        self._silent_for = 0.0
        self._was_stopped = False
        self._is_stuck = False
        self._done = threading.Event()
        self.last_lines: Deque[str] = deque(maxlen=self.LAST_LINES_KEPT)
        try:
            self._process = subprocess.Popen(
                list(command), cwd=str(folder), env=environment, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT, start_new_session=os.name != "nt",
                creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
        except OSError as error:
            raise ConversionError(f"{Path(command[0]).name} doesn't start: {error}")
        self._watcher = threading.Thread(target=self._end_when_told, daemon=True)
        self._watcher.start()

    def _end_when_told(self) -> None:
        """At work beside the program: ends it when the player stops the import, and when it is stuck."""
        life, last_turn = self._shows_life(), time.monotonic()
        while not self._done.wait(self.STOP_IS_ASKED_EVERY):
            self._was_stopped = self._should_stop()
            this_turn = time.monotonic()
            # A computer that slept, or a tool that was held, has a long turn in which the program could do nothing.
            self._silent_for += min(this_turn - last_turn, self.LONGEST_TURN)
            last_turn = this_turn
            if self._longest_silence is not None and self._silent_for > self._longest_silence:
                before, life = life, self._shows_life()
                self._is_stuck = before == life
                self._silent_for = 0.0
            if self._was_stopped or self._is_stuck:
                kill_tree(self._process)
                return

    def lines(self) -> Iterator[str]:
        """What it prints, as it comes, until it ends."""
        for raw in self._process.stdout:
            self._silent_for = 0.0
            line = raw.decode("utf-8", "replace").rstrip()
            self.last_lines.append(line)
            yield line
        self._process.wait()
        if self._was_stopped:
            raise ImportEnded("it was stopped")
        if self._is_stuck:
            raise ConversionError(f"it did nothing for {self._longest_silence / 60:.0f} minutes and was ended")

    @property
    def ended_well(self) -> bool:
        return self._process.wait() == 0

    def __enter__(self) -> "StartedProgram":
        return self

    def __exit__(self, *_) -> None:
        self._done.set()
        self._watcher.join()
        if self._process.poll() is None:
            kill_tree(self._process)
        self._process.stdout.close()
        self._process.wait()
