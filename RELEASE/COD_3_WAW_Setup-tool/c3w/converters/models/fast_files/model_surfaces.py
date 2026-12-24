"""The surfaces of one model in a zone: first the heads of all of them, then for each its corners' joints, its corners
and its triangles. Up to Black Ops a model has them all in one row, for every distance; Modern Warfare 2 and 3 have a
set of them for each distance (SurfaceSets)."""
from __future__ import annotations

import math
from typing import List, NamedTuple, Optional, Tuple

from ...errors import ConversionError
from ..mesh import Mesh, Vertex
from .model_walk import ModelWalk
from .packed_numbers import PackedNumbers
from .shared_part import SharedPart
from .zone import Zone
from .zone_pointer import ZonePointer

Ties = List[Tuple[int, float]]                        # (joint, share) of one corner


class ZoneSurface(NamedTuple):
    """A surface's head and its lists, which are only read when they are wanted."""
    head: object
    ties: Optional[SharedPart]                        # the joints of the corners that a list of joints moves
    corners: SharedPart
    groups: Optional[SharedPart]                      # the corners that one joint moves, in a row for each joint
    triangles: SharedPart


class ModelSurfaces:
    """Walks over all surfaces of a model and keeps those it has up close."""
    JOINT_BYTES = 64                                  # joints are numbered by the place of their matrix in memory
    WHOLE_SHARE = 65536.0
    CORNER, CORNER_BYTES = "4f4I", 32                 # place, side, colour, uv, normal, the picture's direction
    GROUP, GROUP_BYTES = "4HI", 12                    # joint, corners, first triangle, triangles, a tree for bullets
    TREE, TREE_BYTES = "6f4I", 40                     # a box, then how many and a pointer for its nodes and leaves
    TRIANGLE_BYTES = 6
    FARTHEST = 1e5                                    # inches: more than two kilometres from the model's middle
    MOST_TREE_NODES = 1 << 20

    def __init__(self, zone: Zone, walk: ModelWalk, head) -> None:
        self._zone = zone
        self._joint_count = head.joints
        self._near_part: Optional[SharedPart] = None
        self._near = self._walk_over_all(walk, head)

    def _walk_over_all(self, walk: ModelWalk, head) -> List[ZoneSurface]:
        """Returns those the model has up close."""
        ZonePointer.must_follow(head.surfaces_part, "surfaces")
        count, first = head.near_surfaces
        return self._walk_over_row(walk, head.surfaces)[first:first + count]

    def _walk_over_row(self, walk: ModelWalk, count: int) -> List[ZoneSurface]:
        layout = self._zone.format.surface
        heads = [layout.read(walk.stream) for _ in range(count)]
        walk.plan.place(layout.size * count, 4)
        return [self._walk_over(walk, one) for one in heads]

    def _walk_over(self, walk: ModelWalk, head) -> ZoneSurface:
        if not head.corners or not head.triangles:
            raise ConversionError("an empty surface")
        if getattr(head, "stretch_part", ZonePointer.NOTHING) != ZonePointer.NOTHING:
            raise ConversionError("a surface with stretch data, which this tool doesn't know")
        ties = groups = None
        if head.ties_part:
            numbers = sum((1 + 2 * others) * corners for others, corners in enumerate(head.tied_corners))
            ties = walk.list("corners' joints", head.ties_part, 2 * numbers, 2)
        corners = walk.list("corners", head.corners_part, self.CORNER_BYTES * head.corners, 16, walk.blocks.corners)
        if head.groups and head.groups_part:
            groups = walk.list("groups of corners", head.groups_part, self.GROUP_BYTES * head.groups, 4)
            if ZonePointer.follows(head.groups_part):
                self._walk_over_trees(walk, groups, head.groups)
        triangles = walk.list("triangles", head.triangles_part, self.TRIANGLE_BYTES * head.triangles, 16,
                              walk.blocks.triangles)
        return ZoneSurface(head, ties, corners, groups, triangles)

    def _walk_over_trees(self, walk: ModelWalk, groups: SharedPart, count: int) -> None:
        for *_group, tree in self._read(groups, self.GROUP, count):
            if not ZonePointer.follows(tree):
                continue
            *_box, node_count, nodes, leaf_count, leaves = walk.stream.take(self.TREE)
            walk.plan.place(self.TREE_BYTES, 4)
            if max(node_count, leaf_count) > self.MOST_TREE_NODES:
                raise ConversionError("a surface with a broken bullet tree")
            if ZonePointer.follows(nodes):
                walk.step_over(16 * node_count, 16)
            if ZonePointer.follows(leaves):
                walk.step_over(2 * leaf_count, 2)

    def _read(self, part: SharedPart, layout: str, count: int) -> List[tuple]:
        stream = self._zone.stream(part.known())
        return [stream.take(layout) for _ in range(count)]

    @property
    def sizes(self) -> tuple:
        """(corners, triangles) of every surface."""
        if self._near_part is not None:
            if self._near_part.value is None:
                return ()
            return tuple((surface.head.corners, surface.head.triangles) for surface in self._near_part.value)
        return tuple((surface.head.corners, surface.head.triangles) for surface in self._near)

    @property
    def parts(self) -> List[SharedPart]:
        if self._near_part is not None:
            inner = ([part for _head, *lists in self._near_part.value for part in lists if part is not None]
                     if self._near_part.value is not None else [])
            return [self._near_part] + inner
        return [part for _head, *lists in self._near for part in lists if part is not None]

    def meshes(self) -> List[Mesh]:
        near = self._near_part.known() if self._near_part is not None else self._near
        return [self._mesh(surface, number) for number, surface in enumerate(near)]

    def _mesh(self, surface: ZoneSurface, material: int) -> Mesh:
        ties = self._ties(surface)
        if len(ties) != surface.head.corners:
            raise ConversionError(f"joints for {len(ties)} corners where a surface has {surface.head.corners}")
        corners = self._read(surface.corners, self.CORNER, surface.head.corners)
        return Mesh([self._corner(numbers, of_corner) for numbers, of_corner in zip(corners, ties)],
                    self._read(surface.triangles, "3H", surface.head.triangles), material)

    def _ties(self, surface: ZoneSurface) -> List[Ties]:
        """The joints of every corner. Corners several joints move come sorted by how many: first those of one
        joint, then those of two, three and four. Behind them are the groups."""
        ties: List[Ties] = []
        if surface.ties:
            stream = self._zone.stream(surface.ties.known())
            for others, corners in enumerate(surface.head.tied_corners):
                for _ in range(corners):
                    first, *rest = stream.take(f"{1 + 2 * others}H")
                    pairs = [(self._joint(joint), share / self.WHOLE_SHARE)
                             for joint, share in zip(rest[::2], rest[1::2])]
                    ties.append([(self._joint(first), 1.0 - sum(share for _joint, share in pairs))] + pairs)
        if surface.groups:
            for joint, corners, *_rest in self._read(surface.groups, self.GROUP, surface.head.groups):
                ties.extend([[(self._joint(joint), 1.0)]] * corners)
        return ties

    def _joint(self, matrix_place: int) -> int:
        joint, rest = divmod(matrix_place, self.JOINT_BYTES)
        if rest or joint >= self._joint_count:
            raise ConversionError("a corner tied to a joint that isn't there")
        return joint

    def _corner(self, numbers: tuple, ties: Ties) -> Vertex:
        x, y, z, side, _colour, uv, normal, _direction = numbers
        if not (max(abs(x), abs(y), abs(z)) < self.FARTHEST and math.isfinite(side) and side):
            raise ConversionError("a corner that is nowhere")
        return Vertex((x, y, z), self._zone.format.direction(normal), PackedNumbers.place_on_picture(uv),
                      Vertex.shares(ties))
