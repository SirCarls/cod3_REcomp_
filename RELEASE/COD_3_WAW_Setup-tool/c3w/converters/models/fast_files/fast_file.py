"""Opens a fast file (.ff): a short head, then one zlib stream with everything a level needs (its "zone")."""
from __future__ import annotations

import struct
import zlib
from typing import Union

from ...errors import ConversionError
from .signed_blocks import SignedBlocks
from .zone_format import FORMATS, ZoneFormat


class FastFile:
    ENDING = ".ff"
    MAGIC, SIGNED_MAGIC = b"IWffu100", b"IWff0100"
    HEAD_BYTES = 12
    DATE_BYTES = 9                    # a byte without a meaning, then the time
    LARGEST_ZONE_BYTES = 1 << 30      # the largest seen unpacks to 200 MB

    def __init__(self, data: bytes) -> None:
        self.format = self.format_of(data)
        unpacker = zlib.decompressobj()
        try:
            self.zone = unpacker.decompress(self._packed(data), self.LARGEST_ZONE_BYTES)
        except zlib.error as error:
            raise ConversionError(f"a damaged fast file ({error})") from None
        if not unpacker.eof:
            raise ConversionError("a fast file that is cut short" if len(self.zone) < self.LARGEST_ZONE_BYTES
                                  else "a fast file that unpacks to more than 1 GB")

    def _packed(self, data: bytes) -> Union[bytes, memoryview]:
        """The zone as the file has it."""
        behind_the_head = memoryview(data)[self.HEAD_BYTES + self.DATE_BYTES * self.format.has_a_date:]
        is_signed = self.format.has_a_date and data.startswith(self.SIGNED_MAGIC)
        return SignedBlocks.content(behind_the_head) if is_signed else behind_the_head

    @classmethod
    def format_of(cls, head: bytes) -> ZoneFormat:
        """Which game's file it is, from its first HEAD_BYTES bytes."""
        if len(head) < cls.HEAD_BYTES or head[:8] not in (cls.MAGIC, cls.SIGNED_MAGIC):
            raise ConversionError("a fast file of a game whose files this tool can't open; export its models with a "
                                  "model exporter and pick the exported files")
        version = struct.unpack_from("<I", head, 8)[0]
        if version not in FORMATS:
            *most, last = (one.game for one in FORMATS.values())
            raise ConversionError(f"a fast file of another game or a console (version {version}); this tool opens "
                                  f"those of {', '.join(most)} and {last} for the PC. Export the models with a model "
                                  "exporter and pick the exported files")
        return FORMATS[version]
