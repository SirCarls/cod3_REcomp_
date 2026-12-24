"""The next fast file is read while the one before is searched: the same finds, in the same order, with the same words."""
import struct
import tempfile
import threading
import unittest
from pathlib import Path
from unittest import mock

from c3w.converters.camos.camo_file import Camo, CamoFile, CamoMap
from c3w.converters.camos.camo_animation import CamoAnimation
from c3w.converters.errors import ConversionError
from c3w.converters.models.fast_files.format_finder import FormatFinder
from c3w.converters.models.fast_files.open_zones import OpenZones
from c3w.converters.models.fast_files.zone_ahead import ZoneAhead
from c3w.converters.pictures.readers.png_reader import PngReader
from c3w.converters.sources.folder_source import FolderSource

from converter_test_files import TestPixels, TestPng
from test_converters_fast_files import WORLD_AT_WAR, FastFileCase


class FilesAheadTest(FastFileCase):
    NAMES = ("a.ff", "b.ff", "c.ff", "d.ff")

    def setUp(self) -> None:
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.folder = Path(folder.name)
        for number, name in enumerate(self.NAMES):
            model = self.made_up(f"viewmodel_{number}", seed=number)
            file = self.fast_file(WORLD_AT_WAR, model)
            file.add_model(model)
            (self.folder / name).write_bytes(file.file())
        self.files = [file for _path, file in FolderSource(self.folder).files()]
        self.assertEqual(list(self.NAMES), [file.name for file in self.files])

    @staticmethod
    def names_in(zones: OpenZones, file) -> list:
        return [model.name for model in zones.open(file).models()]

    def test_each_file_is_read_once_and_the_next_one_by_another_thread(self) -> None:
        readers = []
        for file in self.files:
            read = file.read
            file.read = lambda file=file, read=read: readers.append((file.name, threading.current_thread())) or read()
        zones = OpenZones(self.files)
        self.assertEqual([[f"viewmodel_{number}"] for number in range(4)],
                         [self.names_in(zones, file) for file in self.files])
        self.assertEqual(list(self.NAMES), [name for name, _thread in readers])
        self.assertEqual([True, False, False, False],
                         [thread is threading.current_thread() for _name, thread in readers])

    def test_another_order_and_files_nobody_announced(self) -> None:
        a, b, c, d = self.files
        for zones in (OpenZones(self.files), OpenZones()):
            self.assertEqual([["viewmodel_0"], ["viewmodel_3"], ["viewmodel_1"], ["viewmodel_0"], ["viewmodel_2"]],
                             [self.names_in(zones, file) for file in (a, d, b, a, c)])

    def test_a_damaged_file_is_said_when_its_turn_comes_and_the_next_is_read(self) -> None:
        whole = (self.folder / "b.ff").read_bytes()
        for damaged, why in ((whole[:-20], "cut short"), (b"no fast file", "can't open"),
                             (whole[:8] + struct.pack("<I", 4242) + b"x" * 5000, "version 4242")):
            (self.folder / "b.ff").write_bytes(damaged)
            zones = OpenZones(self.files)
            self.assertEqual(["viewmodel_0"], self.names_in(zones, self.files[0]))
            with self.subTest(why), self.assertRaisesRegex(ConversionError, why):
                zones.open(self.files[1])
            self.assertEqual(["viewmodel_2"], self.names_in(zones, self.files[2]))

    def test_an_unknown_number_is_still_read_by_what_fits(self) -> None:
        for name in self.NAMES[1:3]:
            data = (self.folder / name).read_bytes()
            (self.folder / name).write_bytes(data[:8] + struct.pack("<I", 4242) + data[12:])
        zones = OpenZones(self.files)
        self.assertEqual([[f"viewmodel_{number}"] for number in range(4)],
                         [self.names_in(zones, file) for file in self.files])
        self.assertEqual(1, len(zones.notes))

    def test_only_files_of_their_own_that_are_not_huge(self) -> None:
        file = self.files[1]
        self.assertTrue(ZoneAhead.is_for(file))
        with mock.patch.object(ZoneAhead, "LARGEST_FILE_BYTES", 10):
            self.assertFalse(ZoneAhead.is_for(file))
        file.is_on_its_own = False                             # it lies in an archive
        self.assertFalse(ZoneAhead.is_for(file))

    def test_a_number_nobody_knows_is_left_to_the_format_finder(self) -> None:
        (self.folder / "a.ff").write_bytes(b"IWffu100" + struct.pack("<I", 4242) + bytes(50))
        self.assertIsNone(FormatFinder.open_by_its_number(self.files[0]))


class SameCamoTest(unittest.TestCase):
    """Whether two camos would be the same file is told without making the files."""

    @staticmethod
    def camo(pixels: bytes = TestPixels.rgba(8, 8), kinds=(CamoMap.COLOUR,), scale: float = 1.0) -> Camo:
        return Camo([CamoMap(kind, PngReader().read(TestPng.of_pixels(8, 8, pixels))) for kind in kinds], scale=scale)

    def test_it_says_what_the_files_say(self) -> None:
        others = [self.camo(), self.camo(bytes((9, 9, 9, 255)) * 64), self.camo(scale=2.0),
                  self.camo(kinds=(CamoMap.COLOUR, CamoMap.SPECULAR)),
                  Camo(self.camo().maps, CamoAnimation(crawl_u=0.5))]
        for one in others:
            for other in others:
                self.assertEqual(CamoFile().write(one) == CamoFile().write(other),
                                 CamoFile.would_be_the_same(one, other))


if __name__ == "__main__":
    unittest.main()
