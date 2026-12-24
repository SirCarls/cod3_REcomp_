"""The surfaces of a model of Modern Warfare 2 or 3: a set of them for each distance, which has a name of its own."""
from __future__ import annotations

from typing import List, Union

from ...errors import ConversionError
from .model_surfaces import ModelSurfaces, ZoneSurface
from .model_walk import ModelWalk
from .shared_part import SharedPart
from .zone_pointer import ZonePointer


class SurfaceSets(ModelSurfaces):
    """The surfaces of a model of Modern Warfare 2 or 3: a set of them for each distance."""

    def _walk_over_all(self, walk: ModelWalk, head) -> List[ZoneSurface]:
        sets = [self._walk_over_set(walk, distance) for distance in head.distances if distance.surfaces]
        if not sets:
            raise ConversionError("a model without any surfaces")
        if isinstance(sets[0], SharedPart):
            self._near_part = sets[0]
            return []
        return sets[0]

    def _walk_over_set(self, walk: ModelWalk, distance) -> Union[List[ZoneSurface], SharedPart]:
        if ZonePointer.is_earlier(distance.set_part):
            part = SharedPart(walk.blocks.lists, ("surface_set", distance.surfaces), "surfaces",
                              points_at=walk.blocks.address(distance.set_part, walk.blocks.lists))
            walk.parts.append(part)
            return part
        ZonePointer.must_follow(distance.set_part, "surfaces")
        set_step = None
        if distance.set_part == ZonePointer.FOLLOWS_AND_IS_KEPT:
            set_step = walk.plan.place(*2 * (self._zone.format.pointer_bytes,))     # where the game keeps the set's address
        its_head = self._zone.format.surface_set.read(walk.stream)
        ZonePointer.must_follow(its_head.name, "surfaces' names")
        walk.text()
        ZonePointer.must_follow(its_head.surfaces_part, "surfaces")
        surfaces = self._walk_over_row(walk, distance.surfaces)
        if set_step is not None:
            walk.parts.append(SharedPart(walk.blocks.lists, ("surface_set", distance.surfaces), "surfaces",
                                         value=surfaces, step=set_step))
        return surfaces
