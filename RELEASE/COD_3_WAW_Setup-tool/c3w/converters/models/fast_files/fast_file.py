"""Opens a fast file (.ff): a short head, then one zlib stream with everything a level needs (its "zone")."""
from __future__ import annotations

import struct
import zlib
from typing import Dict, List, Optional, Type, Union

from ...byte_stream import ByteStream
from ...errors import ConversionError
from ...wording import Wording
from .file_head import FileHead, PicturePart
from .signed_blocks import SignedBlocks
from .zone import Zone
from .zone_format import ZoneFormat, ZoneFormats


class FastFile:
    """Opens a fast file (.ff): a short head, then one zlib stream with everything a level needs."""
    ENDING = ".ff"
    MAGIC, SIGNED_MAGIC = b"IWffu100", b"IWff0100"
    HEAD_BYTES = FileHead.BYTES
    PEEK_BYTES = 4096                 # enough to see whether the rest is packed the way this tool can unpack
    LARGEST_ZONE_BYTES = 1 << 30      # the largest seen unpacks to 200 MB

    def __init__(self, data: bytes, form: ZoneFormat) -> None:
        """form: how files with this head are laid out (FormatFinder)."""
        unpacker = zlib.decompressobj()
        stream = ByteStream(data, "a fast file's head", byte_order=form.byte_order)
        self.picture_parts: List[PicturePart] = form.file_head.picture_parts(stream)
        try:
            self.zone = unpacker.decompress(self._packed(data, form.file_head, stream), self.LARGEST_ZONE_BYTES)
        except zlib.error as error:
            raise ConversionError(f"a damaged fast file ({error})") from None
        if not unpacker.eof:
            raise ConversionError("a fast file that is cut short" if len(self.zone) < self.LARGEST_ZONE_BYTES
                                  else "a fast file that unpacks to more than 1 GB")

    @classmethod
    def _packed(cls, data: bytes, head: Type[FileHead], stream: ByteStream) -> Union[bytes, memoryview]:
        """The zone as the file has it."""
        behind_the_head = memoryview(data)[head.packed_from(stream):]
        is_signed = data.startswith(cls.SIGNED_MAGIC) and (
            head.SIGNED_IS_SIGNED or SignedBlocks.start_with(behind_the_head))
        return SignedBlocks.content(behind_the_head) if is_signed else behind_the_head

    @classmethod
    def open(cls, data: bytes, form: ZoneFormat) -> Zone:
        file = cls(data, form)
        return Zone(file.zone, form, file.picture_parts)

    # What the first bytes tell.

    @classmethod
    def kind_of(cls, head: bytes) -> bytes:
        """The same for all files of one edition of a game."""
        return head[:cls.HEAD_BYTES]

    @classmethod
    def version_of(cls, head: bytes) -> bytes:
        """The number behind the magic. In which order its bytes are only shows when the layout is known."""
        return head[cls.HEAD_BYTES - 4:cls.HEAD_BYTES]

    @classmethod
    def known_format(cls, head: bytes) -> Optional[ZoneFormat]:
        """The layout that the head names; None when it names none this tool knows."""
        return ZoneFormats.with_version(cls.version_of(head)) if cls._has_a_known_magic(head) else None

    @classmethod
    def _has_a_known_magic(cls, head: bytes) -> bool:
        return len(head) >= cls.HEAD_BYTES and head.startswith((cls.MAGIC, cls.SIGNED_MAGIC))

    @classmethod
    def may_be_opened(cls, head: bytes) -> bool:
        """Whether something that zlib can unpack starts behind the head. head: PEEK_BYTES of the file."""
        return any(cls._starts_well(head, form) for form in ZoneFormats.all())

    @classmethod
    def _starts_well(cls, head: bytes, form: ZoneFormat) -> bool:
        try:
            start = form.file_head.packed_from(ByteStream(head, "a fast file's head", byte_order=form.byte_order))
        except ConversionError:
            return False
        if start >= len(head):
            return False                              # so long a head is one of the known games' only
        if SignedBlocks.start_with(head[start:]):
            return head.startswith(cls.SIGNED_MAGIC)
        try:
            return bool(zlib.decompressobj().decompress(head[start:]))
        except zlib.error:
            return False

    @classmethod
    def why_not_opened(cls, head: bytes) -> str:
        """For the player."""
        if not cls._has_a_known_magic(head):
            return ("a fast file of a game whose files this tool can't open; export its models with a model exporter "
                    "and pick the exported files")
        # The highest byte of so small a number is 0, and that tells which end it starts at.
        number = min(struct.unpack(order, cls.version_of(head))[0] for order in ("<I", ">I"))
        return (f"a fast file of another game or another console (version {number}); this tool opens those of "
                f"{cls._games_read()}. Export the models with a model exporter and pick the exported files")

    @staticmethod
    def _games_read() -> str:
        """"Black Ops and Modern Warfare 3 for the PC, and World at War for the Xbox 360" """
        by_system: Dict[str, List[str]] = {}
        for form in ZoneFormats.all():
            by_system.setdefault(form.system, []).append(form.game)
        return ", and ".join(f"{Wording.listed(games)} for the {system}" for system, games in by_system.items())
