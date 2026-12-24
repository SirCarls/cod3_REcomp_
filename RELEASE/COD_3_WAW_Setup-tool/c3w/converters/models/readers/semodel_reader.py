"""Reads a .semodel file: the model format that Call of Duty exporters (Wraith, Greyhound and others) write.
Written from the format as its author publishes it (io_model_semodel; docs/formats/camos_and_arms.md, "Sources")."""
from __future__ import annotations

from typing import List

from ...byte_stream import ByteStream
from ...errors import ConversionError
from ...safety_limits import SafetyLimits
from ..material import Material
from ..mesh import Mesh, Vertex
from ..model import Model
from ..rotation import Rotation
from ..skeleton import Bone, Skeleton


class SemodelReader:
    MAGIC = b"SEModel"
    HEADER_AT = 9                                         # after the magic and the version
    # What the file holds, as bits in its header.
    HAS_BONES, HAS_MESHES, HAS_MATERIALS = 1, 2, 4
    HAS_PLACE_IN_MODEL, HAS_PLACE_IN_PARENT, HAS_SCALE = 1, 2, 4
    HAS_UVS, HAS_NORMALS, HAS_COLOURS, HAS_WEIGHTS = 1, 2, 4, 8

    @classmethod
    def can_read(cls, data: bytes) -> bool:
        return data.startswith(cls.MAGIC)

    def read(self, data: bytes, name: str) -> Model:
        header = ByteStream(data, "a .semodel file", self.HEADER_AT)
        header_bytes, contents, bone_parts, mesh_parts = header.take("HBBB")
        bone_count, mesh_count, material_count = header.take("3I")
        self._stream = ByteStream(data, "a .semodel file", self.HEADER_AT + header_bytes)
        self._bone_number = self._smallest_number(bone_count)
        if max(bone_count, mesh_count, material_count) > SafetyLimits.MOST_BONES:
            raise ConversionError("more parts than a model has")
        skeleton, new_numbers = self._skeleton(bone_count if contents & self.HAS_BONES else 0, bone_parts)
        meshes = [self._mesh(mesh_parts, new_numbers)
                  for _ in range(mesh_count if contents & self.HAS_MESHES else 0)]
        materials = [self._material() for _ in range(material_count if contents & self.HAS_MATERIALS else 0)]
        self._give_every_mesh_a_material(meshes, materials)
        return Model(name, skeleton, meshes, materials)

    @staticmethod
    def _smallest_number(count: int) -> str:
        """The file numbers its bones and corners with as few bytes as their count needs."""
        return "B" if count <= 0xFF else "H" if count <= 0xFFFF else "I"

    def _skeleton(self, bone_count: int, parts: int):
        names = [self._stream.text() for _ in range(bone_count)]
        bones: List[Bone] = []
        for name in names:
            _flags, parent = self._stream.take("Bi")
            in_model = self._stream.take("7f") if parts & self.HAS_PLACE_IN_MODEL else None
            in_parent = self._stream.take("7f") if parts & self.HAS_PLACE_IN_PARENT else None
            if parts & self.HAS_SCALE:
                self._stream.take("3f")
            place = in_model or in_parent or (0.0,) * 6 + (1.0,)
            bones.append(Bone(name, max(parent, Bone.NO_PARENT), place[:3], Rotation(*place[3:])))
        skeleton, new_numbers = Skeleton.sorted_by_parent(bones)
        if not parts & self.HAS_PLACE_IN_MODEL:
            skeleton = skeleton.taken_as_local()
        return skeleton, new_numbers

    def _mesh(self, parts: int, new_numbers: List[int]) -> Mesh:
        _flags, uv_layers, ties_a_corner, corner_count, triangle_count = self._stream.take("3BII")
        if corner_count > SafetyLimits.MOST_MODEL_CORNERS or triangle_count > SafetyLimits.MOST_MODEL_CORNERS:
            raise ConversionError(f"a surface of {corner_count} corners and {triangle_count} triangles")
        positions = self._stream.take(f"{3 * corner_count}f")
        uvs = self._stream.take(f"{2 * uv_layers * corner_count}f") if parts & self.HAS_UVS else ()
        normals = self._stream.take(f"{3 * corner_count}f") if parts & self.HAS_NORMALS else ()
        if parts & self.HAS_COLOURS:
            self._stream.take(f"{4 * corner_count}B")
        ties = ()
        if parts & self.HAS_WEIGHTS and ties_a_corner:
            ties = self._stream.take((self._bone_number + "f") * ties_a_corner * corner_count)
        vertices = []
        for corner in range(corner_count):
            uv = uvs[2 * uv_layers * corner:2 * uv_layers * corner + 2] if uvs else (0.0, 0.0)
            normal = normals[3 * corner:3 * corner + 3] if normals else (0.0, 0.0, 1.0)
            own = ties[2 * ties_a_corner * corner:2 * ties_a_corner * (corner + 1)]
            shares = ((bone, share) for bone, share in zip(own[0::2], own[1::2]) if share)
            try:
                weights = Vertex.shares((new_numbers[bone], share) for bone, share in shares)
            except IndexError:
                raise ConversionError("a corner tied to a bone that isn't there")
            vertices.append(Vertex(positions[3 * corner:3 * corner + 3], normal, uv, weights))
        numbers = self._stream.take(f"{3 * triangle_count}{self._smallest_number(corner_count)}")
        triangles = list(zip(numbers[0::3], numbers[1::3], numbers[2::3]))
        layers = self._stream.take(f"{uv_layers}i")        # one material a layer; the first is the one that shows
        return Mesh(vertices, triangles, layers[0] if layers else -1)

    def _material(self) -> Material:
        name = self._stream.text()
        is_simple = self._stream.number("B")
        if not is_simple:
            raise ConversionError(f"material {name} is of a kind this tool doesn't know")
        uses = (Material.COLOUR, Material.NORMAL, Material.SPECULAR)
        pictures = {use: self._stream.text() for use in uses}
        return Material(name, {use: picture for use, picture in pictures.items() if picture})

    @staticmethod
    def _give_every_mesh_a_material(meshes: List[Mesh], materials: List[Material]) -> None:
        without = [mesh for mesh in meshes if mesh.material < 0]
        if without:
            materials.append(Material("no material"))
        for mesh in without:
            mesh.material = len(materials) - 1
