"""Reads a model out of a .cast file, the format newer Call of Duty exporters write."""
from __future__ import annotations

from typing import Dict, List

from ...errors import ConversionError
from ...safety_limits import SafetyLimits
from ..material import Material
from ..mesh import Mesh, Vertex
from ..model import Model
from ..rotation import Rotation
from ..skeleton import Bone, Skeleton
from .cast_file import CastFile, CastNode


class CastReader:
    """Reads a model out of a .cast file, the format newer exporters write."""
    # What a material's pictures are for -> the names the file can give them, the best first.
    PICTURE_NAMES = {Material.COLOUR: ("albedo", "diffuse"), Material.NORMAL: ("normal",),
                     Material.SPECULAR: ("specular",)}

    @staticmethod
    def can_read(data: bytes) -> bool:
        return data.startswith(CastFile.MAGIC) and len(data) >= CastFile.HEADER_BYTES

    def read(self, data: bytes, name: str) -> Model:
        """The first model of the file that has a surface."""
        models = [model for root in CastFile(data).roots for model in root.children_of(b"modl")]
        node = next((model for model in models if model.children_of(b"mesh")), None)
        if node is None:
            raise ConversionError("a .cast file without a model")
        skeleton, new_numbers = self._skeleton(node)
        material_nodes = node.children_of(b"matl")
        materials = [self._material(material) for material in material_nodes]
        numbers = {material.own_hash: number for number, material in enumerate(material_nodes)}
        meshes = [self._mesh(mesh, numbers, materials, new_numbers) for mesh in node.children_of(b"mesh")]
        return Model(node.texts.get("n") or name, skeleton, meshes, materials)

    def _skeleton(self, model: CastNode):
        bones, only_local = [], False
        for node in (bone for skeleton in model.children_of(b"skel") for bone in skeleton.children_of(b"bone")):
            parent = node.whole_number("p", 0xFFFFFFFF)
            in_model = "wp" in node.values and "wr" in node.values
            only_local = only_local or not in_model
            position = node.values.get("wp" if in_model else "lp", (0.0, 0.0, 0.0))
            turned = node.values.get("wr" if in_model else "lr", (0.0, 0.0, 0.0, 1.0))
            if len(position) < 3 or len(turned) < 4:
                raise ConversionError("a bone without its whole place")
            bones.append(Bone(node.texts.get("n", ""), Bone.NO_PARENT if parent >= 0x80000000 else parent,
                              tuple(position[:3]), Rotation(*turned[:4])))
        if only_local and any("wp" in bone.values for skeleton in model.children_of(b"skel")
                              for bone in skeleton.children_of(b"bone")):
            raise ConversionError("bones placed partly in the model, partly in their parents")
        skeleton, new_numbers = Skeleton.sorted_by_parent(bones)
        if only_local:
            skeleton = skeleton.taken_as_local()
        return skeleton, new_numbers

    def _mesh(self, node: CastNode, material_numbers: Dict[int, int], materials: List[Material],
              new_numbers: List[int]) -> Mesh:
        positions = node.values.get("vp", ())
        corner_count = len(positions) // 3
        if corner_count > SafetyLimits.MOST_MODEL_CORNERS:
            raise ConversionError(f"a surface of {corner_count} corners")
        normals = self._one_each(node, "vn", 3, corner_count) or (0.0, 0.0, 1.0) * corner_count
        uvs = self._one_each(node, "u0", 2, corner_count) or (0.0, 0.0) * corner_count
        ties = node.whole_number("mi", 0)
        bones = self._one_each(node, "wb", ties, corner_count) and node.whole_numbers("wb") if ties else ()
        shares = self._one_each(node, "wv", ties, corner_count) if ties else ()
        if len(bones) != len(shares):
            raise ConversionError("a surface with a different number of bones and shares")
        vertices = []
        for corner in range(corner_count):
            own = slice(ties * corner, ties * (corner + 1))
            try:
                weights = Vertex.shares((new_numbers[bone], share) for bone, share in zip(bones[own], shares[own])
                                        if share)
            except IndexError:
                raise ConversionError("a corner tied to a bone that isn't there")
            vertices.append(Vertex(tuple(positions[3 * corner:3 * corner + 3]),
                                   tuple(normals[3 * corner:3 * corner + 3]), tuple(uvs[2 * corner:2 * corner + 2]),
                                   weights))
        faces = node.whole_numbers("f")
        material = material_numbers.get(node.number("m"))
        if material is None:
            material = len(materials)
            materials.append(Material("no material"))
        return Mesh(vertices, list(zip(faces[0::3], faces[1::3], faces[2::3])), material)

    @staticmethod
    def _one_each(node: CastNode, name: str, numbers: int, corner_count: int) -> tuple:
        """A list with so many numbers a corner; empty when the file leaves it out."""
        values = node.values.get(name, ())
        if values and len(values) != numbers * corner_count:
            raise ConversionError(f"a surface whose list '{name}' has the wrong length")
        return values

    def _material(self, node: CastNode) -> Material:
        pictures = {}
        for use, names in self.PICTURE_NAMES.items():
            for name in names:
                file = node.child_with(node.number(name)) if name in node.values else None
                if file is not None and file.texts.get("p"):
                    pictures[use] = file.texts["p"]
                    break
        return Material(node.texts.get("n", ""), pictures)
