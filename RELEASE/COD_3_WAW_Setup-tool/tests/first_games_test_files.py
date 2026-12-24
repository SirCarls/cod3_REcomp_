"""Made-up game folders in the way Call of Duty, United Offensive (version 14) and Call of Duty 2 (version 20) keep
their models. Nothing in here comes from a game."""
import io
import struct
import zipfile
from pathlib import Path
from typing import Dict, Iterable, Tuple

from c3w.converters.models.material import Material
from c3w.converters.models.model import Model
from c3w.converters.models.rotation import Rotation
from c3w.converters.models.skeleton import Bone

from model_test_files import TestModels


class TestFirstGames:
    FIRST, SECOND = 14, 20
    MANY_JOINTS = 0xFFFF

    @classmethod
    def files(cls, model: Model, version: int, parts: str = "made_up_parts", places: bool = True) -> Dict[str, bytes]:
        """The files of one model: path in the archive -> bytes. places: False leaves every joint at 0, 0, 0, as in
        the games' first-person models."""
        files = {f"xmodel/{model.name}": cls.model_file(model, version, parts),
                 f"xmodelparts/{parts}": cls.bones_file(model, version, places),
                 f"xmodelsurfs/{parts}": cls.surfaces_file(model, version)}
        if version == cls.SECOND:
            files.update((f"materials/{material.name}", cls.material_file(material)) for material in model.materials)
        return files

    @classmethod
    def model_file(cls, model: Model, version: int, parts: str, hit_surfaces: int = 1) -> bytes:
        body = struct.pack("<H", version) + b"\0" * (version == cls.SECOND) + struct.pack("<6f", -9, -9, -9, 9, 9, 9)
        for name in (parts, "coarse_parts") + ("",) * (1 if version == cls.FIRST else 2):
            body += struct.pack("<f", 100) + name.encode() + b"\0"
        body += struct.pack("<iI", 0, hit_surfaces)
        body += (struct.pack("<I", 2) + bytes(2 * 48 + 36)) * hit_surfaces
        for _level in range(2):
            body += struct.pack("<H", len(model.materials))
            body += b"".join(material.name.encode() + b"\0" for material in model.materials)
        return body

    @classmethod
    def bones_file(cls, model: Model, version: int, places: bool = True) -> bytes:
        """The first bone is the root; the format keeps no place for it, so a test's root is at 0, 0, 0."""
        bones = model.skeleton.bones
        roots = sum(bone.parent == Bone.NO_PARENT for bone in bones)
        body = struct.pack("<3H", version, len(bones) - roots, roots)
        for bone, (place, turn) in list(zip(bones, TestModels.places_in_parents(model.skeleton)))[roots:]:
            body += struct.pack("<B3f3h", bone.parent, *(place if places else (0, 0, 0)), *cls.turn(turn))
        for bone in bones:
            body += bone.name.encode() + b"\0" + bytes(24) * (version == cls.FIRST)
        return body + bytes(len(bones))

    @staticmethod
    def turn(rotation: Rotation) -> Tuple[int, int, int]:
        sign = -1 if rotation.w < 0 else 1
        return tuple(max(-32768, min(32767, round(sign * number * 32768))) for number in rotation.as_tuple()[:3])

    @classmethod
    def surfaces_file(cls, model: Model, version: int) -> bytes:
        body = struct.pack("<2H", version, len(model.meshes))
        for mesh in model.meshes:
            body += (cls._first_game_surface if version == cls.FIRST else cls._second_game_surface)(model, mesh)
        return body

    @staticmethod
    def seen_from(bone: Bone, position) -> Tuple[float, float, float]:
        back = Rotation(-bone.rotation.x, -bone.rotation.y, -bone.rotation.z, bone.rotation.w)
        return back.turn([a - b for a, b in zip(position, bone.position)])

    @classmethod
    def _corner(cls, model: Model, vertex):
        """(normal, [(joint, place, share)]) as the file keeps them."""
        first = model.skeleton.bones[vertex.weights[0][0]]
        still = Bone("", Bone.NO_PARENT, (0.0, 0.0, 0.0), first.rotation)
        ties = [(joint, cls.seen_from(model.skeleton.bones[joint], vertex.position), share)
                for joint, share in vertex.weights]
        return cls.seen_from(still, vertex.normal), ties

    @classmethod
    def _one_joint(cls, mesh):
        """The joint's number when one joint moves the whole surface."""
        joints = {joint for vertex in mesh.vertices for joint, _ in vertex.weights}
        return joints.pop() if len(joints) == 1 else cls.MANY_JOINTS

    @classmethod
    def _first_game_surface(cls, model: Model, mesh) -> bytes:
        # Triangles that follow each other are joined into one strip by going twice over a corner.
        strips, waiting = b"", list(mesh.triangles)
        strip_count = 0
        while waiting:
            strip = list(waiting.pop(0))
            while waiting and len(strip) < 40:
                a, b, c = waiting.pop(0)
                strip += [strip[-1], a] + ([a] if len(strip) % 2 else []) + [a, b, c]
            strips += struct.pack(f"<B{len(strip)}H", len(strip), *strip)
            strip_count += 1
        joint = cls._one_joint(mesh)
        body = struct.pack("<B4H", 0, len(mesh.vertices), len(mesh.triangles), strip_count, joint)
        corners = [cls._corner(model, vertex) for vertex in mesh.vertices]
        if joint == cls.MANY_JOINTS:
            body += struct.pack("<2H", sum(len(ties) - 1 for _, ties in corners),
                                sum(len(ties) == 1 for _, ties in corners))
        body += strips
        for vertex, (normal, ties) in zip(mesh.vertices, corners):
            body += struct.pack("<5f", *normal, *vertex.uv)
            body += struct.pack("<2H", len(ties) - 1, ties[0][0]) if joint == cls.MANY_JOINTS else b""
            body += struct.pack("<3f", *ties[0][1]) + (struct.pack("<f", ties[0][2]) if len(ties) > 1 else b"")
        for _normal, ties in corners:
            body += b"".join(struct.pack("<H4f", other, *place, share) for other, place, share in ties[1:])
        return body

    @classmethod
    def _second_game_surface(cls, model: Model, mesh) -> bytes:
        joint = cls._one_joint(mesh)
        corners = [cls._corner(model, vertex) for vertex in mesh.vertices]
        body = struct.pack("<B3H", 0, len(mesh.vertices), len(mesh.triangles), joint)
        body += struct.pack("<H", sum(len(ties) - 1 for _, ties in corners)) if joint == cls.MANY_JOINTS else b""
        for vertex, (normal, ties) in zip(mesh.vertices, corners):
            body += struct.pack("<3f4B2f6f", *normal, 255, 255, 255, 255, *vertex.uv, 1, 0, 0, 0, 1, 0)
            body += struct.pack("<BH", len(ties) - 1, ties[0][0]) if joint == cls.MANY_JOINTS else b""
            body += struct.pack("<3f", *ties[0][1])
            if len(ties) > 1:
                body += struct.pack("<B", round(ties[0][2] * 256))
            for other, place, share in ties[1:]:
                body += struct.pack("<H3fH", other, *place, round(share * 65536))
        return body + b"".join(struct.pack("<3H", *triangle) for triangle in mesh.triangles)

    @classmethod
    def material_file(cls, material: Material) -> bytes:
        """The numbers at the start, a row for each picture, then the texts they point at."""
        kinds = {Material.COLOUR: "colorMap", Material.NORMAL: "normalMap", Material.SPECULAR: "specularMap"}
        pictures = [("detailMap", "not_wanted")] + [(kinds[use], name) for use, name in material.pictures.items()]
        rows_at = 0x44
        texts_at = rows_at + 12 * len(pictures)
        rows, texts = b"", b""
        for texts_of_one in pictures:
            places = []
            for text in texts_of_one:
                places.append(texts_at + len(texts))
                texts += text.encode() + b"\0"
            rows += struct.pack("<3I", places[0], 0x200, places[1])
        head = bytearray(rows_at)
        struct.pack_into("<H", head, 0x34, len(pictures))
        struct.pack_into("<I", head, 0x3C, rows_at)
        return bytes(head) + rows + texts

    @classmethod
    def animation_file(cls, places: Dict[str, Tuple[float, float, float]], frames: int = 3, flags: int = 0) -> bytes:
        """An animation that gives each joint a place. The joints take turns in how they are kept: a turn like a
        hinge's, a full turn, a key for some frames, a key for every frame, none."""
        names = list(places)
        bit_bytes = (len(names) + 7) // 8
        hinges = sum(1 << number for number in range(0, len(names), 2))
        body = struct.pack("<3HBH", 14, frames, len(names), flags, 30) + bytes(bit_bytes)
        body += hinges.to_bytes(bit_bytes, "little") + b"".join(name.encode() + b"\0" for name in names)
        frame_number = "B" if frames <= 256 else "H"
        for number, name in enumerate(names):
            turn = "h" if number % 2 == 0 else "3h"
            for count, layout in ((number % 4 % (frames + 1), turn), ([1, 2, frames][number % 3], "3f")):
                body += struct.pack("<H", count)
                if 1 < count < frames:
                    body += struct.pack(f"<{count}{frame_number}", *range(count))
                for key in range(count):
                    values = (7,) * 3 if layout != "3f" else tuple(value + key for value in places[name])
                    body += struct.pack("<" + layout, *values[:1 if layout == "h" else 3])
        return body + b"\0"

    @classmethod
    def animation_for(cls, model: Model, **options) -> bytes:
        """An animation that knows where every joint of the model is."""
        places = TestModels.places_in_parents(model.skeleton)
        return cls.animation_file({bone.name: place for bone, (place, _turn) in zip(model.skeleton.bones, places)
                                   if bone.parent != Bone.NO_PARENT}, **options)

    @staticmethod
    def archive(files: Dict[str, bytes]) -> bytes:
        """A .pk3 or .iwd."""
        buffer = io.BytesIO()
        with zipfile.ZipFile(buffer, "w", zipfile.ZIP_DEFLATED) as archive:
            for path, data in files.items():
                archive.writestr(path, data)
        return buffer.getvalue()

    @classmethod
    def put(cls, folder: Path, archives: Iterable[Tuple[str, Dict[str, bytes]]]) -> None:
        for path, files in archives:
            (folder / path).parent.mkdir(parents=True, exist_ok=True)
            (folder / path).write_bytes(cls.archive(files))
