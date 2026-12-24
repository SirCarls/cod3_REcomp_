"""A place as the player handed it over. A shortcut or a link stands for what it points to, so the same game doesn't
go into the list twice."""
from __future__ import annotations

from pathlib import Path
from typing import Optional

from .windows_shortcut import WindowsShortcut


class DroppedPlace:
    MOST_SHORTCUTS = 4                        # a shortcut may point to another; a ring of them must end

    def __init__(self, path: Path) -> None:
        self.path = Path(path)

    def real(self) -> Optional[Path]:
        """The file or folder meant; None when there is nothing there (a broken link, a shortcut to a drive that
        isn't plugged in)."""
        place = self.path
        try:
            for _ in range(self.MOST_SHORTCUTS):
                if place.suffix.lower() != WindowsShortcut.ENDING or not place.is_file():
                    break
                place = next((Path(one) for one in WindowsShortcut(place).targets() if Path(one).exists()), None)
                if place is None:
                    return None
            if place.suffix.lower() == WindowsShortcut.ENDING or not place.exists():
                return None
            return place.resolve()
        except (OSError, RuntimeError, ValueError):   # RuntimeError: links that go round in a ring (older Python)
            return None
