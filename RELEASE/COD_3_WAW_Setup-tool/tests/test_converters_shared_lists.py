"""What several places, two windows of the tool and its command line share: the places' names, the list of places, the
game's lists of camos and gloves, and what the pool says of them."""
import contextlib
import io
import json
import os
import tempfile
import threading
import unittest
from pathlib import Path
from unittest import mock

import test_converters_locked_games as locked_games
from converter_test_files import TestGif, TestPng
from edge_case_files import FailingDrive
from test_camos_gloves import CancelAfter, PageTest
from test_converters_pool_look import PoolTest

from c3w.camos_gloves import Camos, PoolText, Sources, Unsure
from c3w.common import Cancelled, SetupError
from c3w.converters.asset_library import AssetLibrary
from c3w.converters.camos.camo_library import CamoLibrary
from c3w.converters.command_line import CommandLine
from c3w.converters.errors import ImportEnded
from c3w.converters.import_lock import ImportLock
from c3w.converters.pool.found_thing import FoundThing
from c3w.converters.pool.pool_look import PoolLook
from c3w.converters.rippers.ripper_folders import RipperFolders
from c3w.converters.sources.pack_names import PackNames
from c3w.converters.sources.source_list import SourceList


class PackNamesTest(unittest.TestCase):
    def setUp(self) -> None:
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.folder = Path(folder.name)

    def pack(self, path: str) -> Path:
        (self.folder / path).mkdir(parents=True)
        return self.folder / path

    def test_the_first_keeps_its_name_and_the_others_get_longer_ones(self):
        places = [self.pack(path) for path in ("a/camos", "b/Camos", "b/c/camos", "other/b/camos")]
        names = PackNames(places)
        self.assertEqual([names.of(place) for place in places],
                         ["camos", "Camos (b)", "camos (c)", "camos (other)"])

    def test_pictures_of_one_folder_are_of_one_pack(self):
        first, second = self.pack("a/camos"), self.pack("b/camos")
        pictures = [folder / name for folder in (first, second) for name in ("gold.png", "ice.png")]
        for picture in pictures:
            picture.write_bytes(TestPng.of_pixels(1, 1))
        names = PackNames([*pictures, second])
        self.assertEqual([names.of(place) for place in (*pictures, second)], ["camos"] * 2 + ["camos (b)"] * 3)

    def test_a_longer_name_is_kept_when_the_first_is_gone(self):
        first, second, third = (self.pack(path) for path in ("a/camos", "b/camos", "c/camos"))
        longer = PackNames([first, second]).longer
        names = PackNames([second, third], longer)
        self.assertEqual([names.of(second), names.of(third)], ["camos (b)", "camos"])

    def test_as_many_as_one_likes(self):
        place = self.pack("camos")
        taken = {Path(f"/gone/{number}"): f"camos ({name})" for number, name in enumerate(place.parts[1:-1] + ("2",))}
        self.assertEqual(PackNames([self.pack("x/camos"), place], taken).of(place), "camos (3)")


class PacksWithOneNameTest(PoolTest):
    """Two folders called "camos", each with its own gold.png."""

    def setUp(self) -> None:
        super().setUp()
        self.packs = [self.pack.parent / where / "camos" for where in ("Downloads", "Backups")]
        for shade, pack in enumerate(self.packs, 1):
            pack.mkdir(parents=True)
            (pack / "gold.png").write_bytes(TestPng.of_pixels(4, 4, bytes((90 * shade, 0, 0, 255)) * 16))

    def test_both_arrive_and_the_pool_said_so(self):
        contents = self.look(self.add(*self.packs))
        self.assertEqual(contents.count(FoundThing.CAMO), 2)
        self.assertIn("Added 2 camos", Sources(self.output).convert(self.log, threading.Event()))
        self.assertEqual(sorted(self.names(Camos)), ["camos (Backups) / gold", "camos / gold"])

    def test_the_second_added_later_does_not_replace_the_first_nor_is_it_said_to_be_there(self):
        self.press(self.packs[0])
        contents = self.look(self.add(self.packs[1]))
        self.assertEqual(self.names_of(contents), ["camos (Backups) / gold"])
        self.press(self.packs[1])
        Sources(self.output).remove([self.packs[0]])
        self.press(self.packs[1])
        self.assertEqual(len(self.names(Camos)), 2)


class SourceListTest(PageTest):
    def setUp(self) -> None:
        super().setUp()
        self.file = self.output.joinpath(*SourceList.FILE)

    def test_a_damaged_list_is_set_aside_and_not_written_over(self):
        for text in ("", '{"sources": 3}', '{"sources": [{"place": "/a pack"', "[" * 100000):
            with self.subTest(text[:40]):
                self.file.write_text(text)
                Sources(self.output).add([self.pack])
                self.assertEqual(Sources(self.output).places(), [self.pack])
                self.assertEqual(self.file.with_name(self.file.name + SourceList.SET_ASIDE).read_text(), text)

    def test_one_that_cannot_be_read_now_is_left_alone(self):
        Sources(self.output).add([self.pack])
        before = self.file.read_bytes()
        with mock.patch.object(Path, "read_text", side_effect=PermissionError(13, "Permission denied")):
            self.assertEqual(Sources(self.output).places(), [])
            with self.assertRaises(SetupError) as refused:
                Sources(self.output).add([self.output])
        self.assertIn("Permission denied", str(refused.exception))
        self.assertEqual(self.file.read_bytes(), before)

    def test_what_another_window_changed_meanwhile_is_kept(self):
        mine, other = (SourceList.in_game_folder(self.output) for _ in range(2))
        mine.add([self.pack])
        other.add([self.output])
        mine.set_done(self.pack, "stamp")
        self.assertEqual(SourceList.in_game_folder(self.output).places(), [self.pack, self.output])
        other.remove([self.pack])
        mine.set_done(self.pack, "stamp")
        self.assertEqual(SourceList.in_game_folder(self.output).places(), [self.output])

    def test_a_longer_name_stands_in_the_list(self):
        twin = self.pack.parent / "other" / self.pack.name
        twin.mkdir(parents=True)
        Sources(self.output).add([self.pack, twin])
        rows = json.loads(self.file.read_text())["sources"]
        self.assertEqual([row.get("called") for row in rows], [None, "My pack (other)"])


class ChangeWhileImportingTest(PageTest):
    """An import that is running would write its own list over any change made meanwhile."""

    def setUp(self) -> None:
        super().setUp()
        self.pictures("camo_gold", "camo_red")
        self.press()
        self.ids = CamoLibrary.in_game_folder(self.output).ids()
        self.data = self.output / "data" / "cod3"

    def test_nothing_is_changed(self):
        with ImportLock(self.data):
            for change in (lambda: Camos(self.output).remove(self.ids[:1]), lambda: Unsure(self.output).add(["x"]),
                           lambda: Unsure(self.output).drop(["x"])):
                with self.assertRaises(SetupError) as refused:
                    change()
                self.assertIn(ImportLock.HELD_BY_ANOTHER, str(refused.exception))
            complained = io.StringIO()
            with contextlib.redirect_stderr(complained):
                self.assertEqual(CommandLine().run(["camos", "remove", str(self.output), self.ids[0]]), 1)
            self.assertIn(ImportLock.HELD_BY_ANOTHER, complained.getvalue())
        self.assertEqual(CamoLibrary.in_game_folder(self.output).ids(), self.ids)
        self.assertIn("Removed 1 camo", Camos(self.output).remove(self.ids[:1]))

    def test_a_change_starts_from_the_list_as_it_is_now(self):
        mine = CamoLibrary.in_game_folder(self.output)
        Camos(self.output).remove(self.ids[:1])
        with mine.alone() as library:
            library.save_index()
        self.assertEqual(CamoLibrary.in_game_folder(self.output).ids(), self.ids[1:])

    @unittest.skipIf(os.name == "nt", "a folder can't be kept from being changed there")
    def test_one_that_cannot_be_deleted_costs_none_of_the_others_its_line(self):
        real_unlink = Path.unlink

        def unlink(path, *arguments, **options):
            if path.stem == self.ids[1]:
                raise PermissionError(13, "Permission denied")
            real_unlink(path, *arguments, **options)

        with mock.patch.object(Path, "unlink", unlink), self.assertRaises(SetupError) as stopped:
            Camos(self.output).remove(self.ids)
        self.assertIn("1 camo of 2 removed", str(stopped.exception))
        self.assertEqual(CamoLibrary.in_game_folder(self.output).ids(), self.ids[1:])

    def test_a_move_that_ends_early_leaves_no_line_without_a_file(self):
        shelf = CamoLibrary(self.data / "elsewhere")
        with contextlib.suppress(ImportEnded):
            list(shelf.take_from(CamoLibrary.in_game_folder(self.output), self.ids))
        game = CamoLibrary.in_game_folder(self.output)
        with FailingDrive(1), self.assertRaises(OSError):        # the list can be written, the first file not
            list(game.take_from(shelf, self.ids))
        with FailingDrive(9):
            self.assertEqual(list(game.take_from(shelf, self.ids[:1])), self.ids[:1])
        lines = (self.data / "camos" / AssetLibrary.INDEX_NAME).read_text().splitlines()[1:]
        self.assertEqual([line.split("\t")[0] for line in lines], self.ids[:1])


class PoolKeepsUpTest(PoolTest):
    """What the pool says when the game's lists change after the look."""

    def test_after_a_conversion_that_was_cancelled_and_after_removing(self):
        self.pictures("camo_gold", "camo_red", "camo_blue")
        self.look(self.add())
        for questions in range(1, 200):                          # until it lasts to the first camo
            with contextlib.suppress(Cancelled):
                Sources(self.output).convert(self.log, CancelAfter(questions))
            if self.names(Camos):
                break
        there = len(self.names(Camos))
        self.assertIn(there, (1, 2))
        with mock.patch.object(PoolLook, "_look_at", side_effect=AssertionError("a place was read again")):
            self.pool.note_converted()
            contents = self.pool.contents()
        self.assertEqual((contents.number_in(FoundThing.IN_GAME), contents.count(FoundThing.CAMO)), (there, 3 - there))
        Camos(self.output).remove(CamoLibrary.in_game_folder(self.output).ids())
        self.assertEqual(self.pool.contents().count(FoundThing.CAMO), 3)

    def test_what_was_unsure_is_unsure_again_when_it_is_removed(self):
        thing = FoundThing(FoundThing.CAMO, "coat", None, FoundThing.UNSURE, "a coat?", False, 1, None, "", "id", "a coat?")
        there = thing.marked(True)
        self.assertEqual((there.state, there.why), (FoundThing.IN_GAME, ""))
        self.assertEqual((there.marked(True), there.marked(False)), (there, thing))
        broken = thing._replace(state=FoundThing.UNREADABLE)
        self.assertEqual(broken.marked(True), broken)

    def test_only_the_moving_pictures_count_once_a_frame(self):
        gif = TestGif(8, 8, [(0, 0, 0), (255, 0, 0)])
        for shade in (0, 1, 0, 1, 0):
            gif.add(bytes((shade,)) * 64, 8, 8)
        (self.pack / "camo_wave_c.gif").write_bytes(gif.file())
        (self.pack / "camo_wave_s.png").write_bytes(TestPng.of_pixels(64, 64))
        contents = self.look(self.add())
        self.assertEqual(contents.bytes_needed, 5 * 8 * 8 * 4 + 64 * 64 * 4)

    def test_what_a_system_keeps_for_itself_is_not_looked_at(self):
        self.pictures("camo_gold")
        for folder in ("$RECYCLE.BIN", ".Trash-1000", ".git", "__MACOSX"):
            (self.pack / folder / "x").mkdir(parents=True)
            (self.pack / folder / "x" / "camo_old.png").write_bytes(TestPng.of_pixels(2, 2))
        self.assertEqual(self.look(self.add()).count(FoundThing.CAMO), 1)


class GameThatIsOpenedLaterTest(unittest.TestCase):
    setUp, put_ripper, RIPPER = (getattr(locked_games.LockedGameTest, name) for name in ("setUp", "put_ripper", "RIPPER"))

    def test_the_pool_does_not_say_that_nothing_is_in_it(self):
        self.put_ripper()
        SourceList.in_game_folder(self.cod3).add([self.game])
        look = PoolLook(self.cod3, get_ripper=RipperFolders([self.rippers]).folder_of)
        (place,) = look.run().places
        self.assertEqual(PoolText.place(place), "opened when you put things in the game")


class CommandLineEndsTest(PageTest):
    """The exit code: 0 when the places' camos are in the game now, whether they were before or not."""

    def run_line(self, *arguments) -> int:
        with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):
            return CommandLine().run([str(argument) for argument in arguments])

    def test_the_same_again_is_no_failure(self):
        self.pictures("camo_gold")
        twin = self.pack.parent / "twin"
        twin.mkdir()
        (twin / "camo_gold.png").write_bytes((self.pack / "camo_gold.png").read_bytes())
        self.assertEqual([self.run_line("camos", "import", place, self.output) for place in (self.pack, twin, twin)],
                         [0, 0, 0])
        self.assertEqual([self.run_line("all", "import", place, self.output) for place in (self.pack, twin)], [0, 0])
        empty = self.pack.parent / "empty"
        empty.mkdir()
        self.assertEqual(self.run_line("camos", "import", empty, self.output), 1)

    @unittest.skipIf(os.name == "nt", "a link needs a right there that players don't have")
    def test_a_link_is_the_place_it_leads_to(self):
        self.pictures("camo_gold")
        link = self.pack.parent / "link"
        link.symlink_to(self.pack)
        self.run_line("all", "import", link, self.output)
        self.assertEqual(Sources(self.output).places(), [self.pack.resolve()])


class FilesToPickTest(unittest.TestCase):
    def test_parts_and_files_without_an_ending(self):
        kinds = dict(Sources.files_to_pick())
        self.assertIn("*.001", kinds["All of these"].split())
        self.assertEqual(kinds["Every file"], "*")


if __name__ == "__main__":
    unittest.main()
