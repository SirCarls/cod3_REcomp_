"""What a picture of a material is for. The game's files name that only by a hash of a word such as "colorMap"."""
from __future__ import annotations

from typing import Dict, Tuple

from ..material import Material


class PictureRowName:
    # World at War, and most of Black Ops, use the first word; the rest of Black Ops the second. (A material can have
    # other pictures of the same kind, such as the weave of its cloth close up, so the kind alone doesn't do.)
    WORDS: Dict[str, Tuple[str, str]] = {
        Material.COLOUR: ("colorMap", "Diffuse_MapSampler"),
        Material.NORMAL: ("normalMap", "Normal_Map"),
        Material.SPECULAR: ("specularMap", "Specular_Map"),
    }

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
