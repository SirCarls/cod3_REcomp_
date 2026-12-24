"""What a picture of a material is for. The game's files name that only by a hash of a word such as "colorMap"."""
from __future__ import annotations

from typing import Dict, Tuple

from ...format_tables import FormatTables
from ..material import Material


class PictureRowName:
    """Tells what a picture of a material is for from the hash of its row's name."""
    # World at War, and most of Black Ops, use the first word; the rest of Black Ops the second. (A material can have
    # other pictures of the same kind, such as the weave of its cloth close up, so the kind alone doesn't do.)
    WORDS: Dict[str, Tuple[str, ...]] = {use: tuple(FormatTables.read("names")["materials"][use])
                                         for use in (Material.COLOUR, Material.NORMAL, Material.SPECULAR)}

    @staticmethod
    def hash_of(word: str) -> int:
        """The game's own hash."""
        number = 0
        for letter in word:
            number = (33 * number ^ (ord(letter) | 0x20)) & 0xFFFFFFFF
        return number

    @classmethod
    def uses(cls) -> Dict[int, str]:
        """hash -> what the picture is for"""
        return {cls.hash_of(word): use for use, words in cls.WORDS.items() for word in words}
