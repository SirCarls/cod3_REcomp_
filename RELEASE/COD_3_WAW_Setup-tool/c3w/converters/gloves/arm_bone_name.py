"""Reads what an arm bone is from its name.

Two ways of naming are in use. Call of Duty 2 and every later game say "j_index_le_1": the part, the side ("le" or
"ri") and a number. Call of Duty and United Offensive kept 3ds Max's names, "bip01 l finger11": the side, then the
part; its fingers are 0 (the thumb) to 4, and the digit after that counts the finger's joints."""
from __future__ import annotations

import re
from typing import Optional


class ArmBoneName:
    LEFT, RIGHT = "le", "ri"
    CLAVICLE, SHOULDER, ELBOW, WRIST = "clavicle", "shoulder", "elbow", "wrist"
    THUMB = "thumb"
    FINGERS = (THUMB, "index", "mid", "ring", "pinky")

    _LATER_GAMES = re.compile(r"j_(clavicle|shoulder|elbow|wrist|thumb|index|mid|middle|ring|pinky)_(le|ri)(?:_(\d))?")
    _FIRST_GAMES = re.compile(r"bip01 ([lr]) (clavicle|upperarm|forearm|hand|finger([0-4])(\d?))")
    _FIRST_GAMES_PARTS = {"clavicle": CLAVICLE, "upperarm": SHOULDER, "forearm": ELBOW, "hand": WRIST}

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
            part = "mid" if part == "middle" else part
            if (number is not None) != (part in cls.FINGERS):
                return None
            return cls(side, part)
        match = cls._FIRST_GAMES.fullmatch(name.replace("_", " "))
        if match:
            side, part, finger, _joint = match.groups()
            part = cls.FINGERS[int(finger)] if finger else cls._FIRST_GAMES_PARTS[part]
            return cls(cls.LEFT if side == "l" else cls.RIGHT, part)
        return None
