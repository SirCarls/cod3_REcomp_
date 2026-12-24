"""Whether a model has the bones of a pair of arms, by their names alone: that is known long before its shape is."""
from __future__ import annotations

from typing import Dict, Iterable, Set

from ..gloves.arm_bone_name import ArmBoneName
from ..gloves.arm_joints import ArmJoints


class ArmBones:
    """Tells by the names of a model's bones alone whether it has a pair of arms."""
    ARM = {ArmBoneName.SHOULDER, ArmBoneName.ELBOW, ArmBoneName.WRIST}

    @classmethod
    def are_among(cls, bone_names: Iterable[str]) -> bool:
        """True for two arms with hands that have fingers. A soldier's whole body has them as well: that shows only
        in its shape (see ArmsFitter)."""
        parts: Dict[str, Set[str]] = {ArmBoneName.LEFT: set(), ArmBoneName.RIGHT: set()}
        for name in map(ArmBoneName.read, bone_names):
            if name is not None:
                parts[name.side].add(name.part)
        return all(cls.ARM <= found and len(found.intersection(ArmBoneName.FINGERS)) >= ArmJoints.FEWEST_FINGERS
                   for found in parts.values())
