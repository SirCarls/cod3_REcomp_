"""One weapon finish of Counter-Strike, as the game's list of items has it."""
from __future__ import annotations

import math
from typing import Dict, List, Optional

from ...errors import ConversionError
from ...format_tables import FormatTables
from ...pictures.colour_block import Colour
from .key_values import KeyValues


class FinishStyle:
    """How the finishes of one of the game's styles are put on a gun."""
    ONE_COLOUR, MASK, PICTURE = "colour", "mask", "picture"

    def __init__(self, row: dict) -> None:
        self.uses: str = row.get("uses", "")
        self.metal: float = row.get("metal", 0.0)
        self.blur: float = row.get("blur", 0.0)
        self.folder: str = row.get("folder", "")
        self.left_out: str = row.get("left_out", "")


class PaintKit:
    """One row of the list, "paint kit" to the game. What it doesn't say the row called "default" does."""
    _TABLE = FormatTables.read("valve_finishes")
    STYLES = {number: FinishStyle(row) for number, row in _TABLE["styles"].items()}
    NOT_A_FINISH = frozenset(_TABLE["not_a_finish"])
    OF_GLOVES = tuple(_TABLE["gloves"])

    def __init__(self, row: KeyValues.Values, usual: KeyValues.Values) -> None:
        self._row, self._usual = row, usual
        self.name = self.text("name")

    @classmethod
    def all_in(cls, items: KeyValues.Values) -> List["PaintKit"]:
        """The finishes in the game's list of items, without the rows that only hold what is usual."""
        kits = items.get("items_game")
        kits = kits.get("paint_kits") if isinstance(kits, dict) else None
        rows = [row for row in kits.values() if isinstance(row, dict)] if isinstance(kits, dict) else []
        usual = next((row for row in rows if row.get("name") == "default"), {})
        return [kit for kit in (cls(row, usual) for row in rows) if kit.name and kit.name not in cls.NOT_A_FINISH]

    def text(self, name: str) -> str:
        value = self._row.get(name, self._usual.get(name, ""))
        return value if isinstance(value, str) else ""

    def number(self, name: str) -> Optional[float]:
        try:
            value = float(self.text(name))
        except ValueError:
            return None
        return value if math.isfinite(value) else None

    def colour(self, name: str) -> Optional[Colour]:
        """Written "74 79 54"."""
        try:
            channels = tuple(min(255, max(0, int(channel))) for channel in self.text(name).split()[:3])
        except ValueError:
            return None
        return channels if len(channels) == 3 else None

    @property
    def style(self) -> FinishStyle:
        style = self.STYLES.get(self.text("style"))
        if style is None:
            raise ConversionError("of a style this tool doesn't know")
        return style

    @property
    def title_key(self) -> str:
        """What its name is called in the game's list of texts."""
        return self.text("description_tag").lstrip("#").lower()

    @classmethod
    def names_gloves(cls, path: str) -> bool:
        return any(word in path.lower() for word in cls.OF_GLOVES)
