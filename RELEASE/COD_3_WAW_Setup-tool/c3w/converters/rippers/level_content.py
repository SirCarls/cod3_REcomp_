"""What one level file of a game holds, by name."""
from __future__ import annotations

from typing import Dict, Iterable, List, NamedTuple


class LevelContent(NamedTuple):
    """What one level file of a game holds, by name."""
    level: str                          # the level file's name without its ending
    names: Dict[str, List[str]]         # by kind, in the ripper's words: "image", "material", "xmodel"...

    @classmethod
    def from_lines(cls, level: str, lines: Iterable[str]) -> "LevelContent":
        """From lines "kind,name". A line "kind,,name" is something the level only uses from another one: left out."""
        names: Dict[str, List[str]] = {}
        for line in lines:
            kind, comma, name = line.partition(",")
            name = name.strip()
            if comma and name and not name.startswith(","):
                names.setdefault(kind.strip().lower(), []).append(name)
        return cls(level, names)

    def of(self, kind: str) -> List[str]:
        return self.names.get(kind, [])
