"""What every import does the same way, however it ends: made-up pictures and models, in a folder of their own."""
import errno
import os
import tempfile
import unittest
from pathlib import Path
from unittest import mock

from c3w.converters.camos.camo_animation import CamoAnimation
from c3w.converters.camos.camo_converter import CamoConverter
from c3w.converters.camos.camo_file import Camo, CamoMap
from c3w.converters.camos.camo_library import CamoLibrary
from c3w.converters.converter import Take
from c3w.converters.gloves.arms_library import ArmsLibrary
from c3w.converters.gloves.glove_converter import GloveConverter
from c3w.converters.pictures import pixel_format
from c3w.converters.pictures.picture import Picture

from arms_test_models import TestArms
from converter_test_files import TestPixels, TestPng
from model_test_files import TestSemodel


class ImportTest(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.pack, self.game = Path(folder.name) / "pack", Path(folder.name) / "game"
        self.pack.mkdir()
        self.steps = []
        for shade, name in enumerate(("a", "b", "c", "d")):                  # (equal ones would be one camo)
            (self.pack / f"{name}.png").write_bytes(TestPng.of_pixels(8, 8, bytes((shade * 60, 80, 20, 255)) * 64))

    def camos(self) -> CamoLibrary:
        return CamoLibrary.in_game_folder(self.game)

    def import_camos(self, **options):
        return CamoConverter(self.camos()).convert([self.pack], Take.ALL,
                                                   progress=lambda *step: self.steps.append(step), **options)

    def assert_what_is_stored_is_listed(self, count: int) -> None:
        files = sorted(path.name for path in self.camos().folder.iterdir() if path.name != "index.tsv")
        self.assertEqual(files, sorted(camo_id + ".c3camo" for camo_id in self.camos().ids()))
        self.assertEqual(len(files), count)

    def test_it_tells_how_far_it_is(self):
        report = self.import_camos()
        self.assertEqual((self.steps, report.ended_early), ([(0, 4), (1, 4), (2, 4), (3, 4), (4, 4)], ""))
        self.assert_what_is_stored_is_listed(4)

    def test_a_stopped_import_keeps_what_it_made(self):
        report = self.import_camos(should_stop=lambda: self.steps[-1][0] == 2)
        self.assertEqual((len(report.stored), report.ended_early), (2, "it was stopped"))
        self.assertIn("2 of 4 camos imported", report.lines[-1])
        self.assert_what_is_stored_is_listed(2)

    def test_an_import_can_be_stopped_before_the_first(self):
        report = self.import_camos(should_stop=lambda: True)
        self.assertEqual((len(report.stored), report.found, report.ended_early), (0, 4, "it was stopped"))
        self.assert_what_is_stored_is_listed(0)

    def test_a_full_drive_ends_it(self):
        with self.with_room_for(2):
            report = self.import_camos()
        self.assertEqual((len(report.stored), report.failed, report.ended_early), (2, [], "the drive is full"))
        self.assert_what_is_stored_is_listed(2)

    def with_room_for(self, count: int):
        """A drive with no room for more than this many camos (but for the list, as it is far smaller)."""
        replace = os.replace

        def put_there(source, target):
            if str(target).endswith(".c3camo") and len(list(Path(target).parent.glob("*.c3camo"))) == count:
                raise OSError(errno.ENOSPC, os.strerror(errno.ENOSPC))
            replace(source, target)
        return mock.patch("c3w.converters.asset_library.os.replace", side_effect=put_there)

    def test_an_error_in_the_tool_itself_leaves_the_list_right(self):
        def fail_at_the_third(*step):
            self.steps.append(step)
            if step[0] == 3:
                raise KeyboardInterrupt
        with self.assertRaises(KeyboardInterrupt):
            CamoConverter(self.camos()).convert([self.pack], Take.ALL, progress=fail_at_the_third)
        self.assert_what_is_stored_is_listed(3)

    def test_gloves_can_be_stopped_too(self):
        for size in (1, 2, 3):
            arms = TestArms()
            for bone in arms.bones:
                bone.position = tuple(size * number for number in bone.position)
            (self.pack / f"hands_{size}.semodel").write_bytes(TestSemodel.file(arms.model()))
        library = ArmsLibrary.in_game_folder(self.game)
        report = GloveConverter(library).convert([self.pack], progress=lambda *step: self.steps.append(step),
                                                 should_stop=lambda: self.steps[-1][0] == 2)
        self.assertEqual((len(report.stored), report.ended_early), (2, "it was stopped"), report.lines)
        self.assertEqual([entry.name for entry in ArmsLibrary.in_game_folder(self.game).entries()],
                         ["hands 1", "hands 2"])


class EntriesTest(unittest.TestCase):
    def test_a_camo_in_words(self):
        with tempfile.TemporaryDirectory() as game:
            library = CamoLibrary.in_game_folder(Path(game))
            colour = CamoMap(CamoMap.COLOUR, Picture(pixel_format.RGBA8, 8, 4, [TestPixels.rgba(8, 4)]))
            library.store("camo_000000000001", "Still", Camo([colour]))
            library.store("camo_000000000002", "Moving", Camo([colour], CamoAnimation(crawl_v=0.5)))
            library.save_index()
            self.assertEqual([entry[1:] for entry in CamoLibrary.in_game_folder(Path(game)).entries()],
                             [("Still", "8 x 4"), ("Moving", "8 x 4")])


if __name__ == "__main__":
    unittest.main()
