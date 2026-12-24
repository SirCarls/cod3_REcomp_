"""Made-up models, and the files the model readers' tests read them from. Nothing in here comes from a game.

The writers follow the formats as their authors describe them (docs/formats/camos_and_arms.md, "Sources")."""
import random
import struct

from c3w.converters.models.material import Material
from c3w.converters.models.mesh import Mesh, Vertex
from c3w.converters.models.model import Model
from c3w.converters.models.rotation import Rotation
from c3w.converters.models.skeleton import Bone, Skeleton


class TestModels:
    @staticmethod
    def single(value: float) -> float:
        """The number as a file's 32 bits keep it."""
        return struct.unpack("<f", struct.pack("<f", value))[0]

    @classmethod
    def made_up(cls, bone_count=5, corner_count=12, ties=2, surfaces=2, seed=1) -> Model:
        """Bones hanging on each other at random, and surfaces tied to them. Always the same for the same seed."""
        chance = random.Random(seed)
        numbers = lambda count, reach: tuple(cls.single(chance.uniform(-reach, reach)) for _ in range(count))
        bones = [Bone(f"bone_{number}", number and chance.randrange(number) if number else Bone.NO_PARENT,
                      numbers(3, 40), Rotation(*numbers(4, 1))) for number in range(bone_count)]
        materials = [Material(f"material_{number}", {Material.COLOUR: f"_images\\glove_{number}_c.png",
                                                     Material.NORMAL: f"_images\\glove_{number}_n.png"})
                     for number in range(surfaces)]
        meshes = []
        for number in range(surfaces):
            corners = []
            for _ in range(corner_count):
                tied_to = chance.sample(range(bone_count), min(ties, bone_count))
                weights = Vertex.shares((bone, chance.uniform(0.1, 1)) for bone in tied_to)
                corners.append(Vertex(numbers(3, 40), numbers(3, 1), numbers(2, 1), weights))
            triangles = [tuple(chance.sample(range(corner_count), 3)) for _ in range(corner_count)]
            triangles[:0] = [(corner, (corner + 1) % corner_count, (corner + 2) % corner_count)
                             for corner in range(corner_count)]       # so that every corner is used
            meshes.append(Mesh(corners, triangles, number))
        return Model("made_up", Skeleton(bones), meshes, materials)

    @staticmethod
    def places_in_parents(skeleton: Skeleton):
        """(position, rotation) of every bone inside its parent."""
        for bone in skeleton.bones:
            if bone.parent == Bone.NO_PARENT:
                yield bone.position, bone.rotation
                continue
            above = skeleton.bones[bone.parent]
            back = Rotation(-above.rotation.x, -above.rotation.y, -above.rotation.z, above.rotation.w)
            offset = [a - b for a, b in zip(bone.position, above.position)]
            yield back.turn(offset), back.combined_with(bone.rotation)


class TestSemodel:
    @staticmethod
    def _smallest(count: int) -> str:
        return "B" if count <= 0xFF else "H" if count <= 0xFFFF else "I"

    @classmethod
    def file(cls, model: Model, in_model=True, in_parent=True, uv_layers=1, colours=False, scales=False) -> bytes:
        bones, places = model.skeleton.bones, list(TestModels.places_in_parents(model.skeleton))
        body = b"SEModel" + struct.pack("<HH3B3I3x", 1, 20, 1 | 2 | 4, in_model | in_parent << 1 | scales << 2,
                                        1 | 2 | colours << 2 | 8, len(bones), len(model.meshes), len(model.materials))
        body += b"".join(bone.name.encode() + b"\0" for bone in bones)
        for bone, (position, rotation) in zip(bones, places):
            body += struct.pack("<Bi", 0, bone.parent)
            if in_model:
                body += struct.pack("<7f", *bone.position, *bone.rotation.as_tuple())
            if in_parent:
                body += struct.pack("<7f", *position, *rotation.as_tuple())
            if scales:
                body += struct.pack("<3f", 1, 1, 1)
        for mesh in model.meshes:
            body += cls._mesh(mesh, cls._smallest(len(bones)), uv_layers, colours)
        for material in model.materials:
            pictures = [material.pictures.get(use, "") for use in (Material.COLOUR, Material.NORMAL, Material.SPECULAR)]
            body += material.name.encode() + b"\0\1" + b"".join(picture.encode() + b"\0" for picture in pictures)
        return body

    @classmethod
    def _mesh(cls, mesh: Mesh, bone_number: str, uv_layers: int, colours: bool) -> bytes:
        ties = max(len(vertex.weights) for vertex in mesh.vertices)
        body = struct.pack("<3B2I", 0, uv_layers, ties, len(mesh.vertices), len(mesh.triangles))
        body += b"".join(struct.pack("<3f", *vertex.position) for vertex in mesh.vertices)
        body += b"".join(struct.pack("<2f", *vertex.uv) + struct.pack("<2f", 9, 9) * (uv_layers - 1)
                         for vertex in mesh.vertices)
        body += b"".join(struct.pack("<3f", *vertex.normal) for vertex in mesh.vertices)
        body += b"\xff\x80\x40\xff" * len(mesh.vertices) * colours
        body += b"".join(struct.pack("<" + bone_number + "f", bone, share) for vertex in mesh.vertices
                         for bone, share in vertex.weights + [(0, 0.0)] * (ties - len(vertex.weights)))
        corner_number = cls._smallest(len(mesh.vertices))
        body += b"".join(struct.pack("<3" + corner_number, *triangle) for triangle in mesh.triangles)
        return body + struct.pack("<i", mesh.material) + struct.pack("<i", -1) * (uv_layers - 1)


class TestCast:
    MATERIAL_HASH, FILE_HASH = 0x1000, 0x2000

    @staticmethod
    def value(kind: bytes, name: str, layout: str, numbers, in_one: int = 1) -> bytes:
        numbers = list(numbers)
        return (struct.pack("<2sHI", kind, len(name), len(numbers) // in_one) + name.encode()
                + struct.pack(f"<{len(numbers)}{layout}", *numbers))

    @staticmethod
    def text(name: str, text: str) -> bytes:
        return struct.pack("<2sHI", b"s\0", len(name), 1) + name.encode() + text.encode() + b"\0"

    @staticmethod
    def node(kind: bytes, values=(), children=(), own_hash: int = 0) -> bytes:
        body = b"".join(values) + b"".join(children)
        return struct.pack("<4sIQII", kind, 24 + len(body), own_hash, len(values), len(children)) + body

    @classmethod
    def file(cls, model: Model, in_model=True, in_parent=True, extra_roots=()) -> bytes:
        ring = b"".join(extra_roots)
        whole = cls.node(b"root", children=[cls.model(model, in_model, in_parent)])
        return struct.pack("<4s3I", b"cast", 1, 1 + len(extra_roots), 0) + ring + whole

    @classmethod
    def model(cls, model: Model, in_model=True, in_parent=True) -> bytes:
        bones = []
        for bone, (position, rotation) in zip(model.skeleton.bones, TestModels.places_in_parents(model.skeleton)):
            values = [cls.text("n", bone.name), cls.value(b"i\0", "p", "I", [bone.parent & 0xFFFFFFFF])]
            if in_parent:
                values += [cls.value(b"3v", "lp", "f", position, 3),
                           cls.value(b"4v", "lr", "f", rotation.as_tuple(), 4)]
            if in_model:
                values += [cls.value(b"3v", "wp", "f", bone.position, 3),
                           cls.value(b"4v", "wr", "f", bone.rotation.as_tuple(), 4)]
            bones.append(cls.node(b"bone", values))
        materials = [cls._material(number, material) for number, material in enumerate(model.materials)]
        children = [cls.node(b"skel", children=bones)] + [cls._mesh(mesh) for mesh in model.meshes] + materials
        return cls.node(b"modl", [cls.text("n", model.name)], children)

    @classmethod
    def _mesh(cls, mesh: Mesh) -> bytes:
        ties = max(len(vertex.weights) for vertex in mesh.vertices)
        tied = [vertex.weights + [(0, 0.0)] * (ties - len(vertex.weights)) for vertex in mesh.vertices]
        flat = lambda rows: [number for row in rows for number in row]
        corner_kind, corner_layout = (b"b\0", "B") if len(mesh.vertices) <= 0xFF else (b"h\0", "H")
        return cls.node(b"mesh", [
            cls.value(b"3v", "vp", "f", flat(vertex.position for vertex in mesh.vertices), 3),
            cls.value(b"3v", "vn", "f", flat(vertex.normal for vertex in mesh.vertices), 3),
            cls.value(b"2v", "u0", "f", flat(vertex.uv for vertex in mesh.vertices), 2),
            cls.value(b"b\0", "wb", "B", [bone for row in tied for bone, _ in row]),
            cls.value(b"f\0", "wv", "f", [share for row in tied for _, share in row]),
            cls.value(corner_kind, "f", corner_layout, flat(mesh.triangles)),
            cls.value(b"b\0", "ul", "B", [1]), cls.value(b"b\0", "mi", "B", [ties]),
            cls.value(b"l\0", "m", "Q", [cls.MATERIAL_HASH + mesh.material])])

    @classmethod
    def _material(cls, number: int, material: Material) -> bytes:
        values, files = [cls.text("n", material.name), cls.text("t", "pbr")], []
        for name, use in (("albedo", Material.COLOUR), ("normal", Material.NORMAL), ("specular", Material.SPECULAR)):
            if use in material.pictures:
                file_hash = cls.FILE_HASH + len(files)
                values.append(cls.value(b"l\0", name, "Q", [file_hash]))
                files.append(cls.node(b"file", [cls.text("p", material.pictures[use])], own_hash=file_hash))
        return cls.node(b"matl", values, files, cls.MATERIAL_HASH + number)


class TestXmodelExport:
    @staticmethod
    def file(model: Model, commas=False, wide=False, uv_layers=1) -> bytes:
        """commas: numbers written as the oldest tools do. wide: the names newer tools use for large models."""
        between = ", " if commas else " "
        row = lambda numbers: between.join(f"{number:.9g}" for number in numbers)
        lines = ["// made up for a test", "MODEL", "VERSION 7" if wide else "VERSION 6", "",
                 f"NUMBONES {len(model.skeleton)}"]
        for number, bone in enumerate(model.skeleton.bones):
            lines.append(f'BONE {number} {bone.parent} "{bone.name}"')
        for number, bone in enumerate(model.skeleton.bones):
            axes = [bone.rotation.turn(axis) for axis in ((1, 0, 0), (0, 1, 0), (0, 0, 1))]
            lines += ["", f"BONE {number}", f"OFFSET {row(bone.position)}", f"SCALE {row((1, 1, 1))}"]
            lines += [f"{letter} {row(axis)}" for letter, axis in zip("XYZ", axes)]
        corner = "VERT32" if wide else "VERT"
        corners = [(number, vertex) for number, mesh in enumerate(model.meshes) for vertex in mesh.vertices]
        lines += ["", f"NUM{corner.replace('VERT', 'VERTS')} {len(corners)}"]
        for number, (_, vertex) in enumerate(corners):
            lines += [f"{corner} {number}", f"OFFSET {row(vertex.position)}", f"BONES {len(vertex.weights)}"]
            lines += [f"BONE {bone} {share:.9g}" for bone, share in vertex.weights]
        lines += ["", f"NUMFACES {sum(len(mesh.triangles) for mesh in model.meshes)}"]
        first = 0
        for number, mesh in enumerate(model.meshes):
            for triangle in mesh.triangles:
                lines.append(f"TRI16 {number} {mesh.material} 0 0" if wide else f"TRI {number} {mesh.material} 0 0")
                for at in triangle:
                    vertex = mesh.vertices[at]
                    lines += [f"{corner} {first + at}", f"NORMAL {row(vertex.normal)}", f"COLOR {row((1, 1, 1, 1))}",
                              f"UV {uv_layers} {row(vertex.uv + (9, 9) * (uv_layers - 1))}"]
            first += len(mesh.vertices)
        lines += ["", f"NUMOBJECTS {len(model.meshes)}"]
        lines += [f'OBJECT {number} "surface_{number}"' for number in range(len(model.meshes))]
        lines += ["", f"NUMMATERIALS {len(model.materials)}"]
        for number, material in enumerate(model.materials):
            picture = material.colour_picture
            picture = f"color:{picture}&normal:{material.pictures.get(Material.NORMAL, '')}" if wide else picture
            lines += [f'MATERIAL {number} "{material.name}" "Phong" "{picture}"', "COLOR 0 0 0 1", "BLINN -1 -1"]
        return "\r\n".join(lines).encode()
