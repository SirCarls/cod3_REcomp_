"""Small made-up fast files of the Xbox 360's games. What they have in common with those for the PC is written by
TestFastFile; this adds what a console's have more: their pictures, and other ways to keep numbers."""
import struct
import zlib
from typing import Dict, List, NamedTuple, Tuple

from c3w.converters.models.material import Material
from c3w.converters.models.mesh import Vertex

from fast_file_test_files import TestFastFile
from xbox_texture_test_files import MadeUpTexture


class ChipFormat(NamedTuple):
    number: int
    block_bytes: int


class TestConsoleFile(TestFastFile):
    """Every picture is 64 x 64, normal maps in two channels. In the older games the pixels of normal maps stand with
    the picture and those of all others come late, at the end of the zone; a larger size is in a file of its own
    (larger_size). Modern Warfare 2 can keep a picture in imagefile1.pak, in sizes of 32, 64 and 128."""
    BLOCKS = {"Call of Duty 4": (7, 29, 4, 4, 4), "World at War": (7, 29, 4, 4, 4),
              "Modern Warfare 2": (6, 28, 3, 3, 3)}
    LATE_BLOCK, IN_MEMORY = 2, 4096
    COLOUR, TWO_CHANNELS = ChipFormat(18, 8), ChipFormat(49, 16)
    LANGUAGES = 0b101                                 # two of them, each with a list of its own
    SOMEWHERE_EARLIER = 0x80000101
    FLAT = 3                                          # the games' number for a picture that is no cube
    PART_SIDES = (32, 64, 128)

    def __init__(self, form, joint_names, words: Dict[str, int] = None, in_parts: Tuple[str, ...] = ()) -> None:
        """in_parts: the names of the pictures that Modern Warfare 2 keeps in imagefile1.pak."""
        super().__init__(form, joint_names, words)
        self._in_parts = in_parts
        self._late: List[bytes] = []                  # the pixels at the end of the zone
        self._parts: List[Tuple[int, int, int]] = []  # (file, start, end)
        self.pak = bytearray(b"PAK\0" * 4)            # imagefile1.pak
        self.textures: Dict[str, MadeUpTexture] = {}

    # The file as a whole.

    def zone(self) -> bytes:
        for pixels in self._late:
            self._memory[self.LATE_BLOCK] += -(-len(pixels) // self.IN_MEMORY) * self.IN_MEMORY
        whole = super().zone() + b"".join(self._late)
        for pixels in self._late:                     # so that the file can be made again
            self._memory[self.LATE_BLOCK] -= -(-len(pixels) // self.IN_MEMORY) * self.IN_MEMORY
        return whole

    def _rest_of_head(self) -> bytes:
        if not self._is_newer:
            return b""
        rows = b"".join(self._numbers("3I", *part) for part in self._parts)
        other_language = b"\x77" * len(rows)
        return self.DATE + self._numbers("2I", self.LANGUAGES, len(self._parts)) + rows + other_language + bytes(8)

    # What a console keeps in another way.

    def _corner(self, corner: Vertex) -> bytes:
        across, down = corner.uv
        (place,) = struct.unpack("<I", struct.pack("<2e", down, across))
        normal = sum((round(511 * part) & 1023) << shift for part, shift in zip(corner.normal, (0, 10, 20)))
        return self._numbers("4f4I", *corner.position, 1.0, 0xFFFFFFFF, place, normal, 511)

    def _write_picture(self, picture: Tuple[str, str]) -> None:
        use, name = picture
        kept = self.TWO_CHANNELS if use == Material.NORMAL else self.COLOUR
        if name not in self.textures:
            self.textures[name] = self.texture(name, kept, 64)
        texture = self.textures[name]
        if self._is_newer:
            self._write_with_its_chip_head(name, texture, kept)
        else:
            self._write_with_its_chip_head_behind(name, texture, kept, comes_late=use != Material.NORMAL)

    @classmethod
    def larger_size(cls, name: str) -> bytes:
        """The file "highmip/<name>.hi" of a colour picture."""
        return cls.texture(name, cls.COLOUR, 128).tiled()

    @staticmethod
    def texture(name: str, kept: ChipFormat, side: int) -> MadeUpTexture:
        return MadeUpTexture(side, side, 4, kept.block_bytes, first=sum(name.encode()))

    def add_picture_with_an_earlier_name(self) -> None:
        """Its name is that of an earlier thing, so there is only its address."""
        self._write_with_its_chip_head_behind("", self.texture("water", self.COLOUR, 64), self.COLOUR, comes_late=True)

    def _write_with_its_chip_head_behind(self, name: str, texture: MadeUpTexture, kept: ChipFormat,
                                         comes_late: bool) -> None:
        """The numbers for the chip are the only ones with the lowest byte first."""
        pixels, form = texture.tiled(), self._form
        width, height = texture.size
        self._data += self._struct(form.image, shape=self.FLAT, chip_part=self.FOLLOWS_AND_IS_KEPT,
                                   pixel_bytes=len(pixels), width=width, height=height, comes_late=int(comes_late),
                                   pixels_part=self.FOLLOWS, name=self.FOLLOWS if name else self.SOMEWHERE_EARLIER)
        self._put(name.encode() + b"\0" if name else b"")
        if comes_late:
            self._late.append(pixels)
        else:
            self._data += pixels
        self._take_memory(4, 4)                       # the place where the game keeps the chip head's address
        self._data += self._struct(form.chip_head, texture_part=self.FOLLOWS)
        words = [int.from_bytes(word.to_bytes(4, "little"), "big") for word in texture.words(kept.number)]
        self._put(self._struct(form.chip_texture, texture=tuple(words)), 4)

    def _write_with_its_chip_head(self, name: str, texture: MadeUpTexture, kept: ChipFormat) -> None:
        is_in_parts = name in self._in_parts
        pixels = b"" if is_in_parts else texture.tiled()
        width, height = texture.size
        self._data += self._struct(
            self._form.image, shape=self.FLAT, texture=tuple(texture.words(kept.number)), pixel_bytes=len(pixels),
            width=width, height=height, is_in_parts=int(is_in_parts), name=self.FOLLOWS,
            pixels_part=self.NOTHING if is_in_parts else self.FOLLOWS,
            larger=self._write_parts(name, kept) if is_in_parts else [])
        self._put(name.encode() + b"\0")
        self._data += pixels

    def _write_parts(self, name: str, kept: ChipFormat) -> List[dict]:
        """Each size into imagefile1.pak. The fourth part is empty. Returns what the picture says about them."""
        sizes, bytes_so_far = [], 0
        for side in self.PART_SIDES:
            pixels = self.texture(name, kept, side).tiled()
            bytes_so_far += len(pixels)
            packed = zlib.compress(pixels)
            self._parts.append((1, len(self.pak), len(self.pak) + len(packed)))
            self.pak += packed
            sizes.append(dict(width=side, height=side, levels_and_bytes=1 << 26 | bytes_so_far))
        self._parts.append((0, 0, 0))
        return sizes + [dict(width=0, height=0, levels_and_bytes=0)]

    def _write_behind_material(self) -> None:
        """In Modern Warfare 2 a material can name others that it lays over each other. _struct says there is one."""
        if self._is_newer:
            self._put(self._numbers("I", self.FOLLOWS), 4)
            self._put(b"mc/layer\0")

    def _struct(self, layout, **values) -> bytes:
        if layout is self._form.material and self._is_newer:
            values.update(layers=1, layers_part=self.FOLLOWS)
        return super()._struct(layout, **values)
