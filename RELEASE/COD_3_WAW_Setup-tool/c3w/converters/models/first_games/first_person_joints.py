"""Puts the joints of a first-person model where they belong.

The arms and guns of the first games come without joint places: in their bones files every joint is at 0, 0, 0 inside
its parent. The game takes the places from the animation it plays. Two things in the player's own files say where they
are:

1. The first-person animations give the place of a joint inside its parent (UsualPlaces).
2. The corners that two joints move together give the exact distance between those two (SharedCorners).

The second is exact for the model at hand and is used wherever it can be: it holds a hand and its fingers together.
The first joins what shares no corners: a hand to its forearm."""
from __future__ import annotations

from typing import Dict, List

from ...errors import ConversionError
from ..rotation import Vector
from ..skeleton import Bone, Skeleton
from .shared_corners import SharedCorners
from .surfaces_file import Surface
from .usual_places import UsualPlaces


class FirstPersonJoints:
    """Puts the joints of a first-person model where they belong, with the help of an animation."""

    def __init__(self, usual_places: UsualPlaces) -> None:
        self._usual_places = usual_places

    def put_in_place(self, bones: Skeleton, surfaces: List[Surface]) -> Skeleton:
        """bones: as the bones file has them. Returns the skeleton in the model's own space."""
        if len(bones) > 1 and not any(self._usual_places.of(bone.name) for bone in bones.bones):
            raise ConversionError("where its joints are is only in the game's first-person animations (xanim), and "
                                  "none of them has these joints; pick the whole game folder")
        turned = bones.taken_as_local().bones         # turns in the model are right already; places are not
        shared = SharedCorners(surfaces)
        places: Dict[int, Vector] = {}
        for number, bone in enumerate(bones.bones):
            if number not in places:
                places[number] = self._from_parent(bone, turned, places)
                self._follow_shared_corners(number, shared, turned, places)
        return Skeleton([Bone(bone.name, bone.parent, places[number], bone.rotation)
                         for number, bone in enumerate(turned)])

    def _from_parent(self, bone: Bone, turned: List[Bone], places: Dict[int, Vector]) -> Vector:
        """A joint no animation knows stays where its parent is, as in the game."""
        inside = self._usual_places.of(bone.name) or (0.0, 0.0, 0.0)
        if bone.parent == Bone.NO_PARENT:
            return inside
        return self._sum(places[bone.parent], turned[bone.parent].rotation.turn(inside))

    def _follow_shared_corners(self, start: int, shared: SharedCorners, turned: List[Bone],
                               places: Dict[int, Vector]) -> None:
        """Places every joint that shares a corner with `start`, then those that share one with them, and so on."""
        waiting = [start]
        while waiting:
            joint = waiting.pop(0)
            for other, (seen_here, seen_there) in sorted(shared.with_joint(joint).items()):
                if other not in places:
                    corner = self._sum(places[joint], turned[joint].rotation.turn(seen_here))
                    from_other = turned[other].rotation.turn(seen_there)
                    places[other] = tuple(a - b for a, b in zip(corner, from_other))
                    waiting.append(other)

    @staticmethod
    def _sum(a: Vector, b: Vector) -> Vector:
        return a[0] + b[0], a[1] + b[1], a[2] + b[2]
