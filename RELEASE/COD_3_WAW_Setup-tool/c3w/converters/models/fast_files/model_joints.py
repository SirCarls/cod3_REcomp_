"""The joints of one model in a zone: six lists."""
from __future__ import annotations

import math
from typing import Dict, List, NamedTuple

from ...byte_stream import ByteStream
from ...errors import ConversionError
from ..rotation import Rotation
from ..skeleton import Bone, Skeleton
from .model_walk import ModelWalk
from .shared_part import SharedPart
from .zone import Zone


class JointList(NamedTuple):
    """One of the six lists that a model's joints are written in."""
    what: str
    bytes_each: int
    multiple_of: int                  # the round address it starts on
    of_hanging: bool                  # only for the joints that hang on another one


class ModelJoints:
    """Reads the joints of one model in a zone."""
    NAMES = JointList("joints' names", 2, 2, False)
    PARENTS = JointList("joints' parents", 1, 1, True)
    TURNS = JointList("joints' turns", 8, 2, True)
    PLACES = JointList("joints' places", 0, 4, True)          # their size depends on the game
    KINDS = JointList("joints' kinds", 1, 1, False)
    AT_REST = JointList("joints at rest", 32, 4, False)
    IN_ORDER = (NAMES, PARENTS, TURNS, PLACES, KINDS, AT_REST)
    # A joint at rest: its turn (a quaternion), its place, and twice the length that keeps the turn's square at 1.
    ONE_AT_REST, TWICE = "8f", 2.0

    def __init__(self, zone: Zone, walk: ModelWalk, head) -> None:
        self._zone = zone
        self.count = head.joints
        self._roots = head.roots
        self._lists: Dict[JointList, SharedPart] = {}
        for one, pointer in zip(self.IN_ORDER, head.joint_parts):
            joints = self.count - self._roots if one.of_hanging else self.count
            if joints:
                size = joints * (one.bytes_each or zone.format.joint_place_bytes)
                self._lists[one] = walk.list(one.what, pointer, size, one.multiple_of)

    @property
    def parts(self) -> List[SharedPart]:
        return list(self._lists.values())

    def names(self) -> List[str]:
        return [self._name(number) for number in self._open(self.NAMES).take(f"{self.count}H")]

    def skeleton(self, allow_zero_origin: bool = False) -> Skeleton:
        names = self.names()
        parents = [Bone.NO_PARENT] * self._roots
        if self.count > self._roots:
            steps_back = self._open(self.PARENTS).take(f"{self.count - self._roots}B")
            parents += [number - back for number, back in enumerate(steps_back, self._roots)]
        at_rest = self._open(self.AT_REST)
        bones = []
        self.zeroed_joints: List[int] = []
        for index, (name, parent) in enumerate(zip(names, parents)):
            *turn, x, y, z, twice = at_rest.take(self.ONE_AT_REST)
            if not math.isclose(twice, self.TWICE, abs_tol=0.1):
                raise ConversionError(f"joint {name} is not turned like a joint")
            if not math.isclose(sum(part * part for part in turn), 1.0, abs_tol=0.02):
                if allow_zero_origin and not any(turn) and (x, y, z) == (0.0, 0.0, 0.0):
                    # Unused tag joints in some tool-exported zones store a zero quaternion and origin with twice=2.0.
                    turn = [0.0, 0.0, 0.0, 1.0]
                    self.zeroed_joints.append(index)
                else:
                    raise ConversionError(f"joint {name} is not turned like a joint")
            bones.append(Bone(name, parent, (x, y, z), Rotation(*turn)))
        return Skeleton(bones)

    def _open(self, one: JointList) -> ByteStream:
        return self._zone.stream(self._lists[one].known())

    def _name(self, number: int) -> str:
        names = self._zone.joint_names
        if number >= len(names) or not names[number]:
            raise ConversionError("a joint without a name")
        return names[number]
