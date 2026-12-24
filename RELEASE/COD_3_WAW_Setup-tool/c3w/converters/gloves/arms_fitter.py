"""Makes any game's first-person arms into arms Call of Duty 3 can wear: only the joints it can move, only what the
game draws them with, within the limits of its arms file.

The game moves each joint of the arms file with a bone of its own arms. A bone of the model that is no such joint (a
sleeve's fold, a palm bone, a finger's tip) could only ever follow the nearest joint above it, so its corners are tied
to that one here. On screen that is the same, and every game's arms end up with the same few joints."""
from __future__ import annotations

import math
from typing import Dict, List, Optional

from ..errors import ConversionError
from ..models.mesh import Mesh, Vertex
from ..models.model import Model
from ..models.rotation import Vector
from .arm_bone_name import ArmBoneName
from .arm_joint import ArmJoint
from .arm_joints import ArmJoints, NotArmsError
from .arms import Arms, ArmsSurface
from .arms_limits import ArmsLimits


class ArmsFitter:
    """Makes any game's first-person arms into arms that Call of Duty 3 can wear."""
    # More of the model than this on no arm means it is a whole body, not first-person arms.
    MOST_OUTSIDE_THE_ARMS = 0.25
    # Games have stand-ins without a shape ("viewmodel_hands_no_model"), for when nothing should be seen.
    FEWEST_TRIANGLES = ArmJoint.COUNT
    SHOULDERS = tuple(ArmJoint.number(side, ArmBoneName.SHOULDER) for side in (ArmBoneName.LEFT, ArmBoneName.RIGHT))

    def fit(self, model: Model) -> Arms:
        joints = ArmJoints(model.skeleton)
        joint_of_bone = joints.of_every_bone()
        self._check_the_game_takes_them(model, joints.places)
        meshes = [mesh for mesh in model.meshes if mesh.triangles]
        self._check_it_is_only_arms(meshes, joint_of_bone)
        turn_around = self._are_wound_the_other_way(meshes)
        surfaces: List[ArmsSurface] = []
        for mesh in meshes:
            corners = [self._corner(corner, joint_of_bone, joints.places) for corner in mesh.vertices]
            triangles = [(a, c, b) for a, b, c in mesh.triangles] if turn_around else list(mesh.triangles)
            self._add(surfaces, ArmsSurface(model.materials[mesh.material], corners, triangles))
        if len(surfaces) > ArmsLimits.MOST_SURFACES:
            raise ConversionError(f"{len(surfaces)} surfaces; the game takes {ArmsLimits.MOST_SURFACES}")
        return Arms(model.name, joints.places, surfaces)

    def _check_it_is_only_arms(self, meshes: List[Mesh], joint_of_bone: List[Optional[int]]) -> None:
        if sum(len(mesh.triangles) for mesh in meshes) < self.FEWEST_TRIANGLES:
            raise NotArmsError("nothing to see: a stand-in for arms")
        corners = sum(len(mesh.vertices) for mesh in meshes)
        outside = sum(share for mesh in meshes for corner in mesh.vertices
                      for bone, share in corner.weights if joint_of_bone[bone] is None)
        if outside > self.MOST_OUTSIDE_THE_ARMS * corners:
            raise NotArmsError(f"a whole body, not first-person arms ({round(100 * outside / corners)}% of it is "
                               "not on an arm)")

    @staticmethod
    def _check_the_game_takes_them(model: Model, places: List[Optional[Vector]]) -> None:
        """The game refuses a whole file for one corner out of bounds, and the player would never hear why."""
        if (not all(ArmsLimits.within(place, ArmsLimits.LARGEST_PLACE) for place in places if place)
                or not all(ArmsLimits.take(corner) for mesh in model.meshes if mesh.triangles for corner in mesh.vertices)):
            raise ConversionError("a joint or corner with numbers far out of bounds, for which the game would refuse "
                                  "these arms")

    def _corner(self, corner: Vertex, joint_of_bone: List[Optional[int]], places: List[Optional[Vector]]) -> Vertex:
        """The corner tied to joints. What hangs on no arm, such as a shoulder's strap, goes with the nearer arm."""
        nearer = min(self.SHOULDERS, key=lambda shoulder: math.dist(corner.position, places[shoulder]))
        shares = Vertex.shares((nearer if joint_of_bone[bone] is None else joint_of_bone[bone], share)
                               for bone, share in corner.weights)
        if len(shares) > ArmsLimits.MOST_JOINTS_A_CORNER:
            shares = Vertex.shares(shares[:ArmsLimits.MOST_JOINTS_A_CORNER])           # the largest come first
        return Vertex(corner.position, corner.normal, corner.uv, shares)

    @staticmethod
    def _are_wound_the_other_way(meshes: List[Mesh]) -> bool:
        """Whether the triangles' corners run clockwise when a triangle is seen from its front. Games and exporters
        differ in that. The front is the side the corners' normals point to."""
        along = 0.0
        for mesh in meshes:
            for triangle in mesh.triangles:
                a, b, c = (mesh.vertices[number] for number in triangle)
                one, other = ([p - q for p, q in zip(corner.position, a.position)] for corner in (b, c))
                face = (one[1] * other[2] - one[2] * other[1], one[2] * other[0] - one[0] * other[2],
                        one[0] * other[1] - one[1] * other[0])
                along += sum(face[k] * (a.normal[k] + b.normal[k] + c.normal[k]) for k in range(3))
        return along < 0.0

    @classmethod
    def _add(cls, surfaces: List[ArmsSurface], new: ArmsSurface) -> None:
        """Adds a surface, joined to an earlier one that looks the same if there is one with room."""
        if len(new.corners) > ArmsLimits.MOST_CORNERS_A_SURFACE:
            raise ConversionError(f"a surface with more than {ArmsLimits.MOST_CORNERS_A_SURFACE} corners")
        for surface in surfaces:
            first = len(surface.corners)
            if (cls._looks(surface) == cls._looks(new)
                    and first + len(new.corners) <= ArmsLimits.MOST_CORNERS_A_SURFACE):
                surface.corners.extend(new.corners)
                surface.triangles.extend((a + first, b + first, c + first) for a, b, c in new.triangles)
                return
        surfaces.append(new)

    @staticmethod
    def _looks(surface: ArmsSurface) -> tuple:
        """All that the game draws of a material. One that names no picture is told apart by its name."""
        material = surface.material
        pictures = {use: name for use, name in material.pictures.items() if name}
        return material.look, material.both_sides, tuple(sorted(pictures.items())) or material.name
