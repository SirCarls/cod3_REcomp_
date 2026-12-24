"""Words for the player that depend on how many there are, or how much."""
from __future__ import annotations

from typing import Sequence


class Wording:
    """Words for the player that depend on how many there are, or how much."""

    @staticmethod
    def count(number: int, one: str, many: str) -> str:
        """ "1 camo", "2 camos", "0 camos" """
        return f"{number:,} {one if number == 1 else many}"

    @staticmethod
    def size(size: int) -> str:
        """ "640 KB", "12 MB", "5.3 GB" (a GB is 1000 MB, as on a drive's box) """
        if size >= 1_000_000_000:
            return f"{size / 1_000_000_000:.1f} GB"
        return f"{round(size / 1_000_000)} MB" if size >= 1_000_000 else f"{max(1, round(size / 1000))} KB"

    @staticmethod
    def listed(names: Sequence[str]) -> str:
        """ "a", "a and b", "a, b and c" """
        *most, last = names
        return f"{', '.join(most)} and {last}" if most else last
