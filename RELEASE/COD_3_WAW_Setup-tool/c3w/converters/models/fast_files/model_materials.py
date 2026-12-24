"""The materials of one model in a zone. Most are written out behind the model; one that something earlier in the zone
also has is only an address here."""
from __future__ import annotations

from typing import Dict, List

from ...errors import ConversionError
from ..material import Material
from .material_states import MaterialStates
from .model_walk import ModelWalk
from .picture_row_name import PictureRowName
from .shared_part import SharedPart
from .zone_format import ZoneFormat
from .zone_picture import ZonePictureReader
from .zone_pointer import ZonePointer


class ZoneMaterial:
    """A material's name, how it is drawn, and its pictures."""
    PICTURE_FOLDER = "images"         # where the games keep their pictures, in their archives
    COLOUR_KIND = 2                   # the games' number for a picture with the material's colour
    OF_ANOTHER_FILE = ","             # stands before a name when another fast file has the thing in full

    def __init__(self, name: str) -> None:
        self.name = name.lstrip(self.OF_ANOTHER_FILE)
        self.is_only_a_name = name.startswith(self.OF_ANOTHER_FILE)
        self.states = MaterialStates((), ())
        self.pictures: Dict[str, SharedPart] = {}     # use -> the picture; the part's value: its name

    def as_material(self) -> Material:
        """A picture that this zone doesn't name has the name "" in it."""
        if self.is_only_a_name:
            return Material(self.name, {Material.COLOUR: ""})
        pictures = {use: f"{self.PICTURE_FOLDER}/{picture.value}" if picture.value else ""
                    for use, picture in self.pictures.items()}
        return Material(self.name, pictures, self.states.look, self.states.both_sides)


class ModelMaterials:
    """What a later model points at is not the material or the picture itself but the pointer to it in these lists."""
    MATERIAL = "material"             # the kind of the parts whose value is a ZoneMaterial
    WATER = 11                        # not a picture but a pool of moving water
    MOST_PICTURES = 32
    USES = PictureRowName.uses()

    def __init__(self, form: ZoneFormat, walk: ModelWalk, head) -> None:
        """Walks over the list of materials, one for each surface, and those that are written out behind it."""
        self._format = form
        self._walk = walk
        self._picture_reader = ZonePictureReader(form)
        pointer_bytes = form.pointer_bytes
        if ZonePointer.is_earlier(head.materials_part):         # the whole list is an earlier model's
            start = walk.blocks.address(head.materials_part, walk.blocks.lists)
            self._of_surfaces = [SharedPart(walk.blocks.lists, self.MATERIAL, "materials",
                                            points_at=start + pointer_bytes * number)
                                 for number in range(head.surfaces)]
            walk.parts.extend(self._of_surfaces)
            return
        ZonePointer.must_follow(head.materials_part, "materials")
        pointers = walk.stream.take(f"{head.surfaces}{form.pointer}")
        step = walk.plan.place(pointer_bytes * head.surfaces, pointer_bytes)
        self._of_surfaces = [walk.pointer(self.MATERIAL, "materials", step, pointer_bytes * number, pointer)
                             for number, pointer in enumerate(pointers)]
        for part, pointer in zip(self._of_surfaces, pointers):
            if ZonePointer.follows(pointer):
                part.value = self._material()

    def of_surfaces(self) -> List[Material]:
        """One for each surface. One that is an earlier model's and wasn't found has no name and no pictures."""
        return [part.value.as_material() if part.value else Material("") for part in self._of_surfaces]

    def _material(self) -> ZoneMaterial:
        head = self._format.material.read(self._walk.stream)
        ZonePointer.must_follow(head.name, "materials' names")
        material = ZoneMaterial(self._walk.text())
        if ZonePointer.follows(head.technique):
            raise ConversionError(f"material {material.name} comes with its shaders, which this tool can't step over")
        if head.pictures:
            ZonePointer.must_follow(head.pictures_part, "materials' pictures")
            self._pictures(material, head.pictures)
        if head.constants:
            ZonePointer.must_follow(head.constants_part, "materials' numbers")
            self._walk.step_over(32 * head.constants, 16)
        if head.states:
            ZonePointer.must_follow(head.states_part, "materials' states")
            states = self._walk.stream.take(f"{2 * head.states}I")
            self._walk.plan.place(8 * head.states, 4)
            material.states = MaterialStates(head.state_of_each_way, states[0::2])
        self._step_over_layers(head)
        return material

    def _pictures(self, material: ZoneMaterial, count: int) -> None:
        if count > self.MOST_PICTURES:
            raise ConversionError(f"material {material.name} with {count} pictures")
        layout = self._format.picture_row
        rows = [layout.read(self._walk.stream) for _ in range(count)]
        step = self._walk.plan.place(layout.size * count, 4)
        without_a_use = []
        for number, row in enumerate(rows):
            picture = self._walk.pointer(row.kind, "pictures", step, layout.size * number + layout.offset("picture"),
                                         row.picture)
            if row.word in self.USES:
                material.pictures.setdefault(self.USES[row.word], picture)
            elif row.kind == ZoneMaterial.COLOUR_KIND:
                without_a_use.append(picture)
            if ZonePointer.follows(row.picture):
                if row.kind == self.WATER:
                    raise ConversionError(f"material {material.name} is water")
                picture.value = self._picture()
        if without_a_use:             # a material of its own kind, such as a watch's: its first colour is its colour
            material.pictures.setdefault(Material.COLOUR, without_a_use[0])

    def _picture(self) -> str:
        return self._picture_reader.read(self._walk).name.lstrip(ZoneMaterial.OF_ANOTHER_FILE)

    def _step_over_layers(self, material) -> None:
        """The names of the materials that this one lays over each other, in the games that have such."""
        layers = getattr(material, "layers", 0)
        if layers and ZonePointer.follows(material.layers_part):
            names = self._walk.stream.take(f"{layers}{self._format.pointer}")
            self._walk.plan.place(self._format.pointer_bytes * layers, self._format.pointer_bytes)
            for name in names:
                if ZonePointer.follows(name):
                    self._walk.text()
