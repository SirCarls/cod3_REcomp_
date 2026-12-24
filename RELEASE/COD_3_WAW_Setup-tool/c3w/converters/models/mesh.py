"""The surface of a model: corners joined into triangles, moved by the bones each corner is tied to."""
from __future__ import annotations

from typing import Dict, Iterable, List, Tuple

from .rotation import Vector


class Vertex:
    """One corner. Its place and normal are those at rest, in the model's own space."""

    __slots__ = ("position", "normal", "uv", "weights")

    def __init__(self, position: Vector, normal: Vector, uv: Tuple[float, float],
                 weights: List[Tuple[int, float]]) -> None:
        self.position = position
        self.normal = normal
        self.uv = uv                  # on the material's pictures: 0, 0 is the top left corner
        self.weights = weights        # (bone number, share), the largest share first; the shares add up to 1

    @staticmethod
    def shares(weights: Iterable[Tuple[int, float]]) -> List[Tuple[int, float]]:
        """A file's weights made tidy: each bone once, none of 0, the largest first, adding up to 1. A corner no bone
        moves is tied to the first bone."""
        by_bone: Dict[int, float] = {}
        for bone, share in weights:
            if share > 0:
                by_bone[bone] = by_bone.get(bone, 0.0) + share
        whole = sum(by_bone.values())
        if not 0 < whole < float("inf"):
            return [(0, 1.0)]
        return sorted(((bone, share / whole) for bone, share in by_bone.items()), key=lambda pair: (-pair[1], pair[0]))


class Mesh:
    """The triangles of a model that share one material."""

    def __init__(self, vertices: List[Vertex], triangles: List[Tuple[int, int, int]], material: int) -> None:
        self.vertices = vertices
        self.triangles = triangles    # numbers of the mesh's own vertices
        self.material = material      # the number of the model's material it is drawn with
