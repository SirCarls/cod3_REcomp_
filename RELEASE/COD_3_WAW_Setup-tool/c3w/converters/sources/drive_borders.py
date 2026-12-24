"""Keeps a search on the drive of the folder the player picked."""
from __future__ import annotations

import os
import re
from pathlib import Path
from typing import FrozenSet, Optional


class DriveBorders:
    """A folder can hold whole other drives: on Linux below /mnt or /media, on Windows through a mounted folder. The
    player picked the folder and not those drives, so nothing on them is looked at. A game on one of them is imported
    by picking its own folder there."""

    MOUNT_LIST = Path("/proc/self/mountinfo")      # Linux's list of what is mounted where; other systems have none

    def __init__(self, picked: Path) -> None:
        self._picked = Path(picked)
        self._real_place = os.path.realpath(picked)
        self._drive = self._drive_of(self._real_place)
        self._mounted = self._mounted_folders()

    def is_another_drive(self, folder: Path) -> bool:
        """For a folder below the picked one, reached without following links. The list is asked first, so a drive
        that is mounted there isn't even asked who it is. What can't be told counts as another drive."""
        place = os.path.normpath(os.path.join(self._real_place, os.path.relpath(folder, self._picked)))
        if place in self._mounted:
            return True
        drive = self._drive_of(place)
        return drive is None or drive != self._drive

    @staticmethod
    def _drive_of(place: str) -> Optional[int]:
        try:
            return os.stat(place).st_dev
        except OSError:
            return None

    @classmethod
    def _mounted_folders(cls) -> FrozenSet[str]:
        """The fifth word of each line is the folder; odd letters in it are written as "\\040" and the like."""
        try:
            lines = cls.MOUNT_LIST.read_text(encoding="utf-8", errors="surrogateescape").splitlines()
        except OSError:
            return frozenset()
        words = [line.split(" ") for line in lines]
        return frozenset(re.sub(r"\\([0-7]{3})", lambda code: chr(int(code[1], 8)), word[4])
                         for word in words if len(word) > 4)
