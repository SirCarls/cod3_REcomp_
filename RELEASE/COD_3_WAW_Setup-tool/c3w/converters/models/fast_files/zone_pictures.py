"""All pictures of a console's zone, and where their pixels are.

Pixels that come late lie at the end of the zone, one picture's behind the other's, in the order of the pictures. So
one can only be found when all of them are known. They are found like the models: by what they look like. (Checked on
2026-12-22 on the discs of Call of Duty 4 and World at War: together they fill the block they are for.)"""
from __future__ import annotations

import re
import struct
from typing import Dict, Iterator, List, Optional

from ...errors import ConversionError
from .file_head import PicturePart
from .model_walk import ModelWalk
from .zone import Zone
from .zone_picture import ZonePicture, ZonePictureReader
from .zone_pointer import ZonePointer


class ZonePictures:
    """All pictures of a console's zone, and where their pixels are."""
    SHAPES = (3, 4, 5)                # the games' numbers for a flat picture, a volume and a cube
    LATE_ONES_START_ON = 4096         # in the game's memory; in the file they lie without gaps
    PARTS_EACH = 4                    # of a picture that is kept outside of the zone
    # A mark for the name at the end of the picture's structure, then the name.
    NAME_FOLLOWS = re.compile(rb"\xff\xff\xff\xff[!-+\--~][ -~]{0,254}\0")
    # One of the shapes, then the mark for its chip's head: where the name was written earlier, this is what is left.
    STARTS_LIKE_ONE = re.compile(rb"\0\0\0[\3-\5]\xff\xff\xff[\xfe\xff]")
    # MW2 streaming images whose name is a pointer to an earlier string rather than 0xFFFFFFFF.
    STREAMED_IMAGE_TAIL = re.compile(rb"\x00\x01[\x00\x01]\x01\x00\x00\x00\x00")

    def __init__(self, zone: Zone) -> None:
        self._zone = zone
        self._reader = ZonePictureReader(zone.format)
        self._parts: Dict[str, List[PicturePart]] = {}
        self._by_name: Dict[str, ZonePicture] = {}
        self.note = ""                # why some can't be read, for the log
        for picture in self._with_places(list(self._found())):
            if picture.name:
                self._by_name.setdefault(picture.name.lower(), picture)

    def names(self) -> List[str]:
        return [picture.name for picture in self._by_name.values()]

    def named(self, name: str) -> Optional[ZonePicture]:
        return self._by_name.get(name.lower())

    def parts_of(self, picture: ZonePicture) -> List[PicturePart]:
        return self._parts.get(picture.name.lower(), [])

    def _found(self) -> Iterator[ZonePicture]:
        layout, zone, behind_the_last = self._zone.format.image, self._zone, 0
        data = zone.data
        data_len = len(data)
        struct_size = layout.size
        shape_off = layout.offset("shape")
        shape_is_byte = layout.fields["shape"][1] == "B"
        blocks = zone.format.blocks
        unpack_u32 = struct.Struct(zone.format.byte_order + "I").unpack_from
        for start in self._starts():
            if start < behind_the_last or start + struct_size > data_len:
                continue
            shape = data[start + shape_off] if shape_is_byte else unpack_u32(data, start + shape_off)[0]
            if shape not in self.SHAPES:
                continue
            walk = ModelWalk(zone.stream(start), blocks)
            try:
                if not self._is_one(layout.read(zone.stream(start))):
                    continue
                picture = self._reader.read(walk, needs_name=False)
            except ConversionError:
                continue
            if picture.head is not None:
                behind_the_last = walk.stream.at
                yield picture

    def _starts(self) -> List[int]:
        """Where a picture's structure may be, in the file's order."""
        layout, data = self._zone.format.image, self._zone.data
        name_off = layout.offset("name")
        starts = {match.start() - name_off for match in self.NAME_FOLLOWS.finditer(data)}
        if layout.has("chip_part"):
            shape_off = layout.offset("shape")
            starts.update([match.start() - shape_off for match in self.STARTS_LIKE_ONE.finditer(data)])
        elif layout.has("is_in_parts") and layout.has("larger"):
            # Include streaming images whose name reuses an earlier string pointer (not 0xFFFFFFFF).
            data_len = len(data)
            struct_size = layout.size
            shape_off = layout.offset("shape")
            pb_off = layout.offset("pixel_bytes")
            wh_off = layout.offset("width")
            larger_off = layout.offset("larger")
            block_count = self._zone.format.blocks.count
            unpack_wh = struct.Struct(self._zone.format.byte_order + "HH").unpack_from
            unpack_u32 = struct.Struct(self._zone.format.byte_order + "I").unpack_from
            unpack_larger = struct.Struct(self._zone.format.byte_order + "HHI").unpack_from
            extra = []
            for match in self.STREAMED_IMAGE_TAIL.finditer(data):
                st = match.start() - 68
                if st < 0 or st + struct_size > data_len or st in starts:
                    continue
                if data[st + shape_off] not in self.SHAPES:
                    continue
                if unpack_u32(data, st + pb_off)[0] != 0:
                    continue
                nm_ptr = unpack_u32(data, st + name_off)[0]
                if nm_ptr in (0, ZonePointer.NOTHING) or ((nm_ptr - 1) >> 28) >= block_count:
                    continue
                w, h = unpack_wh(data, st + wh_off)
                lw, lh, lb = unpack_larger(data, st + larger_off)
                if 0 < w <= 4096 and 0 < h <= 4096 and 0 < lw <= 4096 and 0 < lh <= 4096 and lb > 0:
                    extra.append(st)
            if extra:
                starts.update(extra)
        return sorted(start for start in starts if start >= 0)

    def _is_one(self, image) -> bool:
        return (image.shape in self.SHAPES and image.width > 0 and image.height > 0
                and image.name != ZonePointer.NOTHING
                and image.pixels_part in (ZonePointer.NOTHING, *ZonePointer.MARKS)
                and image.pixel_bytes <= ZonePictureReader.LARGEST_PIXELS
                and getattr(image, "comes_late", 0) in (0, 1) and getattr(image, "is_in_parts", 0) in (0, 1))

    def _with_places(self, pictures: List[ZonePicture]) -> Iterator[ZonePicture]:
        """The same, with the places of the pixels that come late, and with the parts that are elsewhere."""
        late = [picture for picture in pictures if picture.comes_late]
        at = len(self._zone.data) - sum(picture.pixel_bytes for picture in late)
        if late and not self._are_all(late):
            self.note = "the pictures at its end can't be told apart"
            at = None
        self._share_out_parts([picture for picture in pictures if picture.larger is not None])
        for picture in pictures:
            if not picture.comes_late:
                yield picture
            elif at is not None:
                yield picture._replace(pixels_at=at)
                at += picture.pixel_bytes

    def _are_all(self, late: List[ZonePicture]) -> bool:
        """Whether these are all pictures whose pixels come late: they fill their block of the game's memory."""
        unit = self.LATE_ONES_START_ON
        in_memory = sum(-(-picture.pixel_bytes // unit) * unit for picture in late)
        size = self._zone.block_sizes[self._zone.format.blocks.late]
        return -(-size // unit) * unit == in_memory

    def _share_out_parts(self, pictures: List[ZonePicture]) -> None:
        parts, each = self._zone.picture_parts, self.PARTS_EACH
        if not pictures:
            return
        group_count = len(parts) // each
        if len(parts) == each * len(pictures):
            for number, picture in enumerate(pictures):
                if picture.name:
                    self._parts.setdefault(picture.name.lower(), parts[each * number:each * (number + 1)])
            return
        # Some zones insert one contiguous block of external streaming entries between the zone's images.
        # Match by the exact per-image nonzero-slot signature from both ends; refuse if ambiguous.
        if len(parts) % each == 0 and group_count > len(pictures):
            gap = group_count - len(pictures)
            pic_sig = [sum(1 for item in picture.larger if item.width > 0) for picture in pictures]
            grp_sig = [sum(1 for part in parts[each * g:each * (g + 1)] if part.file_number)
                       for g in range(group_count)]
            prefix = 0
            while prefix < len(pictures) and pic_sig[prefix] == grp_sig[prefix]:
                prefix += 1
            suffix = 0
            while (suffix < len(pictures) - prefix
                   and pic_sig[len(pictures) - 1 - suffix] == grp_sig[group_count - 1 - suffix]):
                suffix += 1
            if prefix + suffix >= len(pictures):
                split = prefix
                for number in range(split):
                    pic = pictures[number]
                    if pic.name:
                        self._parts.setdefault(pic.name.lower(), parts[each * number:each * (number + 1)])
                for number in range(split, len(pictures)):
                    pic = pictures[number]
                    g = number + gap
                    if pic.name:
                        self._parts.setdefault(pic.name.lower(), parts[each * g:each * (g + 1)])
                return
        self.note = "its pictures' parts can't be told apart"
