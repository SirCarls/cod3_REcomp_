"""Pictures as the Xbox 360 keeps them."""
from __future__ import annotations

import unittest

from c3w.converters.errors import ConversionError
from c3w.converters.pictures.xbox_360.byte_swap import ByteSwap
from c3w.converters.pictures.xbox_360.texture_head import TextureHead
from c3w.converters.pictures.xbox_360.tiles import Tiles
from c3w.converters.pictures.xbox_360.xbox_360_picture import Xbox360Picture

from xbox_texture_test_files import MadeUpTexture


class XboxPicturesTest(unittest.TestCase):
    def test_every_block_of_a_tile_has_a_place_of_its_own(self) -> None:
        for size in Tiles.BLOCK_BYTES:
            numbers = b"".join(number.to_bytes(size, "little") for number in range(1024))
            rows = Tiles.in_rows(numbers, 32, 32, 32, size)
            self.assertEqual(sorted(rows[at:at + size] for at in range(0, len(rows), size)),
                             sorted(numbers[at:at + size] for at in range(0, len(numbers), size)))

    def test_pictures_come_out_in_rows(self) -> None:
        for number, side, size in ((18, 4, 8), (19, 4, 16), (20, 4, 16)):
            for width, height in ((128, 128), (512, 256), (256, 512), (640, 64)):
                with self.subTest(format=number, width=width, height=height):
                    texture = MadeUpTexture(width, height, side, size)
                    picture = Xbox360Picture().read(texture.head(number), texture.tiled())
                    self.assertEqual((picture.width, picture.height), (width, height))
                    self.assertEqual(picture.levels, [texture.in_rows])

    def test_a_small_picture_lies_beside_or_under_its_levels(self) -> None:
        for width, height, start in ((64, 16, (0, 4)), (16, 64, (4, 0)), (16, 16, (4, 0))):
            with self.subTest(width=width, height=height):
                texture = MadeUpTexture(width, height, 4, 8)
                picture = Xbox360Picture().read(texture.head(18, packed=True), texture.tiled(start))
                self.assertEqual(picture.levels, [texture.in_rows])

    def test_plain_pixels_have_blue_first(self) -> None:
        texture = MadeUpTexture(64, 64, 1, 4)
        picture = Xbox360Picture().read(texture.head(6, channels=0o3012), texture.tiled())
        blue, green, red, alpha = texture.blocks[0]
        self.assertEqual(picture.levels[0][:4], bytes((red, green, blue, alpha)))

    def test_what_can_not_be_read_is_said(self) -> None:
        texture = MadeUpTexture(64, 64, 4, 16)
        for head, data in ((texture.head(20, kind=3), texture.tiled()), (texture.head(20), texture.tiled()[:4000]),
                           (texture.head(49), texture.tiled()), (texture.head(2), texture.tiled()),
                           (texture.head(20, channels=0o0123), texture.tiled())):
            with self.subTest(head=head), self.assertRaises(ConversionError):
                Xbox360Picture().read(head, data)

    def test_the_four_orders_of_bytes(self) -> None:
        self.assertEqual([ByteSwap.undo(order, b"1234") for order in range(4)], [b"1234", b"2143", b"4321", b"3412"])


if __name__ == "__main__":
    unittest.main()
