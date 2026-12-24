"""Unpacking block-compressed pictures, two-channel normal maps, putting a normal map the way the game has it, and
telling specular maps that hold no colour."""
import struct
import unittest

from c3w.converters.errors import ConversionError
from c3w.converters.pictures import pixel_format
from c3w.converters.pictures.normal_map import NormalMap
from c3w.converters.pictures.number_block import NumberBlock
from c3w.converters.pictures.picture import Picture
from c3w.converters.pictures.plain_copy import PlainCopy
from c3w.converters.pictures.readers.picture_reader import PictureReader
from c3w.converters.pictures.shine_map import ShineMap

from converter_test_files import TestDds, TestIwi, TestPixels


class TestBlock:
    """Blocks whose pixels are easy to tell: the first pixel gets the first end value, the others the second."""

    @staticmethod
    def of_numbers(first: int, others: int) -> bytes:
        # Choice 0 is the first end value, 1 the second; 3 bits a pixel.
        return bytes((first, others)) + sum(1 << 3 * pixel for pixel in range(1, 16)).to_bytes(6, "little")

    @staticmethod
    def of_colours(first: tuple, others: tuple) -> bytes:
        packed = [red >> 3 << 11 | green >> 2 << 5 | blue >> 3 for red, green, blue in (first, others)]
        return struct.pack("<HHI", *packed, sum(1 << 2 * pixel for pixel in range(1, 16)))


RED, BLUE = (255, 0, 0), (0, 0, 255)


class PlainCopyTest(unittest.TestCase):
    def test_numbers_between_the_ends(self):
        every_choice = sum(choice << 3 * choice for choice in range(8)).to_bytes(6, "little")
        self.assertEqual(NumberBlock.numbers(bytes((210, 0)) + every_choice)[:8], [210, 0, 180, 150, 120, 90, 60, 30])
        self.assertEqual(NumberBlock.numbers(bytes((0, 210)) + every_choice)[:8], [0, 210, 42, 84, 126, 168, 0, 255])

    def test_blocks_of_every_kind(self):
        colours = TestBlock.of_colours(RED, BLUE)
        for stored, block, first, others in (
                (pixel_format.BC1, colours, (*RED, 255), (*BLUE, 255)),
                (pixel_format.BC2, b"\x3f" + b"\xff" * 7 + colours, (*RED, 255), (*BLUE, 255)),
                (pixel_format.BC3, TestBlock.of_numbers(40, 90) + colours, (*RED, 40), (*BLUE, 90))):
            pixels = PlainCopy.of(Picture(stored, 4, 4, [block]))
            self.assertEqual((tuple(pixels[:4]), tuple(pixels[8:12])), (first, others), stored)
        picture = Picture(pixel_format.BC2, 4, 4, [b"\x3f" * 8 + colours])
        self.assertEqual(PlainCopy.of(picture)[3:8:4], bytes((255, 51)))

    def test_a_picture_that_ends_inside_its_blocks(self):
        blocks = b"".join(TestBlock.of_colours(colour, colour) for colour in (RED, BLUE, BLUE, RED))
        pixels = PlainCopy.of(Picture(pixel_format.BC1, 6, 5, [blocks]))
        self.assertEqual(len(pixels), 6 * 5 * 4)
        rows = [pixels[24 * row:24 * row + 24] for row in range(5)]
        red, blue = bytes((*RED, 255)), bytes((*BLUE, 255))
        self.assertEqual(rows, [red * 4 + blue * 2] * 4 + [blue * 4 + red * 2])

    def test_plain_pixels_stay_what_they_are(self):
        rgba = TestPixels.rgba(8, 4)
        self.assertEqual(PlainCopy.of(Picture(pixel_format.RGBA8, 8, 4, [rgba])), rgba)


class TwoChannelNormalMapTest(unittest.TestCase):
    BLOCK = TestBlock.of_numbers(10, 20) + TestBlock.of_numbers(30, 40)        # to the right, then down

    def files(self):
        return (TestDds.four_cc(b"ATI2", 4, 4, [self.BLOCK]), TestDds.extra_header(83, 4, 4, [self.BLOCK]),
                TestIwi.file(8, 14, 4, 4, [self.BLOCK]))

    def test_is_unpacked_when_a_normal_map_is_wanted(self):
        for data in self.files():
            picture = PictureReader(normal_maps=True).read(data)
            self.assertIs(picture.pixel_format, pixel_format.RGBA8)
            self.assertEqual(picture.levels[0][:8], bytes((10, 30, 255, 255, 20, 40, 255, 255)))
            turned = NormalMap.as_the_games_keep_it(picture)
            self.assertEqual(turned.levels[0][:8], bytes((10, 30, 255, 10, 20, 40, 255, 20)))

    def test_is_refused_as_a_colour_picture(self):
        for data in self.files():
            with self.assertRaisesRegex(ConversionError, "normal map"):
                PictureReader().read(data)


class NormalMapTest(unittest.TestCase):
    COLOURS = TestBlock.of_colours((248, 128, 0), (8, 64, 0))

    def test_the_games_own_are_not_touched(self):
        for stored, block in ((pixel_format.BC3, TestBlock.of_numbers(128, 90) + self.COLOURS),
                              (pixel_format.BC2, b"\x77" * 8 + self.COLOURS),
                              (pixel_format.RGBA8, bytes((255, 128, 0, 127)) * 16)):
            picture = Picture(stored, 4, 4, [block])
            self.assertIs(NormalMap.as_the_games_keep_it(picture), picture, stored)

    def test_a_full_alpha_gets_what_red_has(self):
        for stored, block in ((pixel_format.BC1, self.COLOURS), (pixel_format.BC2, b"\xff" * 8 + self.COLOURS),
                              (pixel_format.BC3, bytes((255, 255)) + bytes(6) + self.COLOURS),
                              (pixel_format.BC3, bytes((0, 255)) + b"\xff" * 6 + self.COLOURS)):
            turned = NormalMap.as_the_games_keep_it(Picture(stored, 4, 4, [block]))
            self.assertIs(turned.pixel_format, pixel_format.RGBA8)
            pixels = turned.levels[0]
            self.assertEqual(pixels[3::4], pixels[0::4], stored)
            self.assertEqual((pixels[0], pixels[4]), (255, 8), stored)

    def test_every_level_of_plain_pixels(self):
        levels = [TestPixels.rgba(4, 4), TestPixels.rgba(2, 2), TestPixels.rgba(1, 1)]
        turned = NormalMap.as_the_games_keep_it(Picture(pixel_format.RGBA8, 4, 4, levels))
        self.assertEqual([level[3::4] for level in turned.levels], [level[0::4] for level in levels])

    def test_bc7_with_and_without_an_alpha(self):
        # Mode 6 (bit 6 of the first byte) has an alpha of its own, here 0 at both ends; mode 3 has none.
        with_alpha, without = bytes((0x40,)) + bytes(15), bytes((0x08,)) + b"\x11" * 15
        picture = Picture(pixel_format.BC7, 4, 4, [with_alpha])
        self.assertIs(NormalMap.as_the_games_keep_it(picture), picture)
        turned = NormalMap.as_the_games_keep_it(Picture(pixel_format.BC7, 4, 4, [without]))
        self.assertIs(turned.pixel_format, pixel_format.RGBA8)
        self.assertEqual(turned.levels[0][3::4], turned.levels[0][0::4])



class ShineMapTest(unittest.TestCase):
    DULL_40, DULL_90 = (40, 255, 0), (90, 255, 0)          # what Black Ops' packed pictures look like
    GREY = (90, 90, 90)

    def test_packed_numbers_are_no_colour(self):
        packed = TestBlock.of_colours(self.DULL_40, self.DULL_90)
        plain = bytes((*self.DULL_40, 7, *self.DULL_90, 255)) * 8
        for stored, blocks in ((pixel_format.BC1, packed), (pixel_format.BC3, TestBlock.of_numbers(40, 90) + packed),
                               (pixel_format.RGBA8, plain)):
            self.assertFalse(ShineMap.holds_a_colour(Picture(stored, 4, 4, [blocks])), stored)

    def test_one_grey_spot_makes_it_a_colour(self):
        packed, mixed = (TestBlock.of_colours(self.DULL_40, other) for other in (self.DULL_90, self.GREY))
        plain = bytes((*self.DULL_40, 7)) * 31 + bytes((*self.GREY, 255))
        for stored, blocks in ((pixel_format.BC1, packed + mixed), (pixel_format.RGBA8, plain)):
            self.assertTrue(ShineMap.holds_a_colour(Picture(stored, 8, 4, [blocks])), stored)


if __name__ == "__main__":
    unittest.main()
