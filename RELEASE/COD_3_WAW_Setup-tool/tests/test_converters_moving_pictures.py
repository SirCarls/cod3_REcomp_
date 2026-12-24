"""Tests for animated .gif files as moving camos, and for .bmp files."""
import random
import unittest
from unittest import mock

from converter_test_files import TestBmp, TestGif, TestPixels, TestPng

from c3w.converters.camos.camo_builder import CamoBuilder
from c3w.converters.camos.camo_file import CamoFile, CamoMap
from c3w.converters.camos.camo_set import CamoSetFinder
from c3w.converters.errors import ConversionError
from c3w.converters.pictures.flip_book_timing import FlipBookTiming
from c3w.converters.pictures.readers.gif_lzw import GifLzwDecoder
from c3w.converters.pictures.readers.picture_reader import PictureReader
from c3w.converters.safety_limits import SafetyLimits
from c3w.converters.sources.source_file import SourceFile

RED, GREEN, BLUE, WHITE = (255, 0, 0), (0, 255, 0), (0, 0, 255), (255, 255, 255)
COLOURS = (RED, GREEN, BLUE, WHITE)
NOTHING = b"\0\0\0\0"


def rgba(*colours) -> bytes:
    return b"".join(NOTHING if colour is None else bytes(colour) + b"\xff" for colour in colours)


def frames_of(gif: TestGif):
    return [picture.levels[0] for picture in PictureReader().read_frames(gif.file()).frames]


class GifLzwDecoderTest(unittest.TestCase):
    def test_unpacks_what_was_packed(self):
        rng = random.Random(3)
        noise = bytes(rng.randrange(256) for _ in range(30000))        # fills the code table several times over
        runs = b"".join(bytes((rng.randrange(16),)) * rng.randrange(1, 400) for _ in range(200))
        for name, pixels, bits in (("noise", noise, 8), ("runs", runs, 4), ("one colour", b"\1" * 5000, 2),
                                   ("one pixel", b"\3", 2)):
            with self.subTest(name):
                self.assertEqual(GifLzwDecoder().decode(TestGif.packed(pixels, bits), bits, len(pixels)), pixels)

    def test_gives_exactly_the_pixels_asked_for(self):
        packed = TestGif.packed(b"\1" * 5000, 2)
        self.assertEqual(GifLzwDecoder().decode(packed, 2, 7), b"\1" * 7)
        self.assertEqual(GifLzwDecoder().decode(packed[:3], 2, 100)[-1:], b"\0")       # cut off: the rest is colour 0

    def test_refuses_what_cannot_be_unpacked(self):
        with self.assertRaises(ConversionError):
            GifLzwDecoder().decode(bytes((0b11111100,) * 8), 2, 100)                    # a code before it was made
        for bits in (0, 9):
            with self.assertRaises(ConversionError):
                GifLzwDecoder().decode(b"\0", bits, 1)


class GifReaderTest(unittest.TestCase):
    def test_a_still_gif_is_a_still_picture(self):
        sequence = PictureReader().read_frames(TestGif(2, 1, COLOURS).add(b"\0\2", 2, 1).file())
        self.assertFalse(sequence.moves)
        self.assertEqual(sequence.first.levels[0], rgba(RED, BLUE))

    def test_images_are_drawn_over_each_other(self):
        gif = TestGif(3, 1, COLOURS)
        gif.add(b"\0\0\0", 3, 1)                                          # stays
        gif.add(b"\1", 1, 1, left=1, afterwards=3)                        # one green pixel, taken away again
        gif.add(b"\2\3", 2, 1, left=1, see_through=3, afterwards=2)       # one blue pixel; its place is cleared
        gif.add(b"\3", 1, 1, left=0)
        self.assertEqual(frames_of(gif), [rgba(RED, RED, RED), rgba(RED, GREEN, RED), rgba(RED, BLUE, RED),
                                          rgba(WHITE, None, None)])

    def test_interlaced_rows_and_own_colours(self):
        pixels = bytes(row % 4 for row in range(19) for _ in range(2))
        expected = rgba(*(COLOURS[row % 4] for row in range(19) for _ in range(2)))
        swapped = rgba(*(COLOURS[3 - row % 4] for row in range(19) for _ in range(2)))
        gif = TestGif(2, 19, COLOURS).add(pixels, 2, 19, interlaced=True)
        gif.add(pixels, 2, 19, own_colours=COLOURS[::-1])
        self.assertEqual(frames_of(gif), [expected, swapped])

    def test_the_speed_comes_from_the_file(self):
        def speed(*delays):
            gif = TestGif(1, 1, COLOURS)
            for number, delay in enumerate(delays):
                gif.add(bytes((number % 4,)), 1, 1, delay=delay)
            sequence = PictureReader().read_frames(gif.file())
            return len(sequence.frames), round(sequence.frames_per_second, 6)
        self.assertEqual(speed(4, 4, 4), (3, 25.0))
        self.assertEqual(speed(0, 1), (2, 10.0))                          # "as fast as you can" is a tenth of a second
        self.assertEqual(speed(10, 30), (4, 10.0))                        # the second image is there three times

    def test_refuses_damaged_files(self):
        whole = TestGif(4, 4, COLOURS).add(bytes(16), 4, 4).add(b"\1" * 16, 4, 4).file()
        for length in range(6, len(whole) - 1):
            try:
                PictureReader().read_frames(whole[:length])
            except ConversionError:
                continue
        with self.assertRaises(ConversionError):
            PictureReader().read_frames(TestGif(4, 4, COLOURS).file())                       # no image
        with self.assertRaises(ConversionError):
            PictureReader().read_frames(TestGif(4, 4, COLOURS).add(b"\1\1", 2, 1, left=3).file())   # sticks out
        with mock.patch.object(SafetyLimits, "MOST_GIF_PIXELS", 60), self.assertRaises(ConversionError):
            PictureReader().read_frames(whole)

    def test_a_long_gif_is_thinned_evenly(self):
        gif = TestGif(1, 1, COLOURS)
        for number in range(300):
            gif.add(bytes((number // 100,)), 1, 1, delay=5)
        sequence = PictureReader().read_frames(gif.file())
        self.assertEqual(len(sequence.frames), 128)
        self.assertAlmostEqual(128 / sequence.frames_per_second, 15.0)                       # still 15 seconds long
        self.assertIn("128 evenly spaced frames of its 300", sequence.note)
        with mock.patch.object(SafetyLimits, "LARGEST_FLIP_BOOK_BYTES", 40):
            self.assertEqual(len(PictureReader().read_frames(gif.file()).frames), 10)


class FlipBookTimingTest(unittest.TestCase):
    def test_even_frames_are_left_alone(self):
        timing = FlipBookTiming([4] * 10, 128)
        self.assertEqual(timing.frame_numbers, list(range(10)))
        self.assertEqual(timing.frames_per_second, 25.0)
        self.assertFalse(timing.was_thinned)

    def test_each_frame_lasts_as_long_as_it_did(self):
        durations = [10, 50, 20, 10]
        timing = FlipBookTiming(durations, 128)
        self.assertEqual(timing.frame_numbers, [0, 1, 1, 1, 1, 1, 2, 2, 3])
        for number, duration in enumerate(durations):
            self.assertAlmostEqual(timing.frame_numbers.count(number) / timing.frames_per_second, duration / 100)

    def test_a_nearly_even_file_does_not_grow(self):
        self.assertEqual(FlipBookTiming([10] * 9 + [11], 128).frame_numbers, list(range(10)))

    def test_the_speed_stays_within_what_the_game_takes(self):
        self.assertEqual(FlipBookTiming([60000, 60000], 128).frames_per_second, 0.1)


class GifCamoTest(unittest.TestCase):
    def build(self, files):
        found = CamoSetFinder(True).find([SourceFile(path, len(data), lambda data=data: data) for path, data in files])
        self.assertEqual(len(found), 1)
        return CamoBuilder().build(found[0])

    def animated(self) -> bytes:
        gif = TestGif(4, 4, ((0, 0, 0),) + COLOURS[1:])
        return gif.add(bytes(16), 4, 4, delay=5).add(b"\1" * 16, 4, 4, delay=5).add(b"\2" * 16, 4, 4, delay=5).file()

    def test_becomes_a_moving_camo(self):
        built = self.build([("a/lava.gif", self.animated()), ("a/lava_s.png", TestPng.of_pixels(4, 4))])
        self.assertEqual(built.error, "")                                 # though its first frame is black
        self.assertEqual((built.camo.animation.frame_count, built.camo.animation.frames_per_second), (3, 20.0))
        self.assertEqual(built.name, "a (moving)")
        read_back = CamoFile().read(CamoFile().write(built.camo))
        self.assertEqual([frame.levels[0][:4] for frame in read_back.colour_frames],
                         [b"\0\0\0\xff", b"\0\xff\0\xff", b"\0\0\xff\xff"])
        self.assertIsNotNone(read_back.map_of(CamoMap.SPECULAR))

    def test_a_settings_file_can_change_its_speed(self):
        settings = b"frames_per_second = 3\ncrawl = 0 1\n"
        built = self.build([("a/lava.gif", self.animated()), ("a/lava.camo.txt", settings)])
        self.assertEqual((built.camo.animation.frames_per_second, built.camo.animation.crawl_v), (3.0, 1.0))

    def test_an_all_black_one_is_kept(self):
        """The player asked for it, and black is a colour a gun can have."""
        gif = TestGif(4, 4, ((0, 0, 0), (0, 0, 0))).add(bytes(16), 4, 4).add(bytes(16), 4, 4)
        self.assertEqual(self.build([("a/lava.gif", gif.file())]).camo.animation.frame_count, 2)

    def test_a_grid_in_its_name_is_not_used(self):
        built = self.build([("a/lava_2x2.gif", self.animated())])
        self.assertEqual(built.camo.animation.frame_count, 3)
        self.assertTrue(any("2 x 2 is not used" in note for note in built.notes))


class BmpReaderTest(unittest.TestCase):
    def test_reads_the_usual_forms(self):
        pixels = bytearray(TestPixels.rgba(5, 3))
        pixels[3::4] = bytes(range(0, 150, 10))                           # an alpha that isn't all 255
        opaque = bytearray(pixels)
        opaque[3::4] = b"\xff" * 15
        masks = (0x00FF0000, 0x0000FF00, 0x000000FF, 0xFF000000)
        for name, data, expected in (("24 bits", TestBmp.file(5, 3, pixels), opaque),
                                     ("top row first", TestBmp.file(5, 3, pixels, top_first=True), opaque),
                                     ("32 bits", TestBmp.file(5, 3, pixels, 32), opaque),
                                     ("32 bits with alpha", TestBmp.file(5, 3, pixels, 32, masks=masks), pixels)):
            with self.subTest(name):
                self.assertEqual(PictureReader().read(data).levels[0], bytes(expected))

    def test_refuses_other_forms_and_cut_off_files(self):
        whole = TestBmp.file(5, 3, TestPixels.rgba(5, 3))
        for bad in (whole[:-1], whole[:60], whole[:28] + b"\x08" + whole[29:], whole[:30] + b"\x01" + whole[31:]):
            with self.assertRaises(ConversionError):
                PictureReader().read(bad)


if __name__ == "__main__":
    unittest.main()
