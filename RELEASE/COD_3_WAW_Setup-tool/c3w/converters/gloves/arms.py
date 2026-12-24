"""A pair of first-person arms the way our arms file keeps it: joints that Call of Duty 3's own arms have too, and
surfaces that those joints move."""
from __future__ import annotations

from typing import List, Optional, Tuple

from ..models.material import Material
from ..models.mesh import Vertex
from ..models.rotation import Vector


class ArmsSurface:
    """The part of the arms that is drawn in one go."""

    def __init__(self, material: Material, corners: List[Vertex], triangles: List[Tuple[int, int, int]]) -> None:
        self.material = material
        self.corners = corners            # tied to joints (see ArmJoint for their numbers), not to a model's bones
        self.triangles = triangles        # each counter-clockwise when it is seen from its front


class Arms:
    """A pair of first-person arms the way our arms file keeps it: joints, and the surfaces they move."""

    def __init__(self, name: str, joints: List[Optional[Vector]], surfaces: List[ArmsSurface]) -> None:
        self.name = name
        self.joints = joints              # where each joint is at rest, by its number; None for one it doesn't have
        self.surfaces = surfaces

    @property
    def corner_count(self) -> int:
        return sum(len(surface.corners) for surface in self.surfaces)

    @property
    def triangle_count(self) -> int:
        return sum(len(surface.triangles) for surface in self.surfaces)
