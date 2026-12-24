"""The small pictures on the setup tool's page (c3w/converters/pictures/thumbnail.py)."""
import struct
import unittest

from c3w.converters.pictures import pixel_format
from c3w.converters.pictures.picture import Picture
from c3w.converters.pictures.readers.png_reader import PngReader
from c3w.converters.pictures.thumbnail import Thumbnail


class ThumbnailTest(unittest.TestCase):
    RED_565, BLUE_565 = 31 << 11, 31

    def read(self, picture: Picture):
        """The thumbnail as (width, height, its colours row by row)."""
        small = PngReader().read(Thumbnail().png_of(picture))
        pixels = small.levels[0]
        return small.width, small.height, [tuple(pixels[at:at + 3]) for at in range(0, len(pixels), 4)]

    def test_plain_pixels_keep_their_places(self):
        row = bytes((255, 0, 0, 0)) * 100 + bytes((0, 0, 255, 9)) * 100
        width, height, colours = self.read(Picture(pixel_format.RGBA8, 200, 100, [row * 100]))
        self.assertEqual((width, height), (64, 32))
        self.assertEqual(colours[:64], [(255, 0, 0)] * 32 + [(0, 0, 255)] * 32)

    def test_compressed_blocks(self):
        red, blue = (struct.pack("<HHI", colour, colour, 0) for colour in (self.RED_565, self.BLUE_565))
        for kind, before in ((pixel_format.BC1, b""), (pixel_format.BC2, bytes(8)), (pixel_format.BC3, bytes(8))):
            with self.subTest(kind.name):
                level = ((before + red) * 16 + (before + blue) * 16) * 32
                width, _height, colours = self.read(Picture(kind, 128, 128, [level]))
                self.assertEqual(colours[:width], [(255, 0, 0)] * 32 + [(0, 0, 255)] * 32)
        reserved = self.read(Picture(pixel_format.BC7, 64, 64, [bytes(64 * 64)]))
        self.assertEqual(set(reserved[2]), {(0, 0, 0)})

    def test_the_smallest_level_that_is_big_enough_is_taken(self):
        sizes = pixel_format.RGBA8.chain(256, 256, 9)
        levels = [bytes((number, 0, 0, 255)) * (width * height) for number, (width, height, _) in enumerate(sizes)]
        self.assertEqual(set(self.read(Picture(pixel_format.RGBA8, 256, 256, levels))[2]), {(2, 0, 0)})

    def test_tiny_and_very_long_pictures(self):
        self.assertEqual(self.read(Picture(pixel_format.RGBA8, 1, 1, [bytes((7, 8, 9, 0))]))[2], [(7, 8, 9)] * 4096)
        self.assertEqual(self.read(Picture(pixel_format.RGBA8, 512, 1, [bytes(2048)]))[:2], (64, 1))


if __name__ == "__main__":
    unittest.main()
