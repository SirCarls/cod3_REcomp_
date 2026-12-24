"""Small made-up fast files (.ff), written the way the games' own tools write theirs. Nothing in here comes from a game.

The writer does what the game does while it loads: it counts what goes into each block of the memory that later
pointers point into. It shares no code with the reader, which works that count out from the other side."""
import random
import struct
import zlib
from typing import Dict, Iterable, List, NamedTuple, Optional, Sequence, Tuple

from c3w.converters.models.fast_files.struct_layout import StructLayout
from c3w.converters.models.fast_files.zone_format import ZoneFormat
from c3w.converters.models.material import Material
from c3w.converters.models.mesh import Mesh, Vertex
from c3w.converters.models.model import Model
from c3w.converters.models.skeleton import Bone


class Written(NamedTuple):
    """One list. Two that are equal are written once; the second time there is only the address of the first."""
    kind: str
    data: bytes
    multiple_of: int
    behind: Tuple["Written", ...] = ()                # what hangs on it and follows it
    block: Optional[int] = None                       # of the memory, if it isn't the one for most lists


class TestFastFile:
    NOTHING, FOLLOWS, FOLLOWS_AND_IS_KEPT = 0, 0xFFFFFFFF, 0xFFFFFFFE
    # (blocks, bits of an address, the block for lists, for corners, for triangles).
    BLOCKS = {"Call of Duty 4": (9, 28, 4, 7, 8), "World at War": (7, 29, 4, 4, 4),
              "Modern Warfare 2": (8, 28, 3, 6, 7), "Black Ops": (7, 29, 4, 4, 4),
              "Modern Warfare 3": (9, 28, 3, 6, 7)}
    # These have a date in the head, keep surfaces in sets, and places in 12 bytes.
    NEWER = ("Modern Warfare 2", "Modern Warfare 3")
    DATE = b"\x01" + bytes(range(8))
    KIND = {Material.COLOUR: 2, Material.NORMAL: 5, Material.SPECULAR: 8}
    # What the games' files have for "colorMap", "normalMap" and "specularMap", and for the other words Black Ops has.
    WORDS = {Material.COLOUR: 0xA0AB1041, Material.NORMAL: 0x59D30D0F, Material.SPECULAR: 0x34ECCCB3}
    OTHER_WORDS = {Material.COLOUR: 0x25D709F9, Material.NORMAL: 0x942CBFF0, Material.SPECULAR: 0xD28C20CC}
    WEAVE_CLOSE_UP = 0xEB529B4D                       # "detailMap", a normal map that is not the material's own
    OF_A_WATCH = 0xC4E4F86B                           # what the colour picture of Black Ops' watches is called
    # The first numbers of real states: how a material is drawn when it is lit (look, both sides).
    LIT = {(Material.SOLID, False): 0x18128812, (Material.SOLID, True): 0x18124812,
           (Material.CUT_OUT, False): 0x1812B012, (Material.CUT_OUT, True): 0x18127012,
           (Material.SEE_THROUGH, False): 0x19289162, (Material.SEE_THROUGH, True): 0x19285162}
    ONLY_ITS_DEPTH, AS_LINES = 0x00128812, 0x88128812

    def __init__(self, form: ZoneFormat, joint_names: Iterable[str], words: Dict[str, int] = None) -> None:
        """words: what the rows of a material's pictures are called, for each use."""
        self._form = form
        self._words = words or self.WORDS
        self._names = list(dict.fromkeys(joint_names))
        self._data = bytearray()                      # everything behind the list of names
        self._block_count, self._address_bits, self._lists, self._corners, self._triangles = self.BLOCKS[form.game]
        self._is_newer = form.game in self.NEWER
        self._memory = [0] * self._block_count        # how much each block of the game's memory holds so far
        self._memory[self._lists] = len(self._list_of_names())
        self._address: Dict[object, int] = {}         # what was written -> where that is in memory

    # The file as a whole.

    def file(self, signed: bool = False) -> bytes:
        packed = zlib.compress(self.zone())
        return ((b"IWff0100" if signed else b"IWffu100") + self._numbers("I", self._form.version) + self._rest_of_head()
                + (self.signed(packed) if signed else packed))

    def _rest_of_head(self) -> bytes:
        return self.DATE if self._is_newer else b""

    def _numbers(self, layout: str, *numbers) -> bytes:
        """As the game's own processor keeps them."""
        return struct.pack(self._form.byte_order + layout, *numbers)

    @staticmethod
    def signed(packed: bytes) -> bytes:
        """A block with the signature, then a block of check sums before every 256 others."""
        block, group = 8192, 8192 * 256
        return b"IWffs100".ljust(block, b"\x33") + b"".join(
            b"\x44" * block + packed[start:start + group] for start in range(0, len(packed), group))

    def zone(self) -> bytes:
        names = self._list_of_names()
        counts = self._numbers("4I", len(self._names), self.FOLLOWS, 0, self.NOTHING)
        size = 8 + 4 * self._block_count + len(counts) + len(names) + len(self._data)
        return (self._numbers(f"{2 + self._block_count}I", size, 0, *self._memory) + counts + names
                + bytes(self._data))

    def _list_of_names(self) -> bytes:
        return (self._numbers(f"{len(self._names)}I", *[self.FOLLOWS] * len(self._names))
                + b"".join(name.encode() + b"\0" for name in self._names))

    def add_something_else(self, size: int, in_memory: bool = False, noise: Optional[random.Random] = None) -> None:
        """A sound, a script or another thing that is no model. noise: makes it something that packs badly."""
        if in_memory:
            self._memory[self._lists] += size
        self._data += noise.randbytes(size) if noise else b"\x11" * size

    # One model.

    def add_model(self, model: Model, everything_in_one_list: bool = False, whole_material_list: bool = False) -> None:
        """everything_in_one_list: also corners that hang on one joint, which are usually kept in groups.
        whole_material_list: if an earlier model has just these materials, mean its list, not each material in it."""
        joints = self._joint_lists(model)
        distances = [model.meshes, [self._seen_from_afar(model.meshes[0])]] if self._is_newer else [model.meshes]
        meshes = [mesh for of_distance in distances for mesh in of_distance]
        roots = sum(bone.parent == Bone.NO_PARENT for bone in model.skeleton.bones)
        materials = [model.materials[mesh.material] for mesh in meshes]
        same_list = self._address.get(tuple(map(self._key, materials))) if whole_material_list else None
        self._data += self._struct(
            self._form.model, name=self.FOLLOWS, joints=len(model.skeleton), roots=roots, surfaces=len(meshes),
            joint_parts=tuple(self._pointer(one) for one in joints), surfaces_part=self.FOLLOWS,
            materials_part=same_list or self.FOLLOWS, near_surfaces=(len(model.meshes), 0),
            distances=[dict(surfaces=len(of_distance), set_part=self.FOLLOWS_AND_IS_KEPT)
                       for of_distance in distances])
        self._put(model.name.encode() + b"\0")
        new_joints = [one for one in joints if one is not None and one not in self._address]
        for one in new_joints:
            self._write(one)
        if self._is_newer:
            self._write_list_of_materials(materials, same_list)
            for number, of_distance in enumerate(distances):
                self._write_set(f"{model.name}_lod{number}", of_distance, everything_in_one_list)
        else:
            self._write_surfaces(model.meshes, everything_in_one_list)
            self._write_list_of_materials(materials, same_list)

    @staticmethod
    def _seen_from_afar(mesh: Mesh) -> Mesh:
        """One triangle, somewhere else."""
        corners = [mesh.vertices[number] for number in mesh.triangles[0]]
        return Mesh([Vertex((x + 50.0, y, z), corner.normal, corner.uv, corner.weights)
                     for corner in corners for x, y, z in (corner.position,)], [(0, 1, 2)], mesh.material)

    def _write_set(self, name: str, meshes: Sequence[Mesh], everything_in_one_list: bool) -> None:
        self._take_memory(4, 4)                       # the place where the game keeps the set's address
        self._data += self._struct(self._form.surface_set, name=self.FOLLOWS, surfaces_part=self.FOLLOWS)
        self._put(name.encode() + b"\0")
        self._write_surfaces(meshes, everything_in_one_list)

    def _write_surfaces(self, meshes: Sequence[Mesh], everything_in_one_list: bool) -> None:
        surfaces = [self._surface_lists(mesh, everything_in_one_list) for mesh in meshes]
        new_lists = [one for _numbers, lists in surfaces for one in lists.values()
                     if one is not None and one not in self._address]
        self._put(b"".join(self._struct(self._form.surface, **numbers,
                                        **{f"{part}_part": self._pointer(one) for part, one in lists.items()})
                           for numbers, lists in surfaces), 4)
        for one in new_lists:
            self._write(one)

    def _write_list_of_materials(self, materials: List[Material], same_list: Optional[int]) -> None:
        if not same_list:
            self._address.setdefault(tuple(map(self._key, materials)), self._next_address(4))
            self._write_materials(materials)

    def _joint_lists(self, model: Model) -> List[Written]:
        bones = model.skeleton.bones
        hanging = [(number, bone) for number, bone in enumerate(bones) if bone.parent != Bone.NO_PARENT]
        at_rest = b"".join(self._numbers("8f", *bone.rotation.as_tuple(), *bone.position, 2.0) for bone in bones)
        return [Written("names", self._numbers(f"{len(bones)}H", *(self._names.index(bone.name) for bone in bones)), 2),
                Written("parents", bytes(number - bone.parent for number, bone in hanging), 1) if hanging else None,
                Written("turns", bytes(8 * len(hanging)), 2) if hanging else None,
                Written("places", bytes((12 if self._is_newer else 16) * len(hanging)), 4) if hanging else None,
                Written("kinds", bytes(len(bones)), 1),
                Written("at rest", at_rest, 4)]

    def _surface_lists(self, mesh: Mesh, everything_in_one_list: bool) -> Tuple[dict, Dict[str, Written]]:
        """The numbers in a surface's head, and its lists. Its corners are sorted by how many joints move them."""
        fewest = 1 if everything_in_one_list else 2
        order = sorted(range(len(mesh.vertices)), key=lambda number: self._sort_key(mesh.vertices[number], fewest))
        corners = [mesh.vertices[number] for number in order]
        new_numbers = {old: new for new, old in enumerate(order)}
        numbers = [new_numbers[corner] for triangle in mesh.triangles for corner in triangle]
        tied = [corner for corner in corners if len(corner.weights) >= fewest]
        in_groups = corners[len(tied):]
        joints = sorted({corner.weights[0][0] for corner in in_groups})
        groups = b"".join(self._numbers("4HI", 64 * joint, sum(c.weights[0][0] == joint for c in in_groups), 0, 0,
                                      self.FOLLOWS if place == 0 else self.NOTHING)
                          for place, joint in enumerate(joints))
        tree = Written("tree", self._numbers("6f4I", *[0.0] * 6, 2, self.FOLLOWS, 3, self.FOLLOWS), 4,
                       (Written("nodes", bytes(32), 16), Written("leaves", bytes(6), 2)))
        head = dict(corners=len(corners), triangles=len(mesh.triangles), groups=len(joints),
                    tied_corners=tuple(sum(len(corner.weights) == count for corner in tied) for count in range(1, 5)))
        return head, {
            "ties": Written("ties", b"".join(map(self._ties, tied)), 2) if tied else None,
            "corners": Written("corners", b"".join(map(self._corner, corners)), 16, block=self._corners),
            "groups": Written("groups", groups, 4, (tree,)) if groups else None,
            "triangles": Written("triangles", self._numbers(f"{len(numbers)}H", *numbers), 16, block=self._triangles)}

    @staticmethod
    def _sort_key(corner: Vertex, fewest: int) -> tuple:
        count = len(corner.weights)
        return (0, count, 0) if count >= fewest else (1, 0, corner.weights[0][0])

    def _ties(self, corner: Vertex) -> bytes:
        first, *others = corner.weights
        return self._numbers("H", 64 * first[0]) + b"".join(self._numbers("2H", 64 * joint, round(share * 65536))
                                                           for joint, share in others)

    def _corner(self, corner: Vertex) -> bytes:
        across, down = corner.uv
        return struct.pack("<4fI2e", *corner.position, 1.0, 0xFFFFFFFF, down, across) + bytes(
            round(127 * part + 127) for part in corner.normal) + b"\x3f\x7f\x7f\xfe\x3f"

    # Materials and pictures: a later one is meant by the address of the pointer to the first one.

    def _write_materials(self, materials: Sequence[Material]) -> None:
        self._write_pointers([(material, self._key(material)) for material in materials], 4, 0, b"",
                             self._write_material)

    def _write_material(self, material: Material) -> None:
        pictures = list(material.pictures.items())
        states = [self.ONLY_ITS_DEPTH, self.LIT[material.look, material.both_sides], self.AS_LINES]
        self._data += self._struct(self._form.material, name=self.FOLLOWS, state_of_each_way=self._ways(),
                                   pictures=len(pictures), constants=1, states=len(states),
                                   pictures_part=self.FOLLOWS if pictures else self.NOTHING,
                                   constants_part=self.FOLLOWS, states_part=self.FOLLOWS)
        self._put(material.name.encode() + b"\0")
        if pictures:
            things = [((use, name), ("picture", name)) for use, name in pictures]
            unused = self._form.picture_row.size - 12     # some games have a number between the kind and the pointer
            self._write_pointers(things, 12 + unused, 8 + unused, b"".join(
                self._numbers("I4BI", self._words.get(use, use), 97, 112, 11, self.KIND.get(use, 5), 0) + bytes(unused)
                for use, _name in pictures), self._write_picture)
        self._put(bytes(32), 16)
        self._put(b"".join(self._numbers("2I", state, 13) for state in states), 4)
        self._write_behind_material()

    def _write_behind_material(self) -> None:
        """Nothing in most games."""

    def _ways(self) -> tuple:
        """Which state each of the game's ways of drawing uses: two the depth only, many the lit one, most none."""
        count = int(self._form.material.fields["state_of_each_way"][1][:-1])
        return tuple((0, 0, 255, *[1] * 20, 2, *[255] * count)[:count])

    def _write_picture(self, picture: Tuple[str, str]) -> None:
        """Normal maps have their pixels here, the other pictures theirs in an archive."""
        use, name = picture
        pixels = b"\x22" * 100 if use == Material.NORMAL else b""
        self._data += self._struct(self._form.image, name=self.FOLLOWS,
                                   pixels_part=self.FOLLOWS_AND_IS_KEPT if pixels else self.NOTHING)
        self._put(name.encode() + b"\0")
        if pixels:
            self._take_memory(4, 4)                   # the place where the game keeps the pixels' address
            self._data += self._struct(self._form.pixel_head, pixel_bytes=len(pixels)) + pixels

    def _write_pointers(self, things: List[tuple], row_bytes: int, offset: int, rows: bytes, write) -> None:
        """Rows with a pointer each, then those things that weren't written before."""
        rows = bytearray(rows or bytes(row_bytes * len(things)))
        start = self._next_address(4)
        new = []
        for number, (thing, key) in enumerate(things):
            pointer = self._address.get(key, self.FOLLOWS)
            if pointer == self.FOLLOWS:
                self._address[key] = start + row_bytes * number + offset
                new.append(thing)
            struct.pack_into(self._form.byte_order + "I", rows, row_bytes * number + offset, pointer)
        self._put(bytes(rows), 4)
        for thing in new:
            write(thing)

    @staticmethod
    def _key(material: Material) -> tuple:
        return "material", material.name, tuple(sorted(material.pictures.items(), key=str))

    # The game's memory.

    def _pointer(self, one) -> int:
        return self.NOTHING if one is None else self._address.get(one, self.FOLLOWS)

    def _write(self, one: Written) -> None:
        address = self._put(one.data, one.multiple_of, one.block)
        self._address.setdefault(one, address)
        for behind in one.behind:
            self._write(behind)

    def _next_address(self, multiple_of: int, block: Optional[int] = None) -> int:
        block = self._lists if block is None else block
        place = self._memory[block] + -self._memory[block] % multiple_of
        return (block << self._address_bits | place) + 1

    def _take_memory(self, size: int, multiple_of: int, block: Optional[int] = None) -> int:
        """Returns the address of what the game puts there."""
        address = self._next_address(multiple_of, block)
        block = self._lists if block is None else block
        self._memory[block] += -self._memory[block] % multiple_of + size
        return address

    def _put(self, data: bytes, multiple_of: int = 1, block: Optional[int] = None) -> int:
        """Something that the game keeps in the memory that pointers point into. Returns its address."""
        self._data += data
        return self._take_memory(len(data), multiple_of, block)

    def _struct(self, layout: StructLayout, **values) -> bytes:
        """A value that is a list has the values of a row of smaller structures."""
        data = bytearray(layout.size)
        for name, value in values.items():
            if not layout.has(name):
                continue
            offset, numbers, *_count = layout.fields[name]
            if isinstance(value, list):
                for number, its_values in enumerate(value):
                    start = offset + number * numbers.size
                    for place, byte in enumerate(self._struct(numbers, **its_values)):
                        data[start + place] |= byte   # two fields may name the same bytes
            else:
                struct.pack_into(self._form.byte_order + numbers, data, offset,
                                 *(value if isinstance(value, tuple) else (value,)))
        return bytes(data)
