"""A 3D model read from any Call of Duty, in memory. Every model reader makes one of these, and every converter that
needs a model (the gloves now, others later) starts from one, so neither has to know about the other."""
from __future__ import annotations

import math
from typing import List

from ..errors import ConversionError
from ..safety_limits import SafetyLimits
from .material import Material
from .mesh import Mesh
from .skeleton import Skeleton


class Model:
    """A 3D model of any Call of Duty in memory: what every reader makes and every converter starts from."""

    def __init__(self, name: str, skeleton: Skeleton, meshes: List[Mesh], materials: List[Material]) -> None:
        self.name = name
        self.skeleton = skeleton
        self.meshes = meshes
        self.materials = materials
        self._check()

    @property
    def vertex_count(self) -> int:
        return sum(len(mesh.vertices) for mesh in self.meshes)

    @property
    def triangle_count(self) -> int:
        return sum(len(mesh.triangles) for mesh in self.meshes)

    def describe(self) -> str:
        return (f"{len(self.skeleton)} bones, {len(self.meshes)} surfaces, {self.vertex_count} corners, "
                f"{self.triangle_count} triangles, {len(self.materials)} materials")

    def _check(self) -> None:
        """Model files come from outside: nothing that uses a Model has to ask again whether its numbers fit."""
        if self.vertex_count > SafetyLimits.MOST_MODEL_CORNERS:
            raise ConversionError(f"{self.vertex_count} corners")
        for mesh in self.meshes:
            if not 0 <= mesh.material < len(self.materials):
                raise ConversionError("a surface with a material that isn't there")
            corner_count = len(mesh.vertices)
            if any(not 0 <= corner < corner_count for triangle in mesh.triangles for corner in triangle):
                raise ConversionError("a triangle with a corner that isn't there")
            for vertex in mesh.vertices:
                if not all(map(math.isfinite, vertex.position + vertex.normal + vertex.uv)):
                    raise ConversionError("a corner that is nowhere")
                for bone, share in vertex.weights:
                    if not 0 <= bone < len(self.skeleton) or not math.isfinite(share) or share < 0:
                        raise ConversionError("a corner tied to a bone that isn't there")
