"""Reads xmodelparts/<bones>: the joints of a model."""
from __future__ import annotations

import math
from typing import List

from ...byte_stream import ByteStream
from ..rotation import Rotation
from ..skeleton import Bone, Skeleton
from .file_version import FileVersion


class BonesFile:
    """Reads xmodelparts/<bones>: the joints of a model."""
    # A turn is kept as three of its four numbers, each 32768 times too large. The fourth is never below 0.
    TURN_SCALE = 32768.0
    BOX_BYTES = 24                                    # the first game keeps a box around what each joint moves

    def __init__(self, data: bytes) -> None:
        stream = ByteStream(data, "an xmodelparts file")
        version = FileVersion.read(stream, "an xmodelparts file")
        hanging_count, root_count = stream.take("2H")
        bones: List[Bone] = [Bone("", Bone.NO_PARENT, (0.0, 0.0, 0.0), Rotation.none()) for _ in range(root_count)]
        for _ in range(hanging_count):
            parent = stream.number("B")
            place = stream.take("3f")
            bones.append(Bone("", parent, place, self.turn(*stream.take("3h"))))
        for bone in bones:
            bone.name = stream.text()
            if version == FileVersion.FIRST_GAME:
                stream.skip(self.BOX_BYTES)
        # Places and turns are those inside the parent.
        self.skeleton = Skeleton(bones)

    @classmethod
    def turn(cls, x: int, y: int, z: int) -> Rotation:
        x, y, z = (number / cls.TURN_SCALE for number in (x, y, z))
        return Rotation(x, y, z, math.sqrt(max(0.0, 1.0 - x * x - y * y - z * z)))

    @property
    def has_places(self) -> bool:
        """False when every joint is at 0, 0, 0 inside its parent, as in every first-person model."""
        return any(any(bone.position) for bone in self.skeleton.bones)
