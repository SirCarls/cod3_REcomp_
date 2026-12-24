"""Reads xanim/<animation>, as far as it says where the joints are when it starts."""
from __future__ import annotations

from typing import Dict

from ...byte_stream import ByteStream
from ...errors import ConversionError
from ..rotation import Vector


class AnimationFile:
    """Reads xanim/<animation>, as far as it says where the joints are when it starts."""
    VERSION = 14                                      # in all three games
    MOVES_THE_WHOLE_MODEL = 2                         # a flag; first-person animations don't have it
    MOST_FRAMES_FOR_A_BYTE = 256                      # longer ones number their frames with two bytes

    def __init__(self, data: bytes) -> None:
        self._stream = stream = ByteStream(data, "an xanim file")
        version, self._frame_count, joint_count, flags, _frames_a_second = stream.take("3HBH")
        if version != self.VERSION:
            raise ConversionError(f"an xanim file of version {version}")
        if flags & self.MOVES_THE_WHOLE_MODEL or not joint_count:
            raise ConversionError("not a first-person animation")
        bit_bytes = (joint_count + 7) // 8            # one bit a joint
        stream.skip(bit_bytes)                        # which turns are kept with the other sign
        flat = stream.take(f"{bit_bytes}B")           # which joints only turn like a hinge: one number, not three
        names = [stream.text() for _ in range(joint_count)]
        # joint -> where it is inside its parent. A joint the animation doesn't move isn't in it.
        self.places: Dict[str, Vector] = {}
        for number, name in enumerate(names):
            self._skip_turns("h" if flat[number // 8] >> number % 8 & 1 else "3h")
            place = self._first_place()
            if place is not None:
                self.places[name.lower()] = place

    def _skip_turns(self, layout: str) -> None:
        for _ in range(self._key_count()):
            self._stream.take(layout)

    def _first_place(self):
        places = [self._stream.take("3f") for _ in range(self._key_count())]
        return places[0] if places else None

    def _key_count(self) -> int:
        """How many keys follow. The frames they belong to come first, unless there is one for every frame or only
        one at all."""
        count = self._stream.number("H")
        if 1 < count < self._frame_count:
            self._stream.skip(count * (1 if self._frame_count <= self.MOST_FRAMES_FOR_A_BYTE else 2))
        return count
