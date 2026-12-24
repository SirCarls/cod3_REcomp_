"""The packs that were tried with this tool, from tables/tested_packs.json."""
from __future__ import annotations

from typing import List, NamedTuple

from .format_tables import FormatTables


class TestedPack(NamedTuple):
    """One pack that was tried with this tool: where it is, and what came of it."""
    name: str
    by: str               # who made it
    page: str             # where it is told about
    download: str         # where its files are; may move
    file: str             # the copy that was tested
    bytes: int
    sha256: str
    tested_on: str
    result: str           # what came of it
    needs: str            # what the player should add beside it

    @classmethod
    def all(cls) -> List["TestedPack"]:
        return [cls(**row) for row in FormatTables.read("tested_packs")["packs"]]
