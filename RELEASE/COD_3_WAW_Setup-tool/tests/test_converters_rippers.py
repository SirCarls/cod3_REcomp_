"""The part that starts a ripper: tried with made-up rippers, small Python programs that behave like the real ones."""
import io
import itertools
import os
import stat
import sys
import tarfile
import tempfile
import textwrap
import time
import unittest
import zipfile
from pathlib import Path
from unittest import mock

from c3w.converters.errors import ConversionError, ImportEnded
from c3w.converters.rippers.level_content import LevelContent
from c3w.converters.rippers.level_lists import LevelLists
from c3w.converters.rippers.names_in_levels import NamesInLevels
from c3w.converters.rippers.open_asset_tools import OpenAssetTools
from c3w.converters.rippers.ripped_game import RippedGame
from c3w.converters.rippers.ripper import Ripper
from c3w.converters.rippers.ripper_list import RipperList
from c3w.converters.rippers.ripper_program import RipperProgram
from c3w.converters.rippers.started_program import StartedProgram
from c3w.converters.rippers.unpacked_ripper import UnpackedRipper
from c3w.converters.rippers.wanted_names import WantedNames
from c3w.converters.safety_limits import SafetyLimits


class MadeUpRipper(RipperProgram):
    """A Python program in the ripper's place."""

    def command(self, arguments):
        return [sys.executable, str(self.path), *arguments]


class RipperCase(unittest.TestCase):
    PLENTY = 0                                   # bytes to keep free: none, so the test's disk is never too full

    def setUp(self):
        place = tempfile.TemporaryDirectory()
        self.addCleanup(place.cleanup)
        self.folder = Path(place.name)
        self.work, self.game = self.folder / "work", self.folder / "game"
        self.work.mkdir()
        self.game.mkdir()

    def program(self, text: str) -> MadeUpRipper:
        path = self.folder / "ripper.py"
        path.write_text(textwrap.dedent(text), "utf-8")
        return MadeUpRipper(path)


class OpenAssetToolsTest(RipperCase):
    PROGRAM = """
        import sys
        from pathlib import Path
        words = sys.argv[1:]
        if "--list" in words:
            print("Zone 'common_mp' (T6)")
            print("Content:")
            print("xmodel, viewhands_seal")
            print("image, camo_gold_c")
        else:
            out = Path(words[words.index("--output-folder") + 1])
            (out / "images").mkdir(parents=True)              # fails when it is started twice
            (out / "images" / "camo_gold_c.dds").write_bytes(words[words.index("--search-path") + 1].encode())
        """

    def test_lists_and_writes_a_level_once(self):
        (self.game / "zone" / "all").mkdir(parents=True)
        (self.game / "zone" / "all" / "common_mp.ff").write_bytes(b"")
        (self.game / "zone" / "all" / "mp.ipak").write_bytes(b"")
        ripper = OpenAssetTools(self.program(self.PROGRAM), "t6", self.game, self.work, self.PLENTY)
        (content,) = ripper.contents()
        self.assertEqual((content.level, content.of("image"), content.of("xmodel")),
                         ("zone/all/common_mp", ["camo_gold_c"], ["viewhands_seal"]))
        for _ in range(2):
            self.assertEqual(ripper.write(content.level, "image", ["camo_gold_c"]), set())
        (picture,) = [path for path in ripper.written.rglob("*") if path.is_file()]
        self.assertEqual(picture.name, "camo_gold_c.dds")
        self.assertEqual(picture.read_text(), str(self.game / "zone" / "all"))
        self.assertEqual([path.name for path in self.work.iterdir()], ["written"])

    def test_endings_in_capitals(self):
        (self.game / "zone").mkdir()
        (self.game / "zone" / "COMMON_MP.FF").write_bytes(b"")
        (self.game / "zone" / "MP.IPAK").write_bytes(b"")
        gets_its_level = "assert Path(words[-1]).is_file(), words[-1]"
        ripper = OpenAssetTools(self.program(self.PROGRAM.replace("out = Path", gets_its_level + "; out = Path", 1)),
                                "t6", self.game, self.work, self.PLENTY)
        (content,) = ripper.contents()
        self.assertEqual(content.level, "zone/COMMON_MP")
        self.assertEqual(ripper.write(content.level, "image", ["camo_gold_c"]), set())
        (picture,) = [path for path in ripper.written.rglob("*") if path.is_file()]
        self.assertEqual(picture.read_text(), str(self.game / "zone"))

    def test_of_a_model_only_what_is_seen_up_close_is_kept(self):
        program = self.program("""
            import sys
            from pathlib import Path
            out = Path(sys.argv[sys.argv.index("--output-folder") + 1], "model_export", "mc")
            out.mkdir(parents=True)
            for name in ("viewhands_US_lod0", "viewhands_US_lod1", "viewhands_us_new_lod0", "tank_lod0"):
                (out / (name + ".xmodel_export")).write_text(name)
            """)
        ripper = OpenAssetTools(program, "t6", self.game, self.work, self.PLENTY)
        self.assertEqual(ripper.write("mp_town", "xmodel", ["mc/viewhands_us"]), set())
        self.assertEqual([path.name for path in ripper.written.rglob("*") if path.is_file()],
                         ["viewhands_US_lod0.xmodel_export"])

    def test_a_picture_it_does_not_write_is_missing_though_it_ends_well(self):
        """So it is asked of another level: each opens other picture packs."""
        ripper = OpenAssetTools(self.program(self.PROGRAM), "t6", self.game, self.work, self.PLENTY)
        self.assertEqual(ripper.write("mp_snow", "image", ["camo_gold_c", "camo_snow_c"]), {"camo_snow_c"})
        self.assertEqual(ripper.refused, [])

    def test_a_folder_that_cannot_be_written_to_costs_only_this_level(self):
        ripper = OpenAssetTools(self.program(self.PROGRAM), "t6", self.game, self.work, self.PLENTY)
        self.work.joinpath("written").write_bytes(b"in the way")
        self.assertEqual(ripper.write("mp_snow", "image", ["camo_gold_c"]), {"camo_gold_c"})
        ((level, why),) = ripper.refused
        self.assertEqual(level, "mp_snow")
        self.assertIn("can't be kept", why)

    def test_a_ripper_that_stops_halfway_keeps_what_it_finished(self):
        program = self.program("""
            import os, sys
            from pathlib import Path
            out = Path(sys.argv[sys.argv.index("--output-folder") + 1], "images")
            out.mkdir(parents=True)
            for time, name in enumerate(("camo_b", "camo_a")):
                (out / (name + ".dds")).write_text(name)
                os.utime(out / (name + ".dds"), (time, time))
            sys.exit("out of memory")
            """)
        ripper = OpenAssetTools(program, "t6", self.game, self.work, self.PLENTY)
        self.assertEqual(ripper.write("mp_town", "image", ["camo_a", "camo_b", "camo_c"]), {"camo_a", "camo_c"})
        self.assertEqual([path.name for path in ripper.written.rglob("*.dds")], ["camo_b.dds"])
        ((level, why),) = ripper.refused
        self.assertEqual(level, "mp_town")
        self.assertIn("out of memory", why)


class StartedProgramTest(RipperCase):
    def test_a_program_that_is_told_to_stop_ends(self):
        path = self.program("import time\nprint('at work', flush=True)\ntime.sleep(600)\n")
        with StartedProgram(path.command([]), self.work, should_stop=lambda: True) as program:
            with self.assertRaises(ImportEnded):
                list(program.lines())

    def test_a_program_that_does_nothing_any_more_is_ended(self):
        path = self.program("import time\nprint('at work', flush=True)\ntime.sleep(600)\n")
        with StartedProgram(path.command([]), self.work, longest_silence=1.0) as program:
            with self.assertRaisesRegex(ConversionError, "did nothing for 0 minutes and was ended"):
                list(program.lines())

    def test_a_program_that_only_writes_is_at_work(self):
        path = self.program("import time\nfor number in range(8):\n    open('out', 'a').write('x')\n    time.sleep(0.4)\n")
        size = lambda: sum(file.stat().st_size for file in self.work.iterdir())
        with StartedProgram(path.command([]), self.work, shows_life=size, longest_silence=1.0) as program:
            self.assertEqual(list(program.lines()), [])
            self.assertTrue(program.ended_well)

    def test_a_computer_that_slept_meanwhile(self):
        """The clock went on for a night, the program did not. It gets its time all the same."""
        path = self.program("import time\nprint('at work', flush=True)\ntime.sleep(2)\nprint('done')\n")
        real_clock, turns = time.monotonic, itertools.count()
        clock = lambda: real_clock() + (8 * 3600 if next(turns) > 3 else 0)
        with mock.patch("c3w.converters.rippers.started_program.time.monotonic", clock):
            with StartedProgram(path.command([]), self.work, longest_silence=600) as program:
                self.assertEqual(list(program.lines()), ["at work", "done"])

    def test_a_program_that_is_not_there_says_so(self):
        with self.assertRaisesRegex(ConversionError, "nothing_here doesn't start"):
            StartedProgram([str(self.folder / "nothing_here")], self.work)


class RipperProgramTest(RipperCase):
    @unittest.skipIf(os.name == "nt", "Windows starts these itself")
    def test_a_windows_program_gets_paths_it_understands(self):
        program = RipperProgram(Path("/opt/Unlinker.exe"), wine="/usr/bin/wine")
        self.assertEqual(program.command(["-h"]), ["/usr/bin/wine", "/opt/Unlinker.exe", "-h"])
        self.assertEqual(program.written_for_it(Path("/games/Call of Duty WWII")), "Z:\\games\\Call of Duty WWII")

    @unittest.skipIf(os.name == "nt", "Windows starts these itself")
    def test_wine_works_in_its_own_folder_and_shows_nothing(self):
        own = RipperProgram(self.folder / "Unlinker.exe", wine="/usr/bin/wine").environment
        self.assertEqual(own["WINEPREFIX"], str(self.folder.resolve() / "wine"))
        self.assertNotIn("DISPLAY", own)
        self.assertIn("PATH", own)
        with mock.patch.dict(os.environ, {"A_SECRET_TOKEN": "x", "PATH": "/bin", "WINEPREFIX": "/theirs"}):
            native = RipperProgram(self.folder / "Unlinker").environment
        self.assertEqual(native["PATH"], "/bin")
        self.assertNotIn("A_SECRET_TOKEN", native)
        self.assertNotIn("WINEPREFIX", native)

    def test_the_first_name_that_is_there_is_taken(self):
        program = self.folder / "Unlinker"
        program.write_bytes(b"")
        program.chmod(program.stat().st_mode | stat.S_IXUSR)
        self.assertEqual(RipperProgram.find(["Other", "Unlinker"], [self.game, self.folder]).path, program)
        self.assertIsNone(RipperProgram.find(["Other"], [self.folder]))


class UnpackedRipperTest(RipperCase):
    FILES = {"Unlinker": b"#!/bin/sh\n", "bin/data/kinds.json": b"{}", "Unlinker.pdb": b"x", "bin/acts-updater.exe": b"x"}

    def tar(self, files) -> Path:
        with tarfile.open(self.folder / "oat-linux.tar.gz", "w:gz") as archive:
            for name, data in files.items():
                entry = tarfile.TarInfo(name)
                entry.size, entry.mode = len(data), 0o644           # as OpenAssetTools' makers pack it
                archive.addfile(entry, io.BytesIO(data))
            link = tarfile.TarInfo("link")
            link.type, link.linkname = tarfile.SYMTYPE, "/etc/passwd"
            archive.addfile(link)
        return self.folder / "oat-linux.tar.gz"

    def zip(self, files) -> Path:
        with zipfile.ZipFile(self.folder / "oat-windows.zip", "w") as archive:
            for name, data in files.items():
                archive.writestr(name, data)
        return self.folder / "oat-windows.zip"

    def test_the_program_can_be_started_and_what_is_not_needed_is_left_out(self):
        for pack in (self.tar, self.zip):
            folder = UnpackedRipper(pack(self.FILES), self.work).folder()
            unpacked = [path.relative_to(folder).as_posix() for path in folder.rglob("*") if path.is_file()]
            self.assertEqual(sorted(unpacked), ["Unlinker", "bin/data/kinds.json"])
            self.assertTrue(os.access(folder / "Unlinker", os.X_OK))
            if os.name != "nt":                                                   # only a program is made one
                self.assertFalse(os.access(folder / "bin" / "data" / "kinds.json", os.X_OK))

    def test_it_is_unpacked_once_and_a_newer_one_beside_it(self):
        first = UnpackedRipper(self.zip(self.FILES), self.work).folder()
        (first / "made by it").write_bytes(b"")
        self.assertTrue((UnpackedRipper(self.zip(self.FILES), self.work).folder() / "made by it").exists())
        newer = UnpackedRipper(self.zip({**self.FILES, "Unlinker": b"newer"}), self.work).folder()
        self.assertNotEqual(newer, first)
        self.assertEqual(len(list(self.work.iterdir())), 2)

    def test_one_that_unpacks_to_far_too_much_or_too_many_is_refused(self):
        for limit, value in (("LARGEST_RIPPER_BYTES", 5), ("MOST_ARCHIVE_ENTRIES", 1)):
            with mock.patch.object(SafetyLimits, limit, value):
                for pack in (self.tar, self.zip):
                    with self.assertRaisesRegex(ConversionError, "can't be unpacked .*far"):
                        UnpackedRipper(pack(self.FILES), self.work).folder()
        self.assertEqual(list(self.work.iterdir()), [])

    def test_what_cannot_be_unpacked_leaves_nothing(self):
        whole = self.zip(self.FILES).read_bytes()
        broken = self.folder / "broken.zip"
        for data in (b"", b"<html>not found</html>", whole[:60], whole.replace(b"#!/bin/sh", b"#!/bin/xx")):
            broken.write_bytes(data)
            with self.assertRaisesRegex(ConversionError, "broken.zip can't be unpacked .*download it again"):
                UnpackedRipper(broken, self.work).folder()
        for name in ("../out", "/out", "C:out", "a\\..\\..\\out"):
            with self.assertRaisesRegex(ConversionError, "leads out of its folder"):
                UnpackedRipper(self.tar({name: b"x"}), self.work).folder()
        self.assertEqual(list(self.work.iterdir()), [])


class RipperListTest(unittest.TestCase):
    def test_every_game_of_a_ripper_is_a_game_this_tool_knows(self):
        from c3w.converters.format_tables import FormatTables
        titles = {row["title"] for row in FormatTables.read("games")["games"]}
        for ripper in RipperList.all():
            self.assertLessEqual(set(ripper.games), titles, ripper.title)

    def test_the_ripper_of_a_game(self):
        self.assertIs(RipperList.for_game("Call of Duty: Black Ops II").kind, OpenAssetTools)
        for title in ("Call of Duty 2", "Call of Duty: WWII", "Call of Duty: Black Ops Cold War"):
            self.assertIsNone(RipperList.for_game(title), title)


class MadeUpLevels(Ripper):
    """A ripper that has two levels and writes an empty file for each thing it is asked for."""
    TITLE = "made-up ripper"
    NAMES = {Ripper.MODEL: ["viewhands_us", "tank"], Ripper.MATERIAL: [], Ripper.PICTURE: ["camo_gold_c", "wall_c"]}
    MORE = {"common_mp": "camo_lost_c", "mp_carentan": "camo_mud_c"}
    asked = 0                       # how many of them went through all levels

    def contents(self):
        MadeUpLevels.asked += 1
        self.refused.append(("damaged", "it can't be opened"))
        for level, more in self.MORE.items():
            yield LevelContent(level, {**self.NAMES, Ripper.PICTURE: [*self.NAMES[Ripper.PICTURE], more]})

    def write(self, level, kind, names):
        failed = {name for name in names if name == "camo_lost_c"}
        for name in set(names) - failed:
            path = self.written / level / kind / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(b"")
        self.refused.extend((level, f"{name} is not there") for name in failed)
        return failed


class RippedGameTest(RipperCase):
    def ripped(self, wanted: WantedNames, levels: LevelLists = None) -> RippedGame:
        program = self.program("")
        levels = levels or LevelLists()
        return RippedGame(self.work, lambda work: MadeUpLevels(program, "t6", self.game, work, self.PLENTY), wanted,
                          lambda ripper: levels.of(self.game, ripper))

    @staticmethod
    def files_in(folder: Path):
        return sorted(path.relative_to(folder).as_posix() for path in folder.rglob("*") if path.is_file())

    def test_only_camos_and_arms_are_written_each_once_and_all_is_gone_afterwards(self):
        with self.ripped(WantedNames(camos=True, arms=True)) as game:
            self.assertEqual(self.files_in(game.write()),
                             ["common_mp/image/camo_gold_c", "common_mp/xmodel/viewhands_us",
                              "mp_carentan/image/camo_mud_c"])
            (_damaged, (level, why)) = game.refused
            self.assertEqual(level, "common_mp")
            self.assertIn("camo_lost_c", why)
        self.assertEqual(list(self.work.iterdir()), [])

    def test_only_one_kind_when_only_one_is_wanted(self):
        with self.ripped(WantedNames(camos=False, arms=True)) as game:
            self.assertEqual(self.files_in(game.write()), ["common_mp/xmodel/viewhands_us"])

    def test_without_the_ripper_there_is_nothing(self):
        with RippedGame(self.work, lambda _work: None, WantedNames(True, True), LevelLists().of) as game:
            self.assertIsNone(game.write())
        self.assertEqual(list(self.work.iterdir()), [])


    def test_the_levels_are_listed_once_for_gloves_and_camos_and_both_are_told_what_was_refused(self):
        MadeUpLevels.asked, levels = 0, LevelLists()
        for wanted, files in ((WantedNames(camos=False, arms=True), ["common_mp/xmodel/viewhands_us"]),
                              (WantedNames(camos=True, arms=False), ["common_mp/image/camo_gold_c",
                                                                     "mp_carentan/image/camo_mud_c"])):
            with self.ripped(wanted, levels) as game:
                self.assertEqual(self.files_in(game.write()), files)
                self.assertEqual(game.refused[0], ("damaged", "it can't be opened"))
        self.assertEqual(MadeUpLevels.asked, 1)


class NamesInLevelsTest(unittest.TestCase):
    """The levels: a has 1 2 3, b has 3 4, c has 4 5 6, and none has 9."""

    def setUp(self):
        contents = [LevelContent(level, {"image": names.split(), "sound": ["bang"]})
                    for level, names in (("a", "p1 p2 p3"), ("b", "p3 p4"), ("c", "p4 P5 p6"))]
        self.levels = NamesInLevels(contents, ["image", "xmodel"])
        self.asked = []

    def collect(self, wanted, wrong=()):
        def write(level, names):
            self.asked.append((level, sorted(names)))
            return {name for name in names if (level, name) in wrong}
        self.levels.collect("image", wanted, write)
        return self.asked

    def test_as_few_levels_as_possible_are_opened(self):
        self.assertEqual(self.collect(["p1", "p3", "p4", "p5", "p9"]), [("a", ["p1", "p3"]), ("c", ["P5", "p4"])])

    def test_what_goes_wrong_is_asked_of_one_more_level(self):
        self.assertEqual(self.collect(["p1", "p3"], wrong=[("a", "p1"), ("a", "p3"), ("b", "p3")]),
                         [("a", ["p1", "p3"]), ("b", ["p3"])])

    def test_nothing_wanted_opens_nothing(self):
        self.assertEqual(self.collect([]), [])
        self.assertEqual(self.levels.all_of("xmodel"), set())
        self.assertEqual(len(self.levels.all_of("image")), 6)


class LevelContentTest(unittest.TestCase):
    def test_lines_that_are_no_names_are_left_out(self):
        content = LevelContent.from_lines("a", ["Content:", "", "image, a b", "Image,c", "image,", "image,,d"])
        self.assertEqual(content.names, {"image": ["a b", "c"]})


if __name__ == "__main__":
    unittest.main()
