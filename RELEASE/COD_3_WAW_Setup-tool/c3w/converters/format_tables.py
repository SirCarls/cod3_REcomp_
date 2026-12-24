"""The lists in tables/: what differs between the games, their editions and their packs, apart from the code that uses
it. A new edition with a known layout needs a line there and no new code."""
from __future__ import annotations

import json
from functools import lru_cache
from pathlib import Path


class FormatTables:
    """Reads the lists in tables/: what differs between the games, their editions and their packs."""
    FOLDER = Path(__file__).resolve().parent / "tables"

    @classmethod
    @lru_cache(maxsize=None)
    def read(cls, name: str) -> dict:
        """The list `tables/<name>.json`. It is read once; nobody changes what this gives."""
        return json.loads((cls.FOLDER / f"{name}.json").read_text(encoding="utf-8"))
