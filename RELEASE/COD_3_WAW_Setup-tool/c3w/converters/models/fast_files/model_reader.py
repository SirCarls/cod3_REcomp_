"""Reads one model of a zone: its joints, its surfaces and its materials."""
from __future__ import annotations

from typing import Dict, List

from ..material import Material
from ..model import Model
from .memory_plan import MemoryPlan
from .model_joints import ModelJoints
from .model_materials import ModelMaterials
from .model_surfaces import ModelSurfaces
from .model_walk import ModelWalk
from .shared_part import SharedPart
from .surface_sets import SurfaceSets
from .zone import Zone, ZoneModel


class ZoneModelReader:
    def __init__(self, zone: Zone, place: ZoneModel) -> None:
        """Walks over the whole model. What is wrong with it shows here; read() then only fetches the numbers."""
        self.name = place.name
        self.game = zone.format.game
        stream = zone.stream(place.at)
        head = zone.format.model.read(stream)
        stream.text()                                 # its name
        self.starts_at = stream.at
        walk = ModelWalk(stream, zone.format.blocks)
        self._joints = ModelJoints(zone, walk, head)
        if zone.format.surface_set:                   # these games write the materials first
            self._materials = ModelMaterials(zone.format, walk, head)
            self._surfaces: ModelSurfaces = SurfaceSets(zone, walk, head)
        else:
            self._surfaces = ModelSurfaces(zone, walk, head)
            self._materials = ModelMaterials(zone.format, walk, head)
        self.ends_at = stream.at
        self.plans: Dict[int, MemoryPlan] = walk.plans
        self.parts: List[SharedPart] = walk.parts     # what it may have in common with other models
        count, first = head.near_surfaces
        self._near = slice(first, first + count)

    @property
    def has_all_numbers(self) -> bool:
        """False when a list of its joints or its surfaces is an earlier model's that was not found."""
        return all(part.value is not None for part in self._joints.parts + self._surfaces.parts)

    @property
    def materials(self) -> List[Material]:
        """One for each surface. One that is an earlier model's and wasn't found has no name and no pictures."""
        return self._materials.of_surfaces()[self._near]

    @property
    def shape(self) -> tuple:
        """The sizes of its surfaces: the same model in two zones has the same."""
        return self._surfaces.sizes

    def read(self) -> Model:
        return Model(self.name, self._joints.skeleton(), self._surfaces.meshes(), self.materials)
