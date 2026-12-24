"""The picture readers: every format a camo can arrive in, read at full size with nothing shrunk."""
import tempfile
import unittest
from pathlib import Path

from c3w.converters.pictures import pixel_format
from c3w.converters.errors import ConversionError
from c3w.converters.pictures.readers.dds_reader import DdsReader
from c3w.converters.pictures.readers.iwi_reader import IwiReader
from c3w.converters.pictures.readers.picture_reader import PictureReader
from c3w.converters.pictures.readers.png_reader import PngReader
from c3w.converters.pictures.readers.tga_reader import TgaReader
from c3w.converters.sources.xpak_file import XpakFile
from c3w.converters.sources.xpak_source import XpakSource

from converter_test_files import TestDds, TestIwi, TestPixels, TestPng, TestTga, TestXpak


class IwiReaderTest(unittest.TestCase):
    def test_every_version_keeps_the_full_size_level_first(self):
        small, large = TestPixels.colour_blocks(4, 4, 8), TestPixels.colour_blocks(8, 8, 8)[:-1] + b"\x7e"
        for version in (5, 6, 8, 13, 27):
            picture = IwiReader().read(TestIwi.file(version, 11, 8, 8, [small, large]))
            self.assertEqual((picture.width, picture.height, len(picture.levels)), (8, 8, 2), version)
            self.assertIs(picture.pixel_format, pixel_format.BC1)
            self.assertEqual(picture.levels[0], large, version)      # the file keeps it last; we keep it first
            self.assertEqual(picture.levels[1], small, version)

    def test_compressed_formats_are_kept_as_stored(self):
        for format_number, stored, block_bytes in ((11, pixel_format.BC1, 8), (12, pixel_format.BC2, 16),
                                                    (13, pixel_format.BC3, 16)):
            level = TestPixels.colour_blocks(16, 8, block_bytes)
            picture = IwiReader().read(TestIwi.file(6, format_number, 16, 8, [level]))
            self.assertIs(picture.pixel_format, stored)
            self.assertEqual(picture.levels, [level])

    def test_plain_formats_become_rgba(self):
        rgba = TestPixels.rgba(4, 2)
        bgra = IwiReader().read(TestIwi.file(6, 1, 4, 2, [TestPixels.reordered(rgba, "BGRA")]))
        self.assertEqual(bgra.levels[0], rgba)
        bgr = IwiReader().read(TestIwi.file(5, 2, 4, 2, [TestPixels.reordered(rgba, "BGR")]))
        self.assertEqual(bgr.levels[0], rgba)                         # the test pixels' alpha is 255 already
        grey = IwiReader().read(TestIwi.file(13, 4, 4, 2, [TestPixels.reordered(rgba, "L")]))
        self.assertEqual(grey.levels[0][:4], bytes((rgba[0], rgba[0], rgba[0], 255)))

    def test_a_version_nobody_has_seen_is_read_by_the_layout_that_fits(self):
        small, large = TestPixels.colour_blocks(4, 4, 8), TestPixels.colour_blocks(8, 8, 8)
        for version in (6, 8, 13, 27):
            data = bytearray(TestIwi.file(version, 11, 8, 8, [small, large]))
            data[3] = 77
            with self.subTest(like=version):
                self.assertEqual(IwiReader().read(bytes(data)).levels, [large, small])

    def test_what_is_not_a_flat_picture_is_refused_with_a_reason(self):
        level = TestPixels.colour_blocks(8, 8, 8)
        with self.assertRaisesRegex(ConversionError, "normal map"):
            IwiReader().read(TestIwi.file(6, 14, 8, 8, [level]))
        with self.assertRaisesRegex(ConversionError, "not known"):
            IwiReader().read(TestIwi.file(6, 99, 8, 8, [level]))
        with self.assertRaisesRegex(ConversionError, "don't fit"):
            IwiReader().read(TestIwi.file(6, 11, 8, 8, [level * 6]))  # six faces: a cube map
        with self.assertRaisesRegex(ConversionError, "size doesn't match"):
            IwiReader().read(TestIwi.file(6, 11, 8, 8, [level]) + b"\0")
        with self.assertRaisesRegex(ConversionError, "version 40"):
            IwiReader().read(b"IWi" + bytes((40,)) + bytes(60))

    def test_a_4096_picture_is_not_shrunk(self):
        levels = [TestPixels.colour_blocks(4096 >> step, 4096 >> step, 16) for step in range(12, -1, -1)]
        picture = IwiReader().read(TestIwi.file(13, 13, 4096, 4096, levels))
        self.assertEqual((picture.width, picture.height, len(picture.levels)), (4096, 4096, 13))
        self.assertEqual(len(picture.levels[0]), 4096 * 4096)


class DdsReaderTest(unittest.TestCase):
    def test_fourcc_formats(self):
        for code, stored, block_bytes in ((b"DXT1", pixel_format.BC1, 8), (b"DXT3", pixel_format.BC2, 16),
                                           (b"DXT5", pixel_format.BC3, 16)):
            levels = [TestPixels.colour_blocks(8 >> step, 8 >> step, block_bytes) for step in range(4)]
            picture = DdsReader().read(TestDds.four_cc(code, 8, 8, levels))
            self.assertIs(picture.pixel_format, stored)
            self.assertEqual(picture.levels, levels)

    def test_newer_header_with_bc7_and_plain_pixels(self):
        bc7 = bytes(range(64, 80)) * 4
        picture = DdsReader().read(TestDds.extra_header(98, 8, 8, [bc7]))
        self.assertIs(picture.pixel_format, pixel_format.BC7)
        self.assertEqual(picture.levels, [bc7])
        rgba = TestPixels.rgba(4, 4)
        self.assertEqual(DdsReader().read(TestDds.extra_header(28, 4, 4, [rgba])).levels[0], rgba)
        bgra = TestPixels.reordered(rgba, "BGRA")
        self.assertEqual(DdsReader().read(TestDds.extra_header(87, 4, 4, [bgra])).levels[0], rgba)

    def test_plain_pixels_by_their_masks(self):
        rgba = TestPixels.rgba(4, 4)
        bgra = TestDds.plain(32, (0xFF0000, 0xFF00, 0xFF, 0xFF000000), 4, 4, [TestPixels.reordered(rgba, "BGRA")])
        self.assertEqual(DdsReader().read(bgra).levels[0], rgba)
        as_rgba = TestDds.plain(32, (0xFF, 0xFF00, 0xFF0000, 0xFF000000), 4, 4, [rgba])
        self.assertEqual(DdsReader().read(as_rgba).levels[0], rgba)
        bgr = TestDds.plain(24, (0xFF0000, 0xFF00, 0xFF, 0), 4, 4, [TestPixels.reordered(rgba, "BGR")], 0x40)
        self.assertEqual(DdsReader().read(bgr).levels[0], rgba)

    def test_refusals_and_cut_off_small_levels(self):
        level = TestPixels.colour_blocks(8, 8, 8)
        with self.assertRaisesRegex(ConversionError, "cube"):
            DdsReader().read(TestDds.four_cc(b"DXT1", 8, 8, [level], caps2=0x200))
        with self.assertRaisesRegex(ConversionError, "cut off"):
            DdsReader().read(TestDds.four_cc(b"DXT1", 8, 8, [level[:-8]]))
        with self.assertRaises(ConversionError):
            DdsReader().read(TestDds.four_cc(b"ATI2", 8, 8, [level * 2]))
        whole = TestDds.four_cc(b"DXT1", 8, 8, [level, TestPixels.colour_blocks(4, 4, 8), b"\0" * 8])
        picture = DdsReader().read(whole[:-8])
        self.assertEqual(len(picture.levels), 2)
        self.assertIn("cut off", picture.note)


class TgaReaderTest(unittest.TestCase):
    def test_plain_and_run_packed_colour_both_row_orders(self):
        rgba = TestPixels.rgba(5, 3)
        rows = [rgba[row * 20:(row + 1) * 20] for row in range(3)]
        bottom_first = b"".join(reversed(rows))
        for bits, order in ((32, "BGRA"), (24, "BGR")):
            top = TestTga.file(2, bits, 5, 3, TestPixels.reordered(rgba, order), top_row_first=True)
            self.assertEqual(TgaReader().read(top).levels[0], rgba, bits)
            bottom = TestTga.file(2, bits, 5, 3, TestPixels.reordered(bottom_first, order), top_row_first=False)
            self.assertEqual(TgaReader().read(bottom).levels[0], rgba, bits)
            packed = TestTga.runs(TestPixels.reordered(rgba, order), bits // 8)
            self.assertEqual(TgaReader().read(TestTga.file(10, bits, 5, 3, packed, True)).levels[0], rgba, bits)

    def test_runs_of_the_same_pixel(self):
        flat = bytes((10, 20, 30, 255)) * 300
        packed = TestTga.runs(TestPixels.reordered(flat, "BGRA"), 4)
        self.assertLess(len(packed), 20)
        self.assertEqual(TgaReader().read(TestTga.file(10, 32, 20, 15, packed, True)).levels[0], flat)

    def test_grey_and_refusals(self):
        grey = bytes(range(0, 120, 10))
        picture = TgaReader().read(TestTga.file(3, 8, 4, 3, grey, True))
        self.assertEqual(picture.levels[0][:8], bytes((0, 0, 0, 255, 10, 10, 10, 255)))
        with self.assertRaises(ConversionError):
            TgaReader().read(TestTga.file(1, 8, 4, 3, grey, True))          # a palette picture
        with self.assertRaises(ConversionError):
            TgaReader().read(TestTga.file(2, 32, 4, 3, bytes(10), True))    # cut off


class PngReaderTest(unittest.TestCase):
    def rows_of(self, data: bytes, row_bytes: int):
        return [data[start:start + row_bytes] for start in range(0, len(data), row_bytes)]

    def test_every_filter_gives_back_the_same_pixels(self):
        rgba = TestPixels.rgba(7, 6)
        rows = self.rows_of(rgba, 28)
        for filters in ([0] * 6, [1] * 6, [2] * 6, [3] * 6, [4] * 6, [0, 1, 2, 3, 4, 1]):
            picture = PngReader().read(TestPng.file(7, 6, 6, 8, rows, filters))
            self.assertEqual(picture.levels[0], rgba, filters)
            self.assertIs(picture.pixel_format, pixel_format.RGBA8)

    def test_colour_without_alpha_grey_and_grey_with_alpha(self):
        rgba = TestPixels.rgba(4, 3)
        rgb = TestPixels.reordered(rgba, "RGB")
        self.assertEqual(PngReader().read(TestPng.file(4, 3, 2, 8, self.rows_of(rgb, 12), [4, 3, 1])).levels[0], rgba)
        grey = PngReader().read(TestPng.file(4, 3, 0, 8, self.rows_of(bytes(range(12)), 4)))
        self.assertEqual(grey.levels[0][4:8], bytes((1, 1, 1, 255)))
        grey_alpha = PngReader().read(TestPng.file(2, 1, 4, 8, [bytes((9, 100, 7, 50))]))
        self.assertEqual(grey_alpha.levels[0], bytes((9, 9, 9, 100, 7, 7, 7, 50)))

    def test_palette_with_transparency_and_sixteen_bit_samples(self):
        palette = bytes((255, 0, 0, 0, 255, 0, 0, 0, 255))
        picture = PngReader().read(TestPng.file(3, 1, 3, 8, [bytes((2, 0, 1))], palette=palette,
                                                transparency=bytes((40,))))
        self.assertEqual(picture.levels[0], bytes((0, 0, 255, 255, 255, 0, 0, 40, 0, 255, 0, 255)))
        deep = bytes((0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0xFF, 0xFF))            # one 16-bit RGBA pixel
        self.assertEqual(PngReader().read(TestPng.file(1, 1, 6, 16, [deep])).levels[0], bytes((0x12, 0x56, 0x9A, 0xFF)))

    def test_refusals(self):
        rows = self.rows_of(TestPixels.rgba(2, 2), 8)
        with self.assertRaisesRegex(ConversionError, "interlaced"):
            PngReader().read(TestPng.file(2, 2, 6, 8, rows, interlaced=1))
        whole = TestPng.file(2, 2, 6, 8, rows)
        with self.assertRaises(ConversionError):
            PngReader().read(whole[:40])
        damaged = bytearray(whole)
        damaged[45] ^= 0xFF
        with self.assertRaises(ConversionError):
            PngReader().read(bytes(damaged))


class PictureReaderTest(unittest.TestCase):
    def test_picks_the_reader_by_what_the_file_holds(self):
        rgba = TestPixels.rgba(4, 4)
        files = (TestIwi.file(6, 1, 4, 4, [TestPixels.reordered(rgba, "BGRA")]),
                 TestDds.extra_header(28, 4, 4, [rgba]),
                 TestTga.file(2, 32, 4, 4, TestPixels.reordered(rgba, "BGRA"), True),
                 TestPng.file(4, 4, 6, 8, [rgba[row * 16:(row + 1) * 16] for row in range(4)]))
        for data in files:
            self.assertEqual(PictureReader().read(data).levels[0], rgba)
        with self.assertRaisesRegex(ConversionError, "not a picture this tool reads"):
            PictureReader().read(b"\x01\x02\x03\x04" + bytes(64))

    def test_a_picture_of_another_kind_under_a_wrong_name_is_told_by_its_kind(self):
        for ending, data in ((".jpg", b"\xff\xd8\xff\xe0"), (".tif", b"II*\0"), (".tif", b"MM\0*"),
                             (".webp", b"RIFF\0\0\0\0WEBP")):
            with self.assertRaisesRegex(ConversionError, f"whatever its name says, a {ending} picture"):
                PictureReader().read(data + bytes(64))


class XpakTest(unittest.TestCase):
    def test_reads_a_camo_picture_at_full_size_across_sections(self):
        large = bytes((64 + (i % 97)) for i in range(256 * 256))              # BC7 256x256: 65,536 bytes
        small = bytes((64 + (i % 89)) for i in range(128 * 128))
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "zm_mod.xpak"
            path.write_bytes(TestXpak.file([
                ("i_camo_dragon_c", "BC7_SRGB", "diffuseMap", 256, 256, 2, large + small),
                ("i_camo_dragon_n", "BC7", "normalMap", 256, 256, 1, large),
                ("i_wall_c", "BC7_SRGB", "diffuseMap", 256, 256, 1, large),
            ]))
            self.assertEqual(len(XpakFile(path).records), 3)
            source = XpakSource(path, "mod/zm_mod.xpak", "mod")
            files = list(source.files())
            self.assertEqual([file.name for file in files], ["i_camo_dragon_c", "i_wall_c"])
            self.assertEqual(files[0].known_identity, "bo3/mod/i_camo_dragon_c")
            self.assertEqual(files[0].known_name, "BO3 / mod / camo_dragon")
            picture = files[0].read_frames(None).first
            self.assertIs(picture.pixel_format, pixel_format.BC7)
            self.assertEqual((picture.width, picture.height), (256, 256))
            self.assertEqual(picture.levels, [large, small])

    def test_another_version_is_read_when_all_its_numbers_fit(self):
        level = bytes((64 + (i % 97)) for i in range(64 * 64))
        data = bytearray(TestXpak.file([("i_camo_a_c", "BC7", "diffuseMap", 64, 64, 1, level)]))
        data[6] = 11
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "core_mod.xpak"
            path.write_bytes(data)
            (file,) = XpakSource(path, "core_mod.xpak", "mod").files()
            self.assertEqual(file.read_frames(None).first.levels, [level])
            data[8] = 2                                                       # a number that has to be 1 so far
            path.write_bytes(data)
            with self.assertRaisesRegex(ConversionError, "version 11, which is laid out in a way this tool doesn't"):
                XpakFile(path)

    def test_compressed_blocks_and_damaged_files_are_refused(self):
        level = bytes((64 + (i % 97)) for i in range(64 * 64))
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "core_mod.xpak"
            path.write_bytes(TestXpak.file([("i_camo_a_c", "BC7", "diffuseMap", 64, 64, 1, level)], block_flag=3))
            (file,) = XpakSource(path, "core_mod.xpak", "mod").files()
            with self.assertRaisesRegex(ConversionError, "compressed"):
                file.read_frames(None)
            path.write_bytes(path.read_bytes()[:-5])
            source = XpakSource(path, "core_mod.xpak", "mod")
            self.assertEqual(list(source.files()), [])
            self.assertEqual(len(source.refused), 1)


if __name__ == "__main__":
    unittest.main()
