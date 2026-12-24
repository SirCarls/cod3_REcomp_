"""From found pictures to camo files: names, settings, grouping, movement, the file format and the camo folder."""
import contextlib
import io
import random
import struct
import tempfile
import unittest
import zipfile
import zlib
from pathlib import Path

from c3w.converters.pictures import pixel_format
from c3w.converters.camos.camo_animation import CamoAnimation, GlowCrawl
from c3w.converters.camos.camo_builder import CamoBuilder
from c3w.converters.camos.camo_converter import CamoConverter
from c3w.converters.camos.camo_file import Camo, CamoFile, CamoMap
from c3w.converters.camos.camo_library import AlreadyThere, CamoLibrary
from c3w.converters.camos.camo_set import CamoSetFinder
from c3w.converters.camos.camo_settings_file import CamoSettingsFile
from c3w.converters.command_line import CommandLine
from c3w.converters.converter import Take
from c3w.converters.errors import ConversionError
from c3w.converters.pictures.flip_book_cutter import FlipBookCutter
from c3w.converters.pictures.full_size_mean import FullSizeMean
from c3w.converters.pictures.picture import Picture
from c3w.converters.pictures.picture_colours import PictureColours
from c3w.converters.camos.picture_name import PictureName
from c3w.converters.sources.source_file import SourceFile

from converter_test_files import TestDds, TestIwi, TestPixels, TestPng, TestXpak


def block_picture(side: int, stored=pixel_format.BC3, level_count: int = 1) -> Picture:
    levels = [TestPixels.colour_blocks(side >> step, side >> step, stored.bytes_per_unit)
              for step in range(level_count)]
    return Picture(stored, side, side, levels)


def flip_book(frame_count: int, side: int, stored=pixel_format.BC3, level_count: int = 1) -> Camo:
    """A flip book whose frames differ, so a mix-up of frames shows."""
    frames = []
    for number in range(frame_count):
        picture = block_picture(side, stored, level_count)
        picture.levels[0] = bytes((value + 16 * number) & 0xFF for value in picture.levels[0])
        frames.append(CamoMap(CamoMap.COLOUR, picture, number))
    return Camo(frames, CamoAnimation(frame_count=frame_count, frames_per_second=10))


def glowing(crawl: GlowCrawl = GlowCrawl((0.02, 0.12), (0.24, 0.06)), scale: float = 1.0) -> Camo:
    """A pattern with a glow behind it."""
    maps = [CamoMap(CamoMap.COLOUR, block_picture(16)), CamoMap(CamoMap.GLOW, block_picture(8, pixel_format.BC1))]
    return Camo(maps, CamoAnimation(glow=crawl), scale)


def source_file(path: str, data: bytes) -> SourceFile:
    return SourceFile(path, len(data), lambda: data)


class PictureNameTest(unittest.TestCase):
    def test_what_a_name_says(self):
        colour, specular, normal = map(PictureName, ("~-gweapon_camo_tiger_c", "tiger_spc", "tiger_n"))
        self.assertEqual((colour.base, colour.kind), ("weapon_camo_tiger", CamoMap.COLOUR))
        self.assertEqual((specular.base, specular.kind), ("tiger", CamoMap.SPECULAR))
        self.assertTrue(normal.is_unused_map)
        self.assertEqual(PictureName("lava").kind, CamoMap.COLOUR)        # no ending: the colour map
        glow = PictureName("packapunch_mov_scroll")
        self.assertEqual((glow.base, glow.kind), ("packapunch_mov", CamoMap.GLOW))
        self.assertEqual(PictureName("fire_4x2_c").grid, (4, 2))
        self.assertIsNone(PictureName("fire_c").grid)

    def test_which_names_say_camo(self):
        for name in ("weapon_camo_gold_c", "i_camo_dragon_c", "packapunch_mov_scroll", "mtl_pap_camo", "camouflage_d"):
            self.assertTrue(PictureName(name).says_camo, name)
        for name in ("brick_wall_c", "campfire_d", "papers_c"):
            self.assertFalse(PictureName(name).says_camo, name)

    def test_which_names_are_a_guns_camo(self):
        for name in ("camo_desert_nevada", "weapon_camo_neutral", "~-gcamo_dusty_c", "i_mtl_wpn_t7_camo_ice_c",
                     "packapunch_mov_scroll", "i_camo_pap_01_c1", "camouflage_d"):
            self.assertTrue(PictureName(name).names_a_guns_camo, name)
        for name in ("c_rus_spet_mp_camo_body_c", "menu_mp_weapons_camo_gold", "~-gviewarm_usa_sog_camo_alpha_c",
                     "emblem_bg_camo01", "solid_camo_od", "sherman_camo_d_wet", "ztem_pap_indicator_statue_c", "i",
                     "camo_net_col", "~camo_net_spc-rgbl-11", "weapon_camo_menu_autumn_sm", "unlock_camo_arctic"):
            self.assertFalse(PictureName(name).names_a_guns_camo, name)

    def test_the_marks_of_the_games_own_names(self):
        for name, base, kind in (("camo_brush_#0", "camo_brush", CamoMap.COLOUR),
                                 ("~camo_brush_spec_#0-rgb&camo_~1a2b3c4d", "camo_brush", CamoMap.SPECULAR),
                                 ("~camo_brush_nrml_#0-gggr", "camo_brush", None),
                                 ("~camo_brush_spec_#0-rgb&camo_brush_cos_#0-l-11", "camo_brush", CamoMap.SPECULAR),
                                 ("~~-gviewarm_usa_cia_camo_s-rg~cc1b81e4", "viewarm_usa_cia_camo", CamoMap.SPECULAR),
                                 ("~~-gslo_wall_metal_camo_s-rgb&$white-l", "slo_wall_metal_camo", CamoMap.SPECULAR),
                                 ("camo_brush_nrml_#0", "camo_brush", None),
                                 ("my-rgb", "my-rgb", CamoMap.COLOUR)):
            with self.subTest(name):
                self.assertEqual((PictureName(name).base, PictureName(name).kind), (base, kind))


class CamoSettingsFileTest(unittest.TestCase):
    def test_reads_its_lines(self):
        settings = CamoSettingsFile("# my camo\nname = Lava flow\ncrawl = 0.25, -0.5\nframes = 4 x 2\n"
                                    "frame_count = 7\nframes_per_second = 12\nscale = 2\n"
                                    "glow_crawl_1 = 0 0.5\nglow_crawl_2 = -1 2\n")
        self.assertEqual((settings.name, settings.crawl, settings.grid), ("Lava flow", (0.25, -0.5), (4, 2)))
        self.assertEqual((settings.glow_crawl_1, settings.glow_crawl_2), ((0.0, 0.5), (-1.0, 2.0)))
        self.assertEqual((settings.frame_count, settings.frames_per_second, settings.scale), (7, 12.0, 2.0))
        self.assertEqual(settings.problems, [])

    def test_lists_what_it_did_not_understand(self):
        settings = CamoSettingsFile("speed = 3\ncrawl = fast\nno equals sign\n")
        self.assertEqual(len(settings.problems), 3)
        self.assertIsNone(settings.crawl)
        self.assertTrue(CamoSettingsFile.is_settings_name("Camo.txt"))
        self.assertTrue(CamoSettingsFile.is_settings_name("lava.camo.txt"))
        self.assertFalse(CamoSettingsFile.is_settings_name("readme.txt"))


class CamoAnimationTest(unittest.TestCase):
    def test_kinds_of_movement(self):
        self.assertFalse(CamoAnimation().moves)
        self.assertTrue(CamoAnimation(0.0, 0.12).crawls)
        book = CamoAnimation(frame_count=8, frames_per_second=15)
        self.assertTrue(book.is_flip_book and book.moves and not book.crawls)
        self.assertEqual(CamoAnimation(0.5, 0.0, 2, 0.1).describe(),
                         "crawls 0.5, 0 pattern widths a second; flip book of 2 frames, 0.1 a second")

    def test_a_glow_slides_at_two_speeds(self):
        glow = CamoAnimation(glow=GlowCrawl((0.02, 0.12), (0.24, 0.06)))
        self.assertTrue(glow.moves and not glow.crawls and not glow.is_flip_book)
        self.assertEqual(glow.describe(), "a glow sliding 0.02, 0.12 and 0.24, 0.06 pattern widths a second")
        self.assertFalse(CamoAnimation(glow=GlowCrawl((0, 0), (0, 0))).moves)       # it can stand still, too

    def test_refuses_what_the_game_would_refuse(self):
        for arguments in (dict(crawl_u=17.0), dict(frame_count=1, frames_per_second=10),
                          dict(frame_count=129, frames_per_second=10), dict(frame_count=4),
                          dict(frame_count=4, frames_per_second=0.05), dict(frame_count=4, frames_per_second=121),
                          dict(frames_per_second=10), dict(crawl_v=float("nan")),
                          dict(glow=GlowCrawl((0, 0), (0, -16.5))), dict(glow=GlowCrawl((float("inf"), 0), (0, 0)))):
            with self.assertRaises(ConversionError, msg=str(arguments)):
                CamoAnimation(**arguments)


class CamoFileTest(unittest.TestCase):
    def test_a_still_camo_is_written_as_the_first_version_byte_for_byte(self):
        picture = block_picture(8, pixel_format.BC3, 2)
        data = CamoFile().write(Camo([CamoMap(CamoMap.COLOUR, picture)], CamoAnimation(0.0, 0.12), 1.0))
        levels = b"".join(picture.levels)
        header = b"C3CAMO1\0" + struct.pack("<4I4f2I3I", 1, 64, 1, 0, 0.0, 0.12, 1.0, 0.0, len(levels),
                                           zlib.crc32(levels) & 0xFFFFFFFF, 0, 0, 0)
        table = struct.pack("<8I", 1, 4, 8, 8, 2, 0, len(levels), 0)
        header += struct.pack("<I", zlib.crc32(header + table) & 0xFFFFFFFF)
        self.assertEqual(data, header + table + levels)      # what the game's reader has taken since 2026-11-22

    def test_the_lowest_version_that_holds_the_camo_is_used(self):
        writer = CamoFile()
        still = Camo([CamoMap(CamoMap.COLOUR, block_picture(64))])
        self.assertEqual(writer.version_for(still), 1)
        self.assertEqual(writer.version_for(Camo([CamoMap(CamoMap.COLOUR, block_picture(64, pixel_format.BC7))])), 2)
        self.assertEqual(writer.version_for(flip_book(4, 64)), 3)
        self.assertEqual(writer.version_for(Camo([CamoMap(CamoMap.COLOUR, block_picture(8192, pixel_format.BC1))])), 3)

    def test_a_flip_book_is_written_the_way_the_game_reads_it_byte_for_byte(self):
        # Two frames of 2 x 2 plain pixels: all (10, 20, 30), then all (30, 60, 90). Their mean is (20, 40, 60).
        frames = [Picture(pixel_format.RGBA8, 2, 2, [bytes(colour + (255,)) * 4])
                  for colour in ((10, 20, 30), (30, 60, 90))]
        specular = Picture(pixel_format.RGBA8, 1, 1, [bytes((1, 2, 3, 4))])
        camo = Camo([CamoMap(CamoMap.SPECULAR, specular)] +
                    [CamoMap(CamoMap.COLOUR, frame, number) for number, frame in enumerate(frames)],
                    CamoAnimation(0.25, 0.0, 2, 12.0), 2.0)
        levels = frames[0].levels[0] + frames[1].levels[0] + specular.levels[0]
        mean = [round(65535 * value / 255) for value in (20, 40, 60)]
        header = b"C3CAMO1\0" + struct.pack("<4I4f2I3I", 3, 64, 3, 0, 0.25, 0.0, 2.0, 12.0, len(levels),
                                           zlib.crc32(levels) & 0xFFFFFFFF, 2, mean[0] | mean[1] << 16, mean[2])
        table = (struct.pack("<8I", 1, 1, 2, 2, 1, 0, 16, 0) + struct.pack("<8I", 1, 1, 2, 2, 1, 16, 16, 1) +
                 struct.pack("<8I", 2, 1, 1, 1, 1, 32, 4, 0))
        header += struct.pack("<I", zlib.crc32(header + table) & 0xFFFFFFFF)
        self.assertEqual(CamoFile().write(camo), header + table + levels)    # CamoFile::Parse in the game takes this

    def test_a_glow_is_written_the_way_the_game_reads_it_byte_for_byte(self):
        # One grey pixel in front of one blue one. Four speeds stand between the checksum and the table.
        colour = Picture(pixel_format.RGBA8, 1, 1, [bytes((51, 51, 51, 128))])
        glow = Picture(pixel_format.RGBA8, 1, 1, [bytes((0, 0, 255, 255))])
        camo = Camo([CamoMap(CamoMap.GLOW, glow), CamoMap(CamoMap.COLOUR, colour)],
                    CamoAnimation(glow=GlowCrawl((0.02, 0.12), (0.24, 0.06))))
        levels = colour.levels[0] + glow.levels[0]
        mean = round(65535 * 51 / 255)
        header = b"C3CAMO1\0" + struct.pack("<4I4f2I3I", 4, 80, 2, 0, 0.0, 0.0, 1.0, 0.0, len(levels),
                                           zlib.crc32(levels) & 0xFFFFFFFF, 0, mean | mean << 16, mean)
        rest = (struct.pack("<4f", 0.02, 0.12, 0.24, 0.06) + struct.pack("<8I", 1, 1, 1, 1, 1, 0, 4, 0) +
                struct.pack("<8I", 4, 1, 1, 1, 1, 4, 4, 0))
        header += struct.pack("<I", zlib.crc32(header + rest) & 0xFFFFFFFF)
        self.assertEqual(CamoFile().write(camo), header + rest + levels)     # CamoFile::Parse in the game takes this

    def test_a_glow_reads_back_the_same(self):
        written = glowing(GlowCrawl((-0.5, 0.25), (16, -16)), 2.0)
        camo = CamoFile().read(CamoFile().write(written))
        self.assertEqual(camo.animation.glow.speeds, (-0.5, 0.25, 16.0, -16.0))
        self.assertEqual([camo_map.kind for camo_map in camo.maps], [CamoMap.COLOUR, CamoMap.GLOW])
        self.assertEqual(camo.map_of(CamoMap.GLOW).picture.levels, written.map_of(CamoMap.GLOW).picture.levels)
        self.assertEqual(camo.scale, 2.0)

    def test_a_flip_book_can_have_a_glow_and_every_other_map(self):
        book = flip_book(3, 8)
        others = [CamoMap(kind, block_picture(8)) for kind in (CamoMap.SPECULAR, CamoMap.ENVIRONMENT, CamoMap.GLOW)]
        written = Camo(book.maps + others, CamoAnimation(0.1, 0.0, 3, 10, GlowCrawl((0, 1), (1, 0))))
        camo = CamoFile().read(CamoFile().write(written))
        self.assertEqual([camo_map.kind for camo_map in camo.maps], [1, 1, 1, 2, 3, 4])

    def test_a_glow_and_its_speeds_belong_together(self):
        colour, glow = glowing().maps
        for maps, animation in (([colour, glow], CamoAnimation()),
                                ([colour], CamoAnimation(glow=GlowCrawl((0, 1), (1, 0))))):
            with self.assertRaisesRegex(ConversionError, "belong together"):
                Camo(maps, animation)

    def test_a_glow_in_a_file_of_an_older_version_is_refused(self):
        """An older game build would not know the map, so the converter never writes such a file."""
        data = bytearray(CamoFile().write(flip_book(2, 8)))
        data[64 + 32:64 + 36] = struct.pack("<I", CamoMap.GLOW)
        data[60:64] = struct.pack("<I", zlib.crc32(bytes(data[:60]) + bytes(data[64:64 + 64])) & 0xFFFFFFFF)
        with self.assertRaisesRegex(ConversionError, "unknown kind"):
            CamoFile().read(bytes(data))

    def test_a_file_of_a_version_to_come_is_called_newer(self):
        data = bytearray(CamoFile().write(glowing()))
        data[8:12] = struct.pack("<I", CamoFile.NEWEST_VERSION + 1)
        with self.assertRaisesRegex(ConversionError, "newer"):
            CamoFile().read(bytes(data))

    def test_everything_written_reads_back_the_same(self):
        still = [CamoMap(CamoMap.COLOUR, block_picture(64, pixel_format.BC1, 7)),
                 CamoMap(CamoMap.SPECULAR, block_picture(32, pixel_format.BC3, 3)),
                 CamoMap(CamoMap.ENVIRONMENT, Picture(pixel_format.RGBA8, 4, 4, [TestPixels.rgba(4, 4)]))]
        book = flip_book(5, 16, pixel_format.BC7, level_count=3).maps + still[1:]
        for maps, animation in ((still, CamoAnimation(0.5, -0.25)), (book, CamoAnimation(0.5, -0.25, 5, 12.5))):
            written = Camo(maps, animation, 2.0)
            camo = CamoFile().read(CamoFile().write(written))
            self.assertEqual(camo.scale, 2.0)
            self.assertEqual((camo.animation.crawl_u, camo.animation.crawl_v, camo.animation.frame_count,
                              camo.animation.frames_per_second),
                             (0.5, -0.25, animation.frame_count, animation.frames_per_second))
            self.assertEqual(len(camo.maps), len(maps))
            for before, after in zip(written.maps, camo.maps):
                self.assertEqual((before.kind, before.frame, before.picture.levels),
                                 (after.kind, after.frame, after.picture.levels))
                self.assertIs(before.picture.pixel_format, after.picture.pixel_format)
            self.assertEqual(camo.stored_mean is not None, animation.is_flip_book)   # only version 3 carries it

    def test_a_large_camo_carries_its_mean_colour(self):
        picture = Picture(pixel_format.RGBA8, 4100, 2, [bytes((200, 100, 50, 255)) * 8200])    # over 4096: version 3
        camo = CamoFile().read(CamoFile().write(Camo([CamoMap(CamoMap.COLOUR, picture)])))
        for stored, expected in zip(camo.stored_mean, (200 / 255, 100 / 255, 50 / 255)):
            self.assertAlmostEqual(stored, expected, places=4)

    def test_what_the_game_refuses_in_a_flip_book_is_refused_here(self):
        frames = flip_book(3, 8).maps
        for wrong, why in (([frames[0], frames[1], CamoMap(CamoMap.COLOUR, frames[2].picture, 3)], "out of order"),
                           (frames[:2], "wrong number of frames"),
                           ([frames[0], frames[1], CamoMap(CamoMap.COLOUR, block_picture(16), 2)], "not all alike"),
                           (frames + [CamoMap(CamoMap.SPECULAR, block_picture(8), 1)], "frame number on a map")):
            with self.assertRaises(ConversionError, msg=why) as refused:
                Camo([CamoMap(m.kind, m.picture, m.frame) for m in wrong],
                     CamoAnimation(frame_count=3, frames_per_second=10))
            self.assertIn(why, str(refused.exception))
        # Frames out of order inside a file: the rows are checked as they were written.
        data = bytearray(CamoFile().write(flip_book(3, 8)))
        data[64 + 28], data[64 + 32 + 28] = 1, 0
        data[60:64] = struct.pack("<I", zlib.crc32(bytes(data[:60]) + bytes(data[64:64 + 96])) & 0xFFFFFFFF)
        with self.assertRaises(ConversionError) as refused:
            CamoFile().read(bytes(data))
        self.assertIn("out of order", str(refused.exception))

    def test_a_colour_map_may_be_black(self):
        """Black Ops' own gold camo has a black one: its gold is in its specular map."""
        black = Picture(pixel_format.RGBA8, 4100, 1, [bytes((0, 0, 0, 255)) * 4100])
        camo = CamoFile().read(CamoFile().write(Camo([CamoMap(CamoMap.COLOUR, black)])))
        self.assertEqual(camo.stored_mean, (0.0, 0.0, 0.0))

    def test_a_4096_camo_keeps_its_full_size(self):
        picture = block_picture(4096, pixel_format.BC3, 13)
        camo = CamoFile().read(CamoFile().write(Camo([CamoMap(CamoMap.COLOUR, picture)])))
        self.assertEqual((camo.maps[0].picture.width, len(camo.maps[0].picture.levels[0])), (4096, 4096 * 4096))

    def test_damage_is_noticed(self):
        # In the header, the table and the data; with a glow also in its four speeds, which lie from byte 64 to 79.
        for camo, positions in ((flip_book(4, 16), (9, 20, 37, 49, 53, 70, 64 + 32 + 28)),
                                (glowing(), (9, 12, 20, 53, 64, 70, 79, 80, 80 + 32 + 28))):
            data = CamoFile().write(camo)
            for position in (*positions, len(data) - 1):
                damaged = bytearray(data)
                damaged[position] ^= 0x40
                with self.assertRaises(ConversionError, msg=f"byte {position}"):
                    CamoFile().read(bytes(damaged))
            with self.assertRaises(ConversionError):
                CamoFile().read(data + b"\0")
            with self.assertRaises(ConversionError):
                CamoFile().read(data[:-1])
            with self.assertRaises(ConversionError):
                CamoFile().read(data[:70])

    def test_two_maps_of_one_kind_are_refused(self):
        with self.assertRaises(ConversionError):
            Camo([CamoMap(CamoMap.COLOUR, block_picture(8)), CamoMap(CamoMap.COLOUR, block_picture(8))])


class PictureColoursTest(unittest.TestCase):
    def test_black_pictures_are_told_apart(self):
        for picture in (Picture(pixel_format.RGBA8, 8, 8, [TestPixels.rgba(8, 8)]),
                        Picture(pixel_format.RGBA8, 8, 8, [bytes((0, 0, 9, 255)) * 64]), block_picture(16)):
            self.assertFalse(PictureColours(picture).is_black)
        self.assertTrue(PictureColours(Picture(pixel_format.RGBA8, 8, 8, [bytes((0, 0, 0, 255)) * 64])).is_black)


class FullSizeMeanTest(unittest.TestCase):
    RED_THEN_BLUE = struct.pack("<HH", 0xF800, 0x001F)      # a colour block's two colours: full red, full blue

    def assert_mean(self, mean, expected):
        for channel in range(3):
            self.assertAlmostEqual(mean[channel], expected[channel], places=12)

    def test_plain_pixels_are_all_counted(self):
        pixels = bytes((255, 0, 0, 255)) * 3 + bytes((0, 0, 51, 0))
        self.assert_mean(FullSizeMean().of([Picture(pixel_format.RGBA8, 2, 2, [pixels])]), (0.75, 0.0, 0.05))

    def test_blocks_are_decoded_the_way_the_game_decodes_them(self):
        all_red, all_blue = self.RED_THEN_BLUE + bytes(4), self.RED_THEN_BLUE + b"\x55" * 4
        self.assert_mean(FullSizeMean().of([Picture(pixel_format.BC1, 8, 4, [all_red + all_blue])]), (0.5, 0.0, 0.5))
        # The third colour of a four-colour block is two parts red and one part blue: (170, 0, 85).
        third = self.RED_THEN_BLUE + b"\xAA" * 4
        self.assert_mean(FullSizeMean().of([Picture(pixel_format.BC1, 4, 4, [third])]), (170 / 255, 0.0, 85 / 255))
        # BC3 keeps its colour block after 8 bytes of alpha.
        self.assert_mean(FullSizeMean().of([Picture(pixel_format.BC3, 4, 4, [bytes(8) + all_blue])]), (0.0, 0.0, 1.0))

    def test_only_pixels_inside_the_picture_count(self):
        # 6 x 4 pixels in two blocks: the second block's right half lies outside. Its left half is red, the rest blue.
        left_half_red = self.RED_THEN_BLUE + bytes((0b01010000,)) * 4
        picture = Picture(pixel_format.BC1, 6, 4, [self.RED_THEN_BLUE + bytes(4) + left_half_red])
        self.assert_mean(FullSizeMean().of([picture]), (1.0, 0.0, 0.0))

    def test_a_flip_book_s_mean_is_of_all_its_frames(self):
        frames = [Picture(pixel_format.RGBA8, 1, 1, [bytes((value, value, value, 255))]) for value in (0, 51, 102)]
        self.assert_mean(FullSizeMean().of(frames), (0.2, 0.2, 0.2))

    def test_a_sampled_mean_is_close_to_the_full_count(self):
        # 256 x 256 in BC1, brighter towards the bottom and striped every 32 pixels: a sampler that looked at the
        # top rows only, or fell in step with the stripes, would be far off.
        blocks = bytearray()
        for block_row in range(64):
            for block_column in range(64):
                bright = (block_row * 255 // 63) if (block_column // 4) % 2 else 20
                colour = (bright >> 3) << 11 | (bright >> 2) << 5 | (bright >> 3)
                blocks += struct.pack("<HHI", colour, colour // 2, (block_row * 2654435761 + block_column) & 0xFFFFFFFF)
        picture = Picture(pixel_format.BC1, 256, 256, [bytes(blocks)])
        sampling = FullSizeMean()
        sampling.MOST_BLOCKS = 1024                        # a quarter of the picture's 4,096 blocks
        for sampled, counted in zip(sampling.of([picture]), FullSizeMean().of([picture])):
            self.assertAlmostEqual(sampled, counted, delta=0.01)
        self.assertEqual(sampling.of([picture]), sampling.of([picture]))     # the same blocks every time


class FlipBookCutterTest(unittest.TestCase):
    @staticmethod
    def sheet_level(frames, columns, rows, frame_blocks_wide, frame_blocks_high, block_bytes):
        """One level of a sprite sheet put together from its frames' own blocks, row of blocks by row of blocks."""
        level = bytearray()
        for row in range(rows):
            for block_row in range(frame_blocks_high):
                for column in range(columns):
                    start = block_row * frame_blocks_wide * block_bytes
                    level += frames[row * columns + column][start:start + frame_blocks_wide * block_bytes]
        return bytes(level)

    def test_block_frames_come_out_whole_with_the_levels_that_can_be_cut(self):
        # A sheet of 4 x 2 frames, each 8 x 8 pixels in BC3, with three levels. On the third level a frame is
        # 2 x 2 pixels, half a block: it can't be cut out, so the frames get two levels and the game makes the rest.
        random_bytes = random.Random(7)
        level_0 = [random_bytes.randbytes(4 * 16) for _ in range(8)]       # 2 x 2 blocks a frame
        level_1 = [random_bytes.randbytes(16) for _ in range(8)]           # 1 block a frame
        sheet = Picture(pixel_format.BC3, 32, 16, [self.sheet_level(level_0, 4, 2, 2, 2, 16),
                                                   self.sheet_level(level_1, 4, 2, 1, 1, 16),
                                                   random_bytes.randbytes(2 * 16)])
        frames = FlipBookCutter().cut(sheet, 4, 2)
        self.assertEqual([(frame.width, frame.height, len(frame.levels)) for frame in frames], [(8, 8, 2)] * 8)
        self.assertEqual([frame.levels[0] for frame in frames], level_0)
        self.assertEqual([frame.levels[1] for frame in frames], level_1)
        self.assertEqual(len(FlipBookCutter().cut(sheet, 4, 2, frame_count=7)), 7)     # a last row that isn't full

    def test_what_cannot_be_cut_is_refused_with_the_reason(self):
        sheet = block_picture(16, pixel_format.BC1)
        for columns, rows, frame_count, why in ((3, 1, 0, "equal frames"), (8, 1, 0, "4-pixel blocks"),
                                                (2, 2, 5, "5 frames"), (1, 1, 0, "1 frames"), (65, 1, 0, "grid")):
            with self.assertRaises(ConversionError, msg=why) as refused:
                FlipBookCutter().cut(sheet, columns, rows, frame_count)
            self.assertIn(why, str(refused.exception))


class CamoSetFinderTest(unittest.TestCase):
    def find(self, names, take_every_picture=True):
        finder = CamoSetFinder(take_every_picture)
        return finder.find([source_file(name, b"") for name in names]), finder

    def test_maps_of_one_camo_are_grouped_and_named(self):
        sets, _ = self.find(["pack/tiger_c.iwi", "pack/tiger_s.iwi", "pack/tiger_n.iwi", "pack/lava_c.dds",
                             "pack/lava.camo.txt", "pack/readme.txt"])
        self.assertEqual([camo_set.identity for camo_set in sets], ["pack/lava", "pack/tiger"])
        tiger = sets[1]
        self.assertEqual(sorted(tiger.files), [CamoMap.COLOUR, CamoMap.SPECULAR])
        self.assertEqual(tiger.unused, ["tiger_n.iwi"])
        self.assertEqual([file.name for file in sets[0].settings_files], ["lava.camo.txt"])
        self.assertRegex(tiger.camo_id, r"^camo_[0-9a-f]{12}$")

    def test_a_folder_with_one_camo_is_named_by_the_folder(self):
        sets, _ = self.find(["Weapons/AK47/Gold/weapon_camo_c.iwi", "Weapons/AK47/Gold/weapon_camo_s.iwi"])
        self.assertEqual(len(sets), 1)
        self.assertEqual(sets[0].identity, "Weapons/AK47/Gold")

    def test_a_folder_that_every_game_has_names_no_camo(self):
        sets, _ = self.find(["main/iw_07.iwd/images/lava_c.iwi", "gold/raw/images/gold_c.iwi", "sand_c.iwi"])
        self.assertEqual([camo_set.name for camo_set in sets], ["sand", "gold / gold", "lava"])

    def test_of_a_games_archives_only_its_guns_camos_are_taken(self):
        names = ("bo1/main/a.iwd/images/camo_gold_c.iwi", "bo1/main/a.iwd/images/c_usa_mp_camo_c.iwi",
                 "bo1/main/b.iwd/images/menu_camo_gold.iwi", "bo1/main/b.iwd/images/camo_gold_n.iwi",
                 "mod/main/z.iwd/images/dark_camo_c.iwi", "exported/dark_camo_c.dds", "exported/camo_gold_c.dds")
        files = [source_file(name, b"") for name in names]
        for file in files:
            file.archive = file.path.split("/images/")[0] if ".iwd" in file.path else None
        finder = CamoSetFinder(False)
        found = finder.find(files)
        self.assertEqual([camo_set.identity for camo_set in found if not camo_set.doubt],
                         ["bo1/main/a.iwd/images/camo_gold", "exported/camo_gold", "exported/dark_camo",
                          "mod/main/z.iwd/images/dark_camo"])
        self.assertEqual(sorted(camo_set.identity.rsplit("/", 1)[1] for camo_set in found if camo_set.doubt),
                         ["c_usa_mp_camo"])
        self.assertEqual(finder.skipped, {"bo1/main/b.iwd/images/menu_camo_gold.iwi": "a menu's small picture of a camo"})
        self.assertFalse(any(camo_set.doubt for camo_set in CamoSetFinder(True).find(files)))
        self.assertEqual(len(CamoSetFinder(True).find(files)), 6)

    def test_the_name_of_the_pack_tells_equal_paths_apart(self):
        ids, names = set(), []
        for pack, title in (("Pack one", ""), ("Pack two", ""), ("cod4", "Call of Duty 4: Modern Warfare")):
            file = source_file("main/iw_07.iwd/images/gold_c.iwi", b"")
            file.pack, file.pack_title = pack, title
            (camo_set,), _ = CamoSetFinder(True).find([file]), None
            ids.add(camo_set.camo_id)
            names.append(camo_set.name)
        self.assertEqual(len(ids), 3)
        self.assertEqual(names, ["Pack one / gold", "Pack two / gold", "Call of Duty 4: Modern Warfare / gold"])

    def test_of_a_long_name_the_end_is_kept(self):
        sets, _ = self.find(["a very long folder name/" * 6 + "gold/camo_c.iwi"])
        self.assertEqual(len(sets[0].name), 96)
        self.assertTrue(sets[0].name.startswith("...") and sets[0].name.endswith(" / gold"), sets[0].name)

    def test_the_games_own_format_wins_over_an_export_of_the_same_name(self):
        sets, _ = self.find(["a/tiger_c.png", "a/tiger_c.iwi", "a/tiger_c.dds"])
        self.assertEqual(sets[0].files[CamoMap.COLOUR].name, "tiger_c.iwi")

    def test_a_whole_game_folder_gives_only_pictures_named_camo(self):
        names = ["images/brick_c.iwi", "images/weapon_camo_gold_c.iwi", "images/photo.jpg", "images/camo_red_c.jpg"]
        sets, finder = self.find(names, False)
        self.assertEqual([camo_set.identity for camo_set in sets], ["images/weapon_camo_gold"])
        self.assertEqual(sets[0].files[CamoMap.COLOUR].name, "weapon_camo_gold_c.iwi")
        self.assertEqual(list(finder.skipped), ["images/camo_red_c.jpg"])     # a photo is no loss, a camo would be
        self.assertEqual(sorted(self.find(names)[1].skipped), ["images/camo_red_c.jpg", "images/photo.jpg"])

    def test_names_that_say_how_a_camo_moves(self):
        sets, _ = self.find(["a/plasma_scroll.dds", "a/fire_4x2_c.png", "a/lava_c.dds", "a/lava_scroll.dds"])
        by_identity = {camo_set.identity: camo_set for camo_set in sets}
        self.assertEqual(by_identity["a/fire_4x2"].name_grid, (4, 2))
        self.assertEqual({kind: file.name for kind, file in by_identity["a/lava"].maps.items()},
                         {CamoMap.COLOUR: "lava_c.dds", CamoMap.GLOW: "lava_scroll.dds"})
        # Without a picture for it to glow behind, the glow is the camo itself.
        alone = by_identity["a/plasma"]
        self.assertTrue(alone.is_a_lone_glow and not by_identity["a/lava"].is_a_lone_glow)
        self.assertEqual({kind: file.name for kind, file in alone.maps.items()}, {CamoMap.COLOUR: "plasma_scroll.dds"})

    def test_of_a_still_and_a_moving_pack_a_punch_camo_in_one_folder_the_still_one_is_taken(self):
        moving = ["a/packapunch_mov_c.iwi", "a/packapunch_mov_s.iwi", "a/packapunch_mov_scroll.iwi"]
        both, _ = self.find(moving + ["a/camo_packapunch_c.iwi"])
        self.assertEqual([sorted(camo_set.files) for camo_set in both], [[CamoMap.COLOUR]])
        alone, _ = self.find(moving)
        self.assertEqual([sorted(camo_set.files) for camo_set in alone],
                         [[CamoMap.COLOUR, CamoMap.SPECULAR, CamoMap.GLOW]])


class CamoBuilderTest(unittest.TestCase):
    def build(self, files, take_every_picture=True):
        (camo_set,) = CamoSetFinder(take_every_picture).find([source_file(path, data) for path, data in files])
        return CamoBuilder().build(camo_set)

    def test_a_still_camo(self):
        built = self.build([("pack/tiger_c.png", TestPng.of_pixels(8, 8))])
        self.assertEqual(built.error, "")
        self.assertFalse(built.camo.animation.moves)
        self.assertEqual(built.camo.maps[0].picture.levels[0], TestPixels.rgba(8, 8))

    def test_a_glow_slides_at_the_usual_speeds_or_at_those_of_its_settings(self):
        files = [("a/lava_c.png", TestPng.of_pixels(8, 8)), ("a/lava_scroll.png", TestPng.of_pixels(4, 4))]
        usual = self.build(files)
        self.assertEqual(usual.camo.animation.glow.speeds, (0.02, 0.12, 0.24, 0.06))
        self.assertFalse(usual.camo.animation.crawls)                  # what it glows behind stands still
        self.assertTrue(usual.name.endswith("(moving)"))
        self.assertEqual(usual.camo.map_of(CamoMap.GLOW).picture.levels[0], TestPixels.rgba(4, 4))
        told = self.build(files + [("a/lava.camo.txt", b"glow_crawl_2 = -1 0\ncrawl = 0 1\n")])
        self.assertEqual(told.camo.animation.glow.speeds, (0.02, 0.12, -1.0, 0.0))
        self.assertEqual((told.camo.animation.crawl_u, told.camo.animation.crawl_v), (0.0, 1.0))

    def test_a_glow_on_its_own_is_the_pattern_and_slides(self):
        built = self.build([("a/plasma_scroll.png", TestPng.of_pixels(8, 8))])
        self.assertIsNone(built.camo.animation.glow)
        self.assertEqual((built.camo.animation.crawl_u, built.camo.animation.crawl_v), (0.02, 0.12))
        self.assertTrue(built.name.endswith("(moving)"))

    def test_a_flip_book_from_its_name_and_from_its_settings(self):
        sheet = TestPixels.rgba(16, 8)
        named = self.build([("a/fire_4x2_c.png", TestPng.of_pixels(16, 8))])
        self.assertEqual((named.camo.animation.frame_count, named.camo.animation.frames_per_second), (8, 15.0))
        frames = named.camo.colour_frames
        self.assertEqual([(frame.width, frame.height) for frame in frames], [(4, 4)] * 8)
        for number, frame in enumerate(frames):           # frame 5 is the second picture of the second row
            left, top = 4 * (number % 4), 4 * (number // 4)
            rows = [sheet[((top + row) * 16 + left) * 4:((top + row) * 16 + left + 4) * 4] for row in range(4)]
            self.assertEqual(frame.levels[0], b"".join(rows), msg=f"frame {number}")
        settings = b"name = Fire\nframes = 2 x 2\nframe_count = 3\nframes_per_second = 24\ncrawl = 1 0\nscale = 2\n"
        told = self.build([("a/fire_c.png", TestPng.of_pixels(16, 8)), ("a/fire.camo.txt", settings)])
        animation = told.camo.animation
        self.assertEqual((animation.frame_count, animation.frames_per_second), (3, 24.0))
        self.assertEqual([(frame.width, frame.height) for frame in told.camo.colour_frames], [(8, 4)] * 3)
        self.assertEqual((animation.crawl_u, told.camo.scale, told.name), (1.0, 2.0, "Fire (moving)"))
        self.assertEqual(CamoFile().read(CamoFile().write(told.camo)).animation.frame_count, 3)

    def test_a_grid_that_does_not_divide_the_picture(self):
        named = self.build([("a/fire_3x3_c.png", TestPng.of_pixels(16, 8))])
        self.assertFalse(named.camo.animation.is_flip_book)
        self.assertTrue(any("can't be cut" in note and "still picture" in note for note in named.notes))
        told = self.build([("a/fire_c.png", TestPng.of_pixels(16, 8)), ("a/fire.camo.txt", b"frames = 3 x 3\n")])
        self.assertIsNone(told.camo)
        self.assertIn("equal frames", told.error)

    def test_gold_is_black_with_a_golden_shine(self):
        """As Black Ops keeps it: nothing is put in the place of the black colour map."""
        black = bytes((0, 0, 0, 255)) * 64
        built = self.build([("a/gold_c.png", TestPng.of_pixels(8, 8, black)), ("a/gold_s.png", TestPng.of_pixels(8, 8)),
                            ("a/gold_env.png", TestPng.of_pixels(4, 4))])
        self.assertEqual([built.camo.map_of(kind).picture.levels[0] for kind in
                          (CamoMap.COLOUR, CamoMap.SPECULAR, CamoMap.ENVIRONMENT)],
                         [black, TestPixels.rgba(8, 8), TestPixels.rgba(4, 4)])
        self.assertEqual(built.notes, [])

    def test_a_black_camo_without_a_shine_is_made_and_noted(self):
        built = self.build([("a/gold_c.png", TestPng.of_pixels(8, 8, bytes((0, 0, 0, 255)) * 64))])
        self.assertIsNotNone(built.camo)
        self.assertEqual(built.notes, ["a black colour map and no other: it makes the gun black"])

    def test_a_shine_without_a_colour_map_is_a_black_camo(self):
        built = self.build([("a/gold_s.png", TestPng.of_pixels(8, 8))])
        self.assertEqual(built.camo.map_of(CamoMap.COLOUR).picture.levels, [bytes((0, 0, 0, 255))])
        self.assertEqual(built.notes, ["no colour map: black under its shine"])

    def test_without_its_colours_a_camo_is_not_made(self):
        broken = self.build([("a/gold_c.png", b"not a picture"), ("a/gold_s.png", TestPng.of_pixels(8, 8))])
        self.assertEqual((broken.camo, broken.error), (None, "its colour map can't be read"))
        self.assertEqual(broken.skipped_files[0][0], "a/gold_c.png")
        env_only = self.build([("a/gold_env.png", TestPng.of_pixels(8, 8))])
        self.assertEqual((env_only.camo, env_only.error), (None, "no colour or specular map could be read"))

    def test_a_file_that_cannot_be_read_is_reported_not_fatal(self):
        built = self.build([("a/gold_c.png", TestPng.of_pixels(8, 8)), ("a/gold_s.png", b"not a picture")])
        self.assertEqual(len(built.camo.maps), 1)
        self.assertEqual(built.skipped_files[0][0], "a/gold_s.png")


class CamoLibraryTest(unittest.TestCase):
    def test_store_list_and_remove(self):
        with tempfile.TemporaryDirectory() as game_folder:
            library = CamoLibrary.in_game_folder(Path(game_folder))
            camo = Camo([CamoMap(CamoMap.COLOUR, block_picture(16))], CamoAnimation(0.0, 0.12))
            library.store("camo_0123456789ab", "Tiger\tstripe", camo)
            with self.assertRaisesRegex(AlreadyThere, "the same as Tigerstripe"):
                library.store("camo_ba9876543210", "Copy", camo)
            library.store("camo_0123456789ab", "Tiger\tstripe", camo)          # its own id is no other camo
            library.store("camo_ba9876543210", "Lava", Camo([CamoMap(CamoMap.COLOUR, block_picture(16))],
                                                            CamoAnimation(0.0, 0.24)))
            library.save_index()
            folder = Path(game_folder, "data", "cod3", "camos")
            rows = (folder / "index.tsv").read_text(encoding="utf-8").splitlines()
            self.assertTrue(rows[0].startswith("#"))
            self.assertEqual(rows[1].split("\t")[:4], ["camo_0123456789ab", "Tigerstripe", "c", "16x16"])
            self.assertEqual(sorted(path.name for path in folder.iterdir()),
                             ["camo_0123456789ab.c3camo", "camo_ba9876543210.c3camo", "index.tsv"])
            again = CamoLibrary.in_game_folder(Path(game_folder))
            self.assertEqual(again.ids(), ["camo_0123456789ab", "camo_ba9876543210"])
            again.remove("camo_0123456789ab")
            again.remove("../../outside")
            again.save_index()
            self.assertEqual(CamoLibrary.in_game_folder(Path(game_folder)).ids(), ["camo_ba9876543210"])
            self.assertFalse((folder / "camo_0123456789ab.c3camo").exists())
            with self.assertRaises(ConversionError):
                library.store("tiger", "Tiger", camo)


class CamoConverterTest(unittest.TestCase):
    def make_pack(self, pack: Path) -> None:
        (pack / "loose").mkdir(parents=True)
        (pack / "loose" / "tiger_c.png").write_bytes(TestPng.of_pixels(16, 16))
        (pack / "loose" / "plasma_scroll.dds").write_bytes(
            TestDds.four_cc(b"DXT5", 16, 16, [TestPixels.colour_blocks(16, 16, 16)]))
        (pack / "loose" / "fire_2x2_c.png").write_bytes(TestPng.of_pixels(16, 16))
        (pack / "loose" / "photo.jpg").write_bytes(b"\xff\xd8\xff")
        with zipfile.ZipFile(pack / "old_game.iwd", "w") as archive:
            archive.writestr("images/weapon_camo_gold_c.iwi",
                             TestIwi.file(5, 11, 16, 16, [TestPixels.colour_blocks(16, 16, 8)]))
        (pack / "mymod").mkdir()
        level = bytes((64 + (i % 97)) for i in range(64 * 64))
        (pack / "mymod" / "zm_mod.xpak").write_bytes(
            TestXpak.file([("i_camo_dragon_c", "BC7_SRGB", "diffuseMap", 64, 64, 1, level)]))

    def test_a_mixed_pack_becomes_camos_the_game_can_list(self):
        with tempfile.TemporaryDirectory() as folder:
            pack, game = Path(folder, "pack"), Path(folder, "game")
            self.make_pack(pack)
            lines = []
            library = CamoLibrary.in_game_folder(game)
            report = CamoConverter(library).convert([pack], Take.ALL, say=lines.append)
            self.assertEqual((report.found, len(report.stored), len(report.failed)), (5, 5, 0), lines)
            self.assertEqual(report.moving, 2)
            self.assertTrue(any("photo.jpg skipped" in line for line in lines))
            names = sorted(built.name for built in report.stored)
            self.assertIn("BO3 / mymod / camo_dragon", names)
            self.assertEqual(len(library.ids()), 5)
            for camo_id in library.ids():
                CamoFile().read((library.folder / (camo_id + ".c3camo")).read_bytes())
            # importing the same pack again changes nothing: same ids, same files
            before = {path.name: path.read_bytes() for path in library.folder.iterdir()}
            CamoConverter(CamoLibrary.in_game_folder(game)).convert([pack], Take.ALL)
            self.assertEqual(before, {path.name: path.read_bytes() for path in library.folder.iterdir()})

    def test_two_packs_with_equal_names_live_side_by_side(self):
        with tempfile.TemporaryDirectory() as folder:
            packs = [Path(folder, name) for name in ("one", "two")]
            for shade, pack in enumerate(packs):
                pack.mkdir()
                (pack / "gold.png").write_bytes(TestPng.of_pixels(16, 16, bytes((shade * 90 + 40, 80, 20, 255)) * 256))
            library = CamoLibrary.in_game_folder(Path(folder, "game"))
            report = CamoConverter(library).convert(packs, Take.ALL)
            self.assertEqual([built.name for built in report.stored], ["one / gold", "two / gold"])
            files = {(library.folder / (camo_id + ".c3camo")).read_bytes() for camo_id in library.ids()}
            self.assertEqual(len(files), 2)
            # a picture picked by itself is the same camo as when its folder is picked
            CamoConverter(library).convert([packs[0] / "gold.png"], Take.ALL)
            self.assertEqual(len(library.ids()), 2)

    def test_a_programs_own_pictures_are_no_camos(self):
        with tempfile.TemporaryDirectory() as folder:
            pack, program = Path(folder, "pack"), Path(folder, "program")
            picture = TestPng.of_pixels(16, 16, bytes((200, 80, 20, 255)) * 256)
            for one in (pack, program):
                (one / "resource").mkdir(parents=True)
                (one / "resource" / "game-icon.png").write_bytes(picture)
            (program / "engine.so").write_bytes(b"\x7fELF")
            library = CamoLibrary.in_game_folder(Path(folder, "game"))
            self.assertEqual(CamoConverter(library).convert([program], Take.FITTING).found, 0)
            self.assertEqual(CamoConverter(library).convert([pack], Take.FITTING).found, 1)

    def test_the_command_line(self):
        with tempfile.TemporaryDirectory() as folder:
            pack, game = Path(folder, "pack"), Path(folder, "game")
            self.make_pack(pack)
            said = io.StringIO()
            with contextlib.redirect_stdout(said), contextlib.redirect_stderr(said):
                self.assertEqual(CommandLine().run(["camos", "import", str(pack), str(game), "--every-picture"]), 0)
                library = CamoLibrary.in_game_folder(game)
                self.assertEqual(len(library.ids()), 5)
                self.assertEqual(CommandLine().run(["camos", "remove", str(game), library.ids()[0]]), 0)
                self.assertEqual(len(CamoLibrary.in_game_folder(game).ids()), 4)
                self.assertEqual(CommandLine().run(["camos", "import", str(pack / "nothing"), str(game)]), 2)
                self.assertEqual(CommandLine().run(["camos", "list", str(game)]), 0)
            self.assertIn("5 of 5 camos imported (2 moving)", said.getvalue())
            self.assertIn("does not exist", said.getvalue())


if __name__ == "__main__":
    unittest.main()
