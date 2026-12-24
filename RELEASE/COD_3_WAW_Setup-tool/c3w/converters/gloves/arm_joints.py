"""Finds the joints of a pair of first-person arms in a model's skeleton."""
from __future__ import annotations

import math
from typing import Dict, List, Optional

from ..errors import ConversionError
from ..models.rotation import Vector
from ..models.skeleton import Bone, Skeleton
from .arm_bone_name import ArmBoneName
from .arm_joint import ArmJoint


class NotArmsError(ConversionError):
    """A model of something else, rather than arms that can't be used."""


class ArmJoints:
    """Which bones of a skeleton are the joints Call of Duty 3's own arms have too.

    Games number a finger's bones in different ways: from the knuckle or from inside the palm, and with or without a
    bone at the finger's tip. So a finger's joints are counted along its bones, not read from the numbers."""

    FEWEST_FINGERS = 3                # of a hand; Call of Duty 3's multiplayer arms move three
    FEWEST_JOINTS_A_FINGER = 2

    def __init__(self, skeleton: Skeleton) -> None:
        self._skeleton = skeleton
        self._joint_of: Dict[int, int] = {}                  # bone -> the joint it is, or goes with
        self.places: List[Optional[Vector]] = [None] * ArmJoint.COUNT
        self._found: Dict[tuple, List[int]] = {}             # (side, part) -> its bones, parents first
        for number, bone in enumerate(skeleton.bones):
            name = ArmBoneName.read(bone.name)
            if name is not None:
                self._found.setdefault((name.side, name.part), []).append(number)
        for side in (ArmBoneName.LEFT, ArmBoneName.RIGHT):
            self._find_arm(side)

    def of_every_bone(self) -> List[Optional[int]]:
        """For each bone of the skeleton the joint that moves it: itself, or the nearest one above it. None for a bone
        that hangs on no arm."""
        joints: List[Optional[int]] = []
        for number, bone in enumerate(self._skeleton.bones):             # parents come first
            above = None if bone.parent == Bone.NO_PARENT else joints[bone.parent]
            joints.append(self._joint_of.get(number, above))
        return joints

    def _find_arm(self, side: str) -> None:
        for part in ArmJoint.OF_THE_ARM:
            bones = self._found.get((side, part))
            if not bones:
                raise NotArmsError(f"not a pair of arms: it has no {self._side_in_words(side)} {part}")
            self._is_joint(bones[0], ArmJoint.number(side, part))
        for collar_bone in self._found.get((side, ArmBoneName.CLAVICLE), [])[:1]:
            self._joint_of[collar_bone] = ArmJoint.number(side, ArmBoneName.SHOULDER)     # the arm's end, on no joint
        wrist = self._found[side, ArmBoneName.WRIST][0]
        fingers = 0
        for finger in ArmBoneName.FINGERS:
            joints = self._finger_joints(wrist, side, finger)
            for number, bone in enumerate(joints, 1):
                self._is_joint(bone, ArmJoint.number(side, finger, number))
            fingers += len(joints) >= self.FEWEST_JOINTS_A_FINGER
        if fingers < self.FEWEST_FINGERS:
            raise NotArmsError(f"not a pair of arms: its {self._side_in_words(side)} hand has {fingers} fingers "
                               "that bend")

    def _is_joint(self, bone: int, joint: int) -> None:
        self._joint_of[bone] = joint
        self.places[joint] = self._skeleton.bones[bone].position

    def _finger_joints(self, wrist: int, side: str, finger: str) -> List[int]:
        """The finger's joints from the hand outwards, at most three. What is left over is the finger's tip."""
        chain = [bone for bone in self._found.get((side, finger), []) if self._hangs_on(bone, wrist)]
        if finger != ArmBoneName.THUMB and len(chain) > 1 and self._is_in_the_palm(wrist, chain):
            chain = chain[1:]
        return chain[:ArmJoint.OF_A_FINGER]

    def _is_in_the_palm(self, wrist: int, chain: List[int]) -> bool:
        """A finger's first bone can be its palm bone, which starts at the wrist and ends at the knuckle. A knuckle is
        farther from the wrist than from the finger's next joint; the start of a palm bone is nearer."""
        return self._distance(wrist, chain[0]) < self._distance(chain[0], chain[1])

    def _distance(self, one: int, other: int) -> float:
        return math.dist(self._skeleton.bones[one].position, self._skeleton.bones[other].position)

    def _hangs_on(self, bone: int, above: int) -> bool:
        while bone not in (Bone.NO_PARENT, above):
            bone = self._skeleton.bones[bone].parent
        return bone == above

    @staticmethod
    def _side_in_words(side: str) -> str:
        return "left" if side == ArmBoneName.LEFT else "right"
