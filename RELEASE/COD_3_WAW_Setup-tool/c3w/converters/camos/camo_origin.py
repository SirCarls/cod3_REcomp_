"""Where a camo came from: what tells it apart from every other camo, and the name the player sees for it."""
from __future__ import annotations

import re

from ..asset_library import AssetLibrary
from ..sources.source_file import SourceFile


class CamoOrigin:
    """Where a camo came from: what tells it apart from every other one, and the name the player sees."""
    # Parts of a game's own paths that say nothing about a camo: "main/iw_07.iwd/images/weapon_camo_gold.iwi".
    SAYS_NOTHING = re.compile(r"main|raw|images|.*\.(iwd|pk3)", re.IGNORECASE)
    ARCHIVE_ENDING = re.compile(r"\.(zip|rar|7z)$", re.IGNORECASE)

    def __init__(self, file: SourceFile, own_name: str = "") -> None:
        """own_name: the camo's name when its folder holds others too; "" for the only camo of its folder."""
        # Two packs can both hold "gold.png", so the pack's own name is part of what tells their camos apart. The same
        # files of the same pack get the same identity every time: importing them again replaces them.
        self.identity = file.known_identity or self._joined("/", file.pack, file.folder, own_name)
        self.shown = file.known_name or self._shown(file, own_name)

    @classmethod
    def can_name_a_camo(cls, folder: str) -> bool:
        """False for the top of the pack, and for a folder that every game has."""
        return bool(folder) and not cls.SAYS_NOTHING.fullmatch(folder.rsplit("/", 1)[-1])

    @staticmethod
    def _joined(between: str, *parts: str) -> str:
        return between.join(part for part in parts if part)

    @classmethod
    def _shown(cls, file: SourceFile, own_name: str) -> str:
        """The path's parts that mean something, joined by " / "; of a long one the end, where the camo's name is."""
        parts = [cls.ARCHIVE_ENDING.sub("", part) for part in re.split(r"[\\/]+", file.folder)
                 if part not in ("", ".") and not cls.SAYS_NOTHING.fullmatch(part)]
        text = cls._joined(" / ", file.pack_title or file.pack, *parts, own_name)
        text = "".join(character for character in text if character.isprintable())
        longest = AssetLibrary.LONGEST_NAME
        return "..." + text[3 - longest:] if len(text) > longest else (text or "camo")
