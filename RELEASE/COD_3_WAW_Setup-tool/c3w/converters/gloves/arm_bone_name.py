"""Reads what an arm bone is from its name.

Two ways of naming are in use. Call of Duty 2 and every later game say "j_index_le_1": the part, the side ("le" or
"ri") and a number. Call of Duty and United Offensive kept 3ds Max's names, "bip01 l finger11": the side, then the
part; its fingers are 0 (the thumb) to 4, and the digit after that counts the finger's joints."""
from __future__ import annotations

import re
from typing import Optional

from ..format_tables import FormatTables


class ArmBoneName:
    """Reads what an arm bone is from its name: the part, the side and its number."""
    LEFT, RIGHT = "le", "ri"
    CLAVICLE, SHOULDER, ELBOW, WRIST = "clavicle", "shoulder", "elbow", "wrist"
    THUMB = "thumb"
    FINGERS = (THUMB, "index", "mid", "ring", "pinky")

    # word -> what it means; the lists are in tables/names.json.
    _LATER_GAMES_PARTS, _FIRST_GAMES_PARTS, _SIDES = (
        {word: meaning for meaning, words in FormatTables.read("names")["arms"][one].items() for word in words}
        for one in ("later_games", "first_games", "sides"))
    _LATER_GAMES = re.compile(rf"j_({'|'.join(_LATER_GAMES_PARTS)})_({'|'.join(_SIDES)})(?:_(\d))?")
    _FIRST_GAMES = re.compile(rf"bip01 ({'|'.join(_SIDES)}) ({'|'.join(_FIRST_GAMES_PARTS)}|finger([0-4])(\d?))")

    def __init__(self, side: str, part: str) -> None:
        self.side = side
        self.part = part

    @classmethod
    def read(cls, name: str) -> Optional["ArmBoneName"]:
        """None for a bone that is no joint of an arm: a camera, a sleeve's fold, a bone in the palm."""
        name = name.strip().lower()
        match = cls._LATER_GAMES.fullmatch(name)
        if match:
            part, side, number = match.groups()
            part = cls._LATER_GAMES_PARTS[part]
            if (number is not None) != (part in cls.FINGERS):
                return None
            return cls(cls._SIDES[side], part)
        match = cls._FIRST_GAMES.fullmatch(name.replace("_", " "))
        if match:
            side, part, finger, _joint = match.groups()
            part = cls.FINGERS[int(finger)] if finger else cls._FIRST_GAMES_PARTS[part]
            return cls(cls._SIDES[side], part)
        return None
