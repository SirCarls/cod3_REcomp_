"""Reads an .xmodel_export file: the text form of a model that the Call of Duty mod tools (Call of Duty 2 to
Black Ops III) and most exporters write. Written from the layout the mod tools' own exports have."""
from __future__ import annotations

import shlex
from typing import Dict, Iterator, List, Tuple

from ...errors import ConversionError
from ...safety_limits import SafetyLimits
from ..material import Material
from ..mesh import Mesh, Vertex
from ..model import Model
from ..rotation import Rotation
from ..skeleton import Bone, Skeleton


class XmodelExportLines:
    """The file's lines that say something, as (first word, the other words)."""

    def __init__(self, data: bytes) -> None:
        self._lines = self._split(data.decode("utf-8", errors="replace"))
        self._waiting = next(self._lines, None)

    @staticmethod
    def _split(text: str) -> Iterator[Tuple[str, List[str]]]:
        for line in text.splitlines():
            line = line.split("//", 1)[0].strip()
            if not line:
                continue
            try:
                words = shlex.split(line.replace("\\", "/")) if '"' in line else line.replace(",", " ").split()
            except ValueError:
                raise ConversionError(f"a line this tool doesn't understand: {line[:60]}")
            yield words[0].upper(), words[1:]

    def next_is(self, *words: str) -> bool:
        return self._waiting is not None and self._waiting[0] in words

    def take(self, *words: str) -> List[str]:
        """The words after the next line's first one, which must be one of these."""
        if not self.next_is(*words):
            found = self._waiting[0] if self._waiting else "the end"
            raise ConversionError(f"{found} where {words[0]} should be")
        taken = self._waiting[1]
        self._waiting = next(self._lines, None)
        return taken

    def skip_until(self, *words: str) -> bool:
        """Goes on to the next line that starts with one of these. False at the end of the file."""
        while self._waiting is not None and self._waiting[0] not in words:
            self._waiting = next(self._lines, None)
        return self._waiting is not None


class XmodelExportReader:
    """Reads an .xmodel_export file, the text form of a model that the mod tools write."""

    @staticmethod
    def can_read(data: bytes) -> bool:
        start = data[:4096].upper()
        return b"MODEL" in start and b"VERSION" in start and b"\0" not in start

    def read(self, data: bytes, name: str) -> Model:
        lines = XmodelExportLines(data)
        try:
            if not lines.skip_until("NUMBONES"):
                raise ConversionError("a model without bones")
            bones = self._bones(lines)
            corners = self._corners(lines)
            faces = self._faces(lines, len(corners))
            materials = self._materials(lines)
        except (ValueError, IndexError) as error:
            if isinstance(error, ConversionError):
                raise
            raise ConversionError("a line with a number missing or misspelt")
        skeleton, new_numbers = Skeleton.sorted_by_parent(bones)
        meshes = self._meshes(corners, faces, new_numbers)
        while meshes and max(mesh.material for mesh in meshes) >= len(materials):
            materials.append(Material("no material"))
        return Model(name, skeleton, meshes, materials)

    @staticmethod
    def _count(words: List[str], most: int) -> int:
        count = int(words[0])
        if not 0 <= count <= most:
            raise ConversionError(f"{count} of something a model has at most {most} of")
        return count

    def _bones(self, lines: XmodelExportLines) -> List[Bone]:
        count = self._count(lines.take("NUMBONES"), SafetyLimits.MOST_BONES)
        heads = [lines.take("BONE") for _ in range(count)]          # number, parent, name
        bones = []
        for _number, parent, bone_name in (head[:3] for head in heads):
            lines.take("BONE")
            position = self._vector(lines.take("OFFSET"))
            if lines.next_is("SCALE"):
                lines.take("SCALE")
            axes = [self._vector(lines.take(axis)) for axis in ("X", "Y", "Z")]
            bones.append(Bone(bone_name, int(parent), position, Rotation.from_axes(*axes)))
        return bones

    def _corners(self, lines: XmodelExportLines) -> List[tuple]:
        """(position, [(bone, share)]) of every corner."""
        lines.skip_until("NUMVERTS", "NUMVERTS32")
        corners = []
        for _ in range(self._count(lines.take("NUMVERTS", "NUMVERTS32"), SafetyLimits.MOST_MODEL_CORNERS)):
            lines.take("VERT", "VERT32")
            position = self._vector(lines.take("OFFSET"))
            ties = []
            for _ in range(self._count(lines.take("BONES"), SafetyLimits.MOST_BONES)):
                bone, share = lines.take("BONE")[:2]
                ties.append((int(bone), float(share)))
            corners.append((position, ties))
        return corners

    def _faces(self, lines: XmodelExportLines, corner_count: int) -> List[tuple]:
        """(material, three times (corner, normal, uv)) of every triangle. The corners of a triangle bring their own
        normal and place on the picture, so one place in the model can be several corners."""
        faces = []
        for _ in range(self._count(lines.take("NUMFACES"), SafetyLimits.MOST_MODEL_CORNERS)):
            material = self._count(lines.take("TRI", "TRI16")[1:], SafetyLimits.MOST_BONES)
            triangle = []
            for _ in range(3):
                corner = int(lines.take("VERT", "VERT32")[0])
                if not 0 <= corner < corner_count:
                    raise ConversionError("a triangle with a corner that isn't there")
                normal = self._vector(lines.take("NORMAL"))
                if lines.next_is("COLOR"):
                    lines.take("COLOR")
                layers_and_place = lines.take("UV")
                triangle.append((corner, normal, (float(layers_and_place[-2]), float(layers_and_place[-1]))
                                 if len(layers_and_place) <= 3
                                 else (float(layers_and_place[1]), float(layers_and_place[2]))))
            faces.append((material, triangle))
        return faces

    @staticmethod
    def _materials(lines: XmodelExportLines) -> List[Material]:
        if not lines.skip_until("NUMMATERIALS"):
            return []
        materials = []
        for _ in range(XmodelExportReader._count(lines.take("NUMMATERIALS"), SafetyLimits.MOST_BONES)):
            if not lines.skip_until("MATERIAL"):
                break
            words = lines.take("MATERIAL")                           # number, name, kind, picture
            picture = XmodelExportReader._colour_picture(words[3]) if len(words) > 3 else ""
            materials.append(Material(words[1], {Material.COLOUR: picture} if picture else {}))
        return materials

    @staticmethod
    def _colour_picture(text: str) -> str:
        """The picture is a plain file name, or in newer files a list: "color:hands_c.tga&normal:hands_n.tga"."""
        if ":" not in text or "&" not in text and not text.lower().startswith("color:"):
            return text
        uses = dict(part.split(":", 1) for part in text.split("&") if ":" in part)
        return next((picture for use, picture in uses.items() if use.lower() in ("color", "colormap", "diffuse")), "")

    @staticmethod
    def _meshes(corners: List[tuple], faces: List[tuple], new_numbers: List[int]) -> List[Mesh]:
        """One mesh a material."""
        meshes: Dict[int, Mesh] = {}
        made: Dict[int, Dict[tuple, int]] = {}
        for material, triangle in faces:
            if material not in meshes:
                meshes[material], made[material] = Mesh([], [], material), {}
            mesh, known = meshes[material], made[material]
            numbers = []
            for key in triangle:
                if key not in known:
                    corner, normal, uv = key
                    position, ties = corners[corner]
                    if any(not 0 <= bone < len(new_numbers) for bone, _ in ties):
                        raise ConversionError("a corner tied to a bone that isn't there")
                    known[key] = len(mesh.vertices)
                    weights = Vertex.shares((new_numbers[bone], share) for bone, share in ties)
                    mesh.vertices.append(Vertex(position, normal, uv, weights))
                numbers.append(known[key])
            mesh.triangles.append(tuple(numbers))
        return [meshes[material] for material in sorted(meshes)]

    @staticmethod
    def _vector(words: List[str]) -> Tuple[float, float, float]:
        return float(words[0]), float(words[1]), float(words[2])
