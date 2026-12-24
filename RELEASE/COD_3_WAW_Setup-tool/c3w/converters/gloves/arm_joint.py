"""The joints of a pair of arms that an arms file knows, and their numbers in it."""
from __future__ import annotations

from .arm_bone_name import ArmBoneName


class ArmJoint:
    """18 on each side, the left arm's first: the shoulder, the elbow, the wrist, then three of each finger from the
    hand outwards, the thumb's before the others'. Call of Duty 3's own arms have a bone for (most of) them; the game
    keeps the same numbers in recomp/src/game/gloves/arm_joint.h."""

    OF_THE_ARM = (ArmBoneName.SHOULDER, ArmBoneName.ELBOW, ArmBoneName.WRIST)
    OF_A_FINGER = 3
    A_SIDE = len(OF_THE_ARM) + OF_A_FINGER * len(ArmBoneName.FINGERS)
    COUNT = 2 * A_SIDE

    @classmethod
    def number(cls, side: str, part: str, joint: int = 1) -> int:
        """joint: which one of a finger, 1 (the knuckle; the thumb's one near the wrist) to 3."""
        first = 0 if side == ArmBoneName.LEFT else cls.A_SIDE
        if part in cls.OF_THE_ARM:
            return first + cls.OF_THE_ARM.index(part)
        return first + len(cls.OF_THE_ARM) + cls.OF_A_FINGER * ArmBoneName.FINGERS.index(part) + joint - 1
