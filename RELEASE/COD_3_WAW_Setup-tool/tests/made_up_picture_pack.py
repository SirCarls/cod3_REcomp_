"""Small picture packs (.ipak) of our own, laid out like Black Ops II's."""
import struct
from pathlib import Path
from typing import Dict, List, Tuple, Union

from c3w.converters.pictures.packs.picture_pack import PicturePack

Part = Tuple[int, bytes]                              # (its kind, its bytes as they stand in the pack)


class MadeUpPicturePack:
    BLOCK = 128

    @classmethod
    def file(cls, pictures: Dict[str, Union[bytes, List[List[Part]]]], version: int = PicturePack.VERSION) -> bytes:
        """pictures: name to the bytes of its file, or to the parts of each of its blocks."""
        data, rows = bytearray(), []
        for name, content in pictures.items():
            blocks = [[(PicturePack.AS_IT_IS, content)]] if isinstance(content, bytes) else content
            packed = cls._blocks(blocks)
            rows.append(struct.pack("<4I", 7, PicturePack.number_of(name), len(data), len(packed)))
            data += packed + bytes(-len(packed) % cls.BLOCK)
        listed = b"".join(rows)
        data_start = 16 + 2 * 16 + len(listed)
        head = struct.pack("<4s3I", b"KAPI", version, data_start + len(data), 2)
        sections = (struct.pack("<4I", PicturePack.LIST, 48, len(listed), len(rows))
                    + struct.pack("<4I", PicturePack.DATA, data_start, len(data), len(rows)))
        return head + sections + listed + bytes(data)

    @classmethod
    def write(cls, path: Path, pictures: Dict[str, Union[bytes, List[List[Part]]]]) -> None:
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(cls.file(pictures))

    @classmethod
    def _blocks(cls, blocks: List[List[Part]]) -> bytes:
        """Each part of the packed kind is taken to be the text of the test, 250 bytes."""
        out, length = bytearray(), 0
        for parts in blocks:
            out += bytes(-len(out) % cls.BLOCK)
            sizes = [kind << 24 | len(data) for kind, data in parts]
            out += struct.pack("<32I", len(parts) << 24 | length, *sizes, *[0] * (31 - len(sizes)))
            for kind, data in parts:
                out += data
                length += {PicturePack.AS_IT_IS: len(data), PicturePack.PACKED: PackedText.LENGTH}.get(kind, 0)
        return bytes(out)


class PackedText:
    """A text of our own and what an LZO program made of it, so that our unpacker isn't only tried on itself."""
    LENGTH = 250
    PACKED = ("A^;x%2Pa1XaFe##0ykfWuLEZR{2v4X1qBHP21x?|fdT<-0|E&G14RM^0R{zG00yN600ahg2LeU{0|0&oM+FH323Q4w2LW9H0tf|J"
              "1_W6F1#}3!29^#0AD9MV0t9IT1*i&H4gd%ShzEfJ18f6a2b2ye!UFssNEUPllny7j0&Eq42Pm)tZ4Ll*2)qWA4iNwV")

    @staticmethod
    def text() -> bytes:
        words = [bytes((i * i * 7 + j * 31 + i * j) & 255 for j in range(2 + i % 7)) for i in range(12)]
        return b"".join(words[i * i % 12][:2 + i % 5] + bytes([i % 7]) for i in range(60))
