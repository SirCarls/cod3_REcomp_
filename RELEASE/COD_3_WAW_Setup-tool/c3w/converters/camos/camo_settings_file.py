"""An optional text file the player can put beside a camo's pictures to say how it moves.

Its name is "<camo>.camo.txt" (for one camo) or "camo.txt" (for every camo in that folder). One setting a line:

    name = Dragon Fire
    # Pattern widths a second: to the right, downwards.
    crawl = 0 0.12
    # A flip book: frames across x frames down.
    frames = 4 x 4
    # When the last row of the flip book isn't full.
    frame_count = 14
    frames_per_second = 12
    # How often the pattern repeats across the gun's texture.
    scale = 2

Lines starting with # are notes. A setting that isn't understood is reported and left out."""
from __future__ import annotations

import re
from typing import List, Optional, Tuple


class CamoSettingsFile:
    FOLDER_FILE_NAME = "camo.txt"
    ENDING = ".camo.txt"
    LARGEST_BYTES = 64 * 1024

    def __init__(self, text: str = "") -> None:
        self.name: Optional[str] = None
        self.crawl: Optional[Tuple[float, float]] = None
        self.grid: Optional[Tuple[int, int]] = None
        self.frame_count: Optional[int] = None
        self.frames_per_second: Optional[float] = None
        self.scale: Optional[float] = None
        self.problems: List[str] = []
        for line in text.splitlines():
            self._read_line(line.strip())

    @classmethod
    def from_bytes(cls, data: bytes) -> "CamoSettingsFile":
        if len(data) > cls.LARGEST_BYTES:
            settings = cls()
            settings.problems.append("the settings file is too big to be one")
            return settings
        return cls(data.decode("utf-8", errors="replace"))

    @classmethod
    def is_settings_name(cls, file_name: str) -> bool:
        lower = file_name.lower()
        return lower == cls.FOLDER_FILE_NAME or lower.endswith(cls.ENDING)

    def _read_line(self, line: str) -> None:
        if not line or line.startswith("#"):
            return
        key, separator, value = line.partition("=")
        key, value = key.strip().lower(), value.strip()
        try:
            if not separator:
                raise ValueError
            if key == "name":
                self.name = value[:96]
            elif key == "crawl":
                right, down = value.replace(",", " ").split()
                self.crawl = (float(right), float(down))
            elif key == "frames":
                across, down = re.fullmatch(r"(\d+)\s*[xX]\s*(\d+)", value).groups()
                self.grid = (int(across), int(down))
            elif key == "frame_count":
                self.frame_count = int(value)
            elif key == "frames_per_second":
                self.frames_per_second = float(value)
            elif key == "scale":
                self.scale = float(value)
            else:
                self.problems.append(f"setting '{key}' is not known")
        except (ValueError, AttributeError):
            self.problems.append(f"line '{line[:60]}' is not understood")
