"""Writes and reads the .c3arms file: a pair of first-person arms as Call of Duty 3 loads them.

All numbers are little-endian. The file is a header, then where the 36 joints are at rest, then the surfaces, each with
its corners and triangles behind it. docs/formats/camos_and_arms.md has the layout as a table; the game reads it in
recomp/src/game/gloves/arms_file.cpp."""
from __future__ import annotations

import re
import struct
import zlib
from typing import List, Optional

from ..byte_stream import ByteStream
from ..errors import ConversionError
from ..models.material import Material
from ..models.mesh import Vertex
from ..models.rotation import Vector
from .arm_joint import ArmJoint
from .arms import Arms, ArmsSurface
from .arms_limits import ArmsLimits


class ArmsFile:
    ENDING = ".c3arms"
    MAGIC, OLDER_MAGIC = b"C3ARMS2\0", b"C3ARMS1\0"
    # Magic, surfaces, corners, triangle corners, bytes and CRC-32 of all that follows the header, name.
    HEADER = struct.Struct("<8s5I36s")
    # 1 when the arms have this joint, else 0; its place.
    JOINT = struct.Struct("<I3f")
    # Its three pictures, how it is drawn, 1 when it has two sides, corners, triangles.
    SURFACE = struct.Struct("<64s64s64s4I")
    # Place, normal, uv, joints, shares.
    CORNER = struct.Struct("<3f3f2f4B4f")
    USES = (Material.COLOUR, Material.NORMAL, Material.SPECULAR)           # the order of a surface's pictures
    LOOKS = (Material.SOLID, Material.CUT_OUT, Material.SEE_THROUGH)       # a look's number is its place in here
    PICTURE_NAME = re.compile(r"[a-z0-9_]{1,63}")                          # a file name, never a path

    def write(self, arms: Arms) -> bytes:
        body = b"".join(self.JOINT.pack(place is not None, *(place or (0.0, 0.0, 0.0))) for place in arms.joints)
        body += b"".join(map(self._surface_bytes, arms.surfaces))
        header = self.HEADER.pack(self.MAGIC, len(arms.surfaces), arms.corner_count, 3 * arms.triangle_count,
                                  len(body), zlib.crc32(body) & 0xFFFFFFFF, self._plain(arms.name, 36))
        return header + body

    @staticmethod
    def _plain(text: str, field_bytes: int) -> bytes:
        """The text as a field holds it: printable ASCII, cut so that a 0 still fits behind it."""
        plain = "".join(letter if " " <= letter <= "~" else "_" for letter in text)
        return plain.encode("ascii")[:field_bytes - 1]

    def _surface_bytes(self, surface: ArmsSurface) -> bytes:
        material = surface.material
        pictures = [material.pictures.get(use, "").encode("ascii") for use in self.USES]
        data = bytearray(self.SURFACE.pack(*pictures, self.LOOKS.index(material.look), material.both_sides,
                                           len(surface.corners), len(surface.triangles)))
        for corner in surface.corners:
            spare = ArmsLimits.MOST_JOINTS_A_CORNER - len(corner.weights)
            joints = [joint for joint, _share in corner.weights] + [0] * spare
            shares = [share for _joint, share in corner.weights] + [0.0] * spare
            data += self.CORNER.pack(*corner.position, *corner.normal, *corner.uv, *joints, *shares)
        numbers = [corner for triangle in surface.triangles for corner in triangle]
        return bytes(data) + struct.pack(f"<{len(numbers)}H", *numbers)

    def read(self, data: bytes) -> Arms:
        """The arms in a file, by the same rules as the game: whatever this takes, the game takes."""
        if len(data) > ArmsLimits.LARGEST_FILE_BYTES:
            raise ConversionError(f"an arms file of {len(data)} bytes")
        if data[:8] == self.OLDER_MAGIC:
            raise ConversionError("an arms file of an older version of this tool; import the arms again")
        stream = ByteStream(data, "an arms file")
        magic, surfaces, corners, triangle_corners, body_bytes, checksum, name = self.HEADER.unpack(
            stream.bytes(self.HEADER.size))
        body = data[self.HEADER.size:]
        if magic != self.MAGIC or len(body) != body_bytes:
            raise ConversionError("not an arms file")
        if zlib.crc32(body) & 0xFFFFFFFF != checksum:
            raise ConversionError("a damaged arms file")
        if not 0 < surfaces <= ArmsLimits.MOST_SURFACES:
            raise ConversionError("an arms file with too many or too few parts")
        joints = [self._read_joint(stream) for _ in range(ArmJoint.COUNT)]
        arms = Arms(self._read_name(name), joints, [self._read_surface(stream, joints) for _ in range(surfaces)])
        if stream.at != len(data) or (arms.corner_count, 3 * arms.triangle_count) != (corners, triangle_corners):
            raise ConversionError("an arms file whose totals are wrong")
        return arms

    def _read_joint(self, stream: ByteStream) -> Optional[Vector]:
        is_there, *place = self.JOINT.unpack(stream.bytes(self.JOINT.size))
        if is_there > 1 or not self._within(place, ArmsLimits.LARGEST_PLACE):
            raise ConversionError("a joint out of place in an arms file")
        return tuple(place) if is_there else None

    def _read_surface(self, stream: ByteStream, joints: List[Optional[Vector]]) -> ArmsSurface:
        *names, look, both_sides, corners, triangles = self.SURFACE.unpack(stream.bytes(self.SURFACE.size))
        if not (0 < corners <= ArmsLimits.MOST_CORNERS_A_SURFACE and look < len(self.LOOKS) and both_sides <= 1
                and 0 < triangles <= ArmsLimits.MOST_TRIANGLES_A_SURFACE):
            raise ConversionError("a surface out of bounds in an arms file")
        pictures = {use: self._read_name(name) for use, name in zip(self.USES, names)}
        pictures = {use: name for use, name in pictures.items() if name}
        if not all(map(self.PICTURE_NAME.fullmatch, pictures.values())):
            raise ConversionError("a picture's name that isn't one in an arms file")
        found = [self._read_corner(stream, joints) for _ in range(corners)]
        numbers = stream.take(f"{3 * triangles}H")
        if max(numbers) >= corners:
            raise ConversionError("a triangle with a corner that isn't there in an arms file")
        return ArmsSurface(Material("", pictures, self.LOOKS[look], bool(both_sides)), found,
                           list(zip(numbers[0::3], numbers[1::3], numbers[2::3])))

    def _read_corner(self, stream: ByteStream, joints: List[Optional[Vector]]) -> Vertex:
        values = self.CORNER.unpack(stream.bytes(self.CORNER.size))
        place, normal, uv, tied_to, shares = values[0:3], values[3:6], values[6:8], values[8:12], values[12:16]
        if not (self._within(place, ArmsLimits.LARGEST_PLACE) and self._within(normal, 2.0)
                and self._within(uv, ArmsLimits.LARGEST_UV) and all(0.0 <= share <= 1.0002 for share in shares)):
            raise ConversionError("a corner out of place in an arms file")
        weights = [(joint, share) for joint, share in zip(tied_to, shares) if share > 0]
        if abs(sum(shares) - 1.0) > 0.002 or any(joint >= len(joints) or joints[joint] is None
                                                 for joint, _share in weights):
            raise ConversionError("a corner with wrong shares in an arms file")
        return Vertex(place, normal, uv, weights)

    @staticmethod
    def _read_name(field: bytes) -> str:
        name, end, _ = field.partition(b"\0")
        if not end or any(not 0x20 <= letter <= 0x7E for letter in name):
            raise ConversionError("a name that isn't one in an arms file")
        return name.decode("ascii")

    @staticmethod
    def _within(numbers, largest: float) -> bool:
        return all(abs(number) <= largest for number in numbers)      # False for a number that isn't one, too
