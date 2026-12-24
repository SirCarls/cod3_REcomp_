"""The bones of a model at rest."""
from __future__ import annotations

import math
from typing import List, Optional, Tuple

from ..errors import ConversionError
from ..safety_limits import SafetyLimits
from .rotation import Rotation, Vector


class Bone:
    """One joint: where it is and how it is turned at rest, in the model's own space."""

    NO_PARENT = -1

    def __init__(self, name: str, parent: int, position: Vector, rotation: Rotation) -> None:
        self.name = name
        self.parent = parent          # the number of the bone it hangs on, or NO_PARENT
        self.position = position
        self.rotation = rotation


class Skeleton:
    """Bones in an order where every parent comes before the bones that hang on it."""

    def __init__(self, bones: List[Bone]) -> None:
        self.bones = bones
        if len(bones) > SafetyLimits.MOST_BONES:
            raise ConversionError(f"{len(bones)} bones")
        for number, bone in enumerate(bones):
            if not Bone.NO_PARENT <= bone.parent < number:
                raise ConversionError(f"bone {bone.name} hangs on a bone that isn't before it")
            if not all(math.isfinite(value) for value in bone.position):
                raise ConversionError(f"bone {bone.name} is nowhere")

    @classmethod
    def sorted_by_parent(cls, bones: List[Bone]) -> Tuple["Skeleton", List[int]]:
        """The skeleton of bones in any order, and each bone's new number. Files that already have parents first
        keep their order."""
        new_numbers: List[Optional[int]] = [None] * len(bones)
        in_order: List[Bone] = []
        waiting = list(range(len(bones)))
        while waiting:
            still_waiting = []
            for number in waiting:
                parent = bones[number].parent
                if parent != Bone.NO_PARENT and not 0 <= parent < len(bones):
                    raise ConversionError(f"bone {bones[number].name} hangs on a bone that isn't there")
                if parent != Bone.NO_PARENT and new_numbers[parent] is None:
                    still_waiting.append(number)
                    continue
                new_numbers[number] = len(in_order)
                new_parent = Bone.NO_PARENT if parent == Bone.NO_PARENT else new_numbers[parent]
                old = bones[number]
                in_order.append(Bone(old.name, new_parent, old.position, old.rotation))
            if len(still_waiting) == len(waiting):
                raise ConversionError("bones that hang on each other in a ring")
            waiting = still_waiting
        return cls(in_order), new_numbers

    def taken_as_local(self) -> "Skeleton":
        """This skeleton's places and turns read as those inside each bone's parent, worked out for the model. (Some
        files only say where a bone is in its parent.)"""
        bones: List[Bone] = []
        for bone in self.bones:
            if bone.parent != Bone.NO_PARENT:
                above = bones[bone.parent]
                offset = above.rotation.turn(bone.position)
                bone = Bone(bone.name, bone.parent, tuple(a + b for a, b in zip(above.position, offset)),
                            above.rotation.combined_with(bone.rotation))
            bones.append(bone)
        return Skeleton(bones)

    def number_of(self, name: str) -> Optional[int]:
        """The number of the first bone of this name, whatever its capitals."""
        wanted = name.lower()
        return next((number for number, bone in enumerate(self.bones) if bone.name.lower() == wanted), None)

    def __len__(self) -> int:
        return len(self.bones)
