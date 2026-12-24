"""The surfaces of a model of Modern Warfare 2 or 3: a set of them for each distance, which has a name of its own."""
from __future__ import annotations

from typing import List

from .model_surfaces import ModelSurfaces, ZoneSurface
from .model_walk import ModelWalk
from .zone_pointer import ZonePointer


class SurfaceSets(ModelSurfaces):
    def _walk_over_all(self, walk: ModelWalk, head) -> List[ZoneSurface]:
        near, *_farther = [self._walk_over_set(walk, distance) for distance in head.distances if distance.surfaces]
        return near

    def _walk_over_set(self, walk: ModelWalk, distance) -> List[ZoneSurface]:
        ZonePointer.must_follow(distance.set_part, "surfaces")
        if distance.set_part == ZonePointer.FOLLOWS_AND_IS_KEPT:
            walk.plan.place(4, 4)                     # where the game keeps the set's address
        its_head = self._zone.format.surface_set.read(walk.stream)
        ZonePointer.must_follow(its_head.name, "surfaces' names")
        walk.text()
        ZonePointer.must_follow(its_head.surfaces_part, "surfaces")
        return self._walk_over_row(walk, distance.surfaces)
