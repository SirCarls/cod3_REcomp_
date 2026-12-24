"""What stands before the packed part of a fast file. It differs from game to game; tables/fast_files.json names the
kind ("head")."""
from __future__ import annotations

from typing import Dict, List, NamedTuple, Type

from ...byte_stream import ByteStream


class PicturePart(NamedTuple):
    """Where a part of a picture's pixels is kept, packed with zlib, outside of the zone."""
    file_number: int                  # 0: in the fast file itself, else in imagefile<number>.pak
    start: int
    end: int


class FileHead:
    """The magic and the version. Nothing else: the packed part follows."""
    BYTES = 12
    # Whether every file with the magic of a signed one has a signature. In the older games not all of them do.
    SIGNED_IS_SIGNED = False

    @classmethod
    def packed_from(cls, stream: ByteStream) -> int:
        """Where the packed part starts. stream: over the file, or over a part of it that holds the whole head."""
        return cls.BYTES

    @classmethod
    def picture_parts(cls, stream: ByteStream) -> List[PicturePart]:
        """The parts of the pictures that this file keeps elsewhere, in the order of the pictures in the zone."""
        return []


class HeadWithDate(FileHead):
    """Goes on with a byte without a meaning here and the time the file was made."""
    BYTES = 21
    SIGNED_IS_SIGNED = True


class HeadWithPictureParts(HeadWithDate):
    """Goes on with the languages the file is for, how many parts of pictures it needs, a list of these parts for each
    language, and two sizes. So does Modern Warfare 2 on the Xbox 360."""
    LANGUAGES = 15                    # the bits that stand for one
    PART, PART_BYTES = "3I", 12
    SIZES_BYTES = 8

    @classmethod
    def packed_from(cls, stream: ByteStream) -> int:
        languages, parts = cls._languages(stream), stream.number("I")
        return stream.at + languages * parts * cls.PART_BYTES + cls.SIZES_BYTES

    @classmethod
    def picture_parts(cls, stream: ByteStream) -> List[PicturePart]:
        languages, parts = cls._languages(stream), stream.number("I")
        return [PicturePart(*stream.take(cls.PART)) for _ in range(parts if languages else 0)]

    @classmethod
    def _languages(cls, stream: ByteStream) -> int:
        stream.at = cls.BYTES
        return bin(stream.number("I") & (1 << cls.LANGUAGES) - 1).count("1")


class FileHeads:
    """The kinds of heads by the words that tables/fast_files.json has for them."""
    KINDS: Dict[str, Type[FileHead]] = {
        "version": FileHead, "version, date": HeadWithDate, "version, date, picture parts": HeadWithPictureParts}
