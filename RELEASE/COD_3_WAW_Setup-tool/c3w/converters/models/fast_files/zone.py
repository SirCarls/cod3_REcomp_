"""One unpacked fast file: a head, the names it uses for joints, then everything a level needs, one thing behind the
other and without a list of places. Reading all of it would take the layout of every kind of thing in the game, so
this finds the models by what they look like and reads each from there."""
from __future__ import annotations

import re
import struct
from typing import Iterator, List, NamedTuple, Optional, Sequence

from ...byte_stream import ByteStream
from ...errors import ConversionError
from .file_head import PicturePart
from .zone_format import ZoneFormat
from .zone_pointer import ZonePointer


class ZoneModel(NamedTuple):
    """Where a model starts in its zone."""
    name: str
    at: int


class Zone:
    """The content of one level file, and where its models are."""
    MOST_STRINGS = 200_000

    def __init__(self, data: bytes, form: ZoneFormat, picture_parts: Sequence[PicturePart] = ()) -> None:
        """picture_parts: see FastFile."""
        self.data = data
        self.format = form
        self.picture_parts = picture_parts
        stream = self.stream(0)
        stream.skip(2 * form.pointer_bytes)           # the zone's size here and in memory
        self.block_sizes = stream.take(form.pointer * form.blocks.count)
        self.joint_names: List[Optional[str]] = self._strings(stream, form)

    def stream(self, start: int) -> ByteStream:
        return ByteStream(self.data, "a fast file", start, self.format.byte_order)

    @classmethod
    def _strings(cls, stream: ByteStream, form: ZoneFormat) -> List[Optional[str]]:
        count, strings, _things, _list = stream.take("2" + form.pointer + "2" + form.pointer)
        if not count:
            return []
        if count > cls.MOST_STRINGS or not ZonePointer.follows(strings):
            raise ConversionError("a fast file without its list of names")
        pointers = stream.take(f"{count}{form.pointer}")
        return [stream.text() if ZonePointer.follows(pointer) else None for pointer in pointers]

    def models(self) -> Iterator[ZoneModel]:
        """Every model. A model is a structure whose name follows right behind it."""
        head = self.format.model
        # A mark for the name, then three counts that are never 0 (joints, roots, surfaces), the rest, the name.
        # The mark is spelled out, byte for byte: Python then looks for it many times quicker than for "\xff{4}", and
        # a game unpacks to gigabytes of this.
        looks_like_one = re.compile(rb"\xff" * self.format.pointer_bytes + rb"(?=[^\0]{3}.{%d}([!-+\--~][!-~]{0,126})\0)"
                                    % (head.size - self.format.pointer_bytes - 3), re.DOTALL)
        for match in looks_like_one.finditer(self.data):
            if self._is_model(head.read(self.stream(match.start()))):
                yield ZoneModel(match.group(1).decode("ascii"), match.start())

    def _is_model(self, head) -> bool:
        count, first = head.near_surfaces
        names, *of_hanging, kinds, at_rest = head.joint_parts
        hanging = head.joints - head.roots
        return (hanging >= 0 and 1 <= count and first + count <= head.surfaces
                and all(self._can_be_pointer(pointer) for pointer in (names, kinds, at_rest, head.materials_part))
                and all(self._can_be_pointer(pointer) if hanging else pointer == ZonePointer.NOTHING
                        for pointer in of_hanging))

    def _can_be_pointer(self, pointer: int) -> bool:
        lists = self.format.blocks.lists
        return (ZonePointer.follows(pointer)
                or 0 <= self.format.blocks.address(pointer, lists) < self.block_sizes[lists])
