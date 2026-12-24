"""A picture that is kept in a console's fast file, as if it were a file of its own."""
from __future__ import annotations

import posixpath
import zlib
from typing import Callable, List, Optional, Sequence

from ...errors import ConversionError
from ...pictures.frame_sequence import FrameSequence
from ...pictures.picture import Picture
from ...pictures.xbox_360.texture_head import TextureHead
from ...pictures.xbox_360.xbox_360_picture import Xbox360Picture
from ...sources.source_file import SourceFile
from .file_head import PicturePart
from .open_zones import OpenZones
from .zone_picture import LargerSize, ZonePicture

FindBeside = Callable[[SourceFile, str], Optional[SourceFile]]        # a file of the same game, by its name


class ConsolePicture(SourceFile):
    """The largest size of it that can be found. Call of Duty 4 and World at War keep a picture's largest size in a
    file of its own, "highmip/<name>.hi"; Modern Warfare 2 keeps the sizes in parts of "imagefile<number>.pak"."""
    FOLDER = "images"                 # as the same game for the PC has it, so that it is found the same way
    LARGEST_ENDING, PARTS_FILE = ".hi", "imagefile{}.pak"
    IS_A_PART = ("imagefile", ".pak")
    is_picture = True

    def __init__(self, file: SourceFile, picture: ZonePicture, parts: Sequence[PicturePart], zones: OpenZones,
                 find_beside: FindBeside) -> None:
        """file: the fast file. parts: where the sizes that are outside of it are, one for each of picture.larger."""
        super().__init__(posixpath.join(file.game_folder, self.FOLDER, picture.name), picture.pixel_bytes, lambda: b"")
        self.picked, self.pack, self.pack_title, self.place = file.picked, file.pack, file.pack_title, file.place
        self.archive = file.path
        self._file = file
        self._picture = picture
        self._parts = parts
        self._zones = zones
        self._find_beside = find_beside

    @classmethod
    def may_be_in(cls, path: str) -> bool:
        """The files that hold the larger sizes, by their path in small letters."""
        name = posixpath.basename(path)
        start, ending = cls.IS_A_PART
        return path.endswith(cls.LARGEST_ENDING) or (name.startswith(start) and name.endswith(ending))

    def read_frames(self, picture_reader) -> FrameSequence:
        reader = Xbox360Picture(picture_reader.takes_normal_maps)
        ways = [self._from_a_file_of_its_own, self._from_its_parts, self._from_the_zone]
        why_not: List[str] = []
        for way in ways:
            try:
                picture = way(reader)
            except ConversionError as error:
                why_not.append(str(error))
                continue
            if picture is not None:
                if why_not:
                    picture.note = f"a smaller size of it is used ({'; '.join(why_not)})"
                return FrameSequence.still(picture)
        raise ConversionError(why_not[-1] if why_not else "its pixels are not in the fast file")

    def _from_a_file_of_its_own(self, reader: Xbox360Picture) -> Optional[Picture]:
        """The game takes it for a level twice as wide and as high as the one in the zone."""
        file = self._find_beside(self, self._picture.name + self.LARGEST_ENDING)
        if file is None or self._picture.larger is not None:
            return None
        head = self._picture.head
        return reader.read(head._replace(width=2 * head.width, height=2 * head.height, pitch=2 * head.pitch,
                                         small_levels_are_packed=False), file.read())

    def _from_its_parts(self, reader: Xbox360Picture) -> Optional[Picture]:
        if self._picture.larger is None:
            return None
        if not self._parts:
            raise ConversionError("where its parts are is not known")
        why_not = ["it has no parts"]
        smaller = [0] + [size.bytes_so_far for size in self._picture.larger]
        for size, before, part in reversed(list(zip(self._picture.larger, smaller, self._parts))):
            if not size.bytes_so_far or not size.width or not size.height:
                continue
            try:
                return reader.read(self._head_for(size), self._pixels_of(part, size.bytes_so_far - before))
            except ConversionError as error:
                why_not.append(str(error))
        raise ConversionError(why_not[-1])

    def _head_for(self, size: LargerSize) -> TextureHead:
        head = self._picture.head
        return head._replace(width=size.width, height=size.height,
                             pitch=Xbox360Picture.pitch_of(head.format, size.width))

    def _pixels_of(self, part: PicturePart, size: int) -> bytes:
        name = self.PARTS_FILE.format(part.file_number)
        file = self._find_beside(self, name) if part.file_number else self._file
        if file is None:
            raise ConversionError(f"{name}, which has its pixels, is missing: pick the whole disc")
        if size <= 0 or part.end <= part.start:
            raise ConversionError("a part of it is empty")
        unpacker = zlib.decompressobj()
        # Packed, the pixels are never much longer than unpacked; a damaged file may say the part ends far away.
        packed = min(part.end - part.start, size + size // 16 + 4096)
        try:
            pixels = unpacker.decompress(file.read_part(part.start, packed), size)
        except zlib.error as error:
            raise ConversionError(f"damaged in {file.name} ({error})") from None
        if len(pixels) != size:
            raise ConversionError(f"cut short in {file.name}")
        return pixels

    def _from_the_zone(self, reader: Xbox360Picture) -> Optional[Picture]:
        picture = self._picture
        if picture.pixels_at is None:
            return None
        pixels = self._zones.open(self._file).data[picture.pixels_at:picture.pixels_at + picture.pixel_bytes]
        return reader.read(picture.head, pixels)
