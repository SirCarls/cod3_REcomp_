"""Telling a picked folder's game, on made-up folders with empty files."""
import tempfile
import unittest
from pathlib import Path

from c3w.converters.camos.camo_converter import CamoConverter
from c3w.converters.camos.camo_library import CamoLibrary
from c3w.converters.converter import Take
from c3w.converters.gloves.arms_library import ArmsLibrary
from c3w.converters.gloves.glove_converter import GloveConverter
from c3w.converters.safety_limits import SafetyLimits
from c3w.converters.sources.folder_source import FolderSource
from c3w.converters.sources.game_folders import GameFolders
from c3w.converters.sources.known_games import KnownGame, KnownGames

from converter_test_files import TestPixels, TestPng


class KnownGamesTest(unittest.TestCase):
    def test_every_game_has_its_own_programs_and_words_for_both_kinds(self):
        programs = [program for game in KnownGames.ALL for program in game.programs]
        self.assertEqual(len(programs), len(set(programs)))
        self.assertEqual(programs, [program.lower() for program in programs])
        numbers = [number for game in KnownGames.XBOX_360 for number in game.programs]
        self.assertEqual(len(numbers), len(set(numbers)))
        for game in KnownGames.ALL + KnownGames.XBOX_360:
            for kind in ("camos", "gloves"):
                self.assertTrue(game.advice(kind).startswith(game.title + ": "))

    def test_every_word_is_used(self):
        used = {(kind, game._getting[kind]) for game in KnownGames.ALL + KnownGames.XBOX_360
                for kind in ("camos", "gloves")}
        self.assertEqual(used, set(KnownGame.WORDS))


class GameFoldersTest(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.folder = Path(folder.name)

    def put(self, *paths: str) -> None:
        for path in paths:
            (self.folder / path).parent.mkdir(parents=True, exist_ok=True)
            (self.folder / path).touch()

    def titles(self, *picked: str):
        return [game.title for _folder, game in GameFolders([self.folder / one for one in picked]).found]

    def test_a_game_is_known_by_its_program(self):
        self.put("waw/CoDWaW.exe", "mine/readme.txt")
        self.assertEqual(self.titles("waw"), ["Call of Duty: World at War"])
        self.assertEqual(self.titles("mine", "nowhere", "mine/readme.txt"), [])

    def test_programs_of_other_editions_and_systems(self):
        """Another name behind the first letters, capitals, and a Mac's program, which is a folder."""
        self.put("a/iw3mp_v17.exe", "b/iw5mp_ship.app/Contents/Info.plist", "c/s2_mp64_ship_new.EXE",
                 "d/CoDWaW.app/Contents/Info.plist", "e/blackops_notes.txt")
        self.assertEqual(self.titles("a", "b", "c", "d", "e"),
                         ["Call of Duty 4: Modern Warfare", "Call of Duty: Modern Warfare 3", "Call of Duty: WWII",
                          "Call of Duty: World at War"])

    def test_the_add_on_in_the_first_games_folder(self):
        self.put("cod/CoDSP.exe", "cod/CoDMP.exe")
        self.assertEqual(self.titles("cod"), ["Call of Duty"])
        self.put("cod/CoDUOSP.exe")
        self.assertEqual(self.titles("cod"), ["Call of Duty: United Offensive"])

    def test_a_folder_of_games(self):
        self.put("common/Call of Duty WWII/s2_sp64_ship.exe", "common/Black Ops/BlackOps.exe", "common/other/a.exe",
                 "common/deep/down/iw3sp.exe")
        self.assertEqual(self.titles("common"), ["Call of Duty: Black Ops", "Call of Duty: WWII"])

    def test_a_link_leads_nowhere(self):
        self.put("waw/CoDWaW.exe", "pack/a.txt")
        try:
            (self.folder / "pack" / "link").symlink_to(self.folder / "waw", target_is_directory=True)
        except OSError:
            self.skipTest("this system makes no links without rights")
        self.assertEqual(self.titles("pack"), [])
        self.assertEqual(self.titles("pack/link"), [])

    def test_a_game_without_camos_is_not_searched_by_names(self):
        self.put("common/waw/CoDWaW.exe", "common/waw/main/sherman_camo_c.png", "common/bo1/BlackOps.exe",
                 "common/bo1/main/camo_gold_c.png")
        for path in self.folder.rglob("*.png"):
            path.write_bytes(TestPng.of_pixels(4, 4, TestPixels.rgba(4, 4)))
        converter = CamoConverter(CamoLibrary.in_game_folder(self.folder / "game"))
        self.assertEqual([built.name for built in converter.convert([self.folder / "common"]).stored],
                         ["common / bo1 / camo_gold"])
        self.assertEqual(converter.convert([self.folder / "common" / "waw"]).found, 0)
        self.assertEqual(converter.convert([self.folder / "common" / "waw"], Take.ALL).found, 1)

    def test_the_imports_say_what_to_do_about_a_locked_game(self):
        self.put("wwii/s2_sp64_ship.exe")
        # As large as the real ones, and only its head is looked at: whole it would be refused for its size instead.
        with open(self.folder / "wwii" / "patch.ff", "wb") as handle:
            handle.write(b"S2ff0100\x7d\x06\x00\x00")
            handle.truncate(SafetyLimits.LARGEST_SOURCE_BYTES + 1)
        gloves, camos = [], []
        GloveConverter(ArmsLibrary.in_game_folder(self.folder / "game")).convert([self.folder / "wwii"],
                                                                                 say=gloves.append)
        CamoConverter(CamoLibrary.in_game_folder(self.folder / "game")).convert([self.folder / "wwii"], Take.NAMED,
                                                                                say=camos.append)
        self.assertIn("gloves: Call of Duty: WWII: its models are packed", gloves[0])
        self.assertIn("patch.ff not read: a fast file of a game whose files this tool can't open", gloves[1])
        self.assertIn("camos: Call of Duty: WWII: its pictures are packed", camos[0])


class HeadTest(unittest.TestCase):
    def test_the_head_of_a_file(self):
        with tempfile.TemporaryDirectory() as folder:
            Path(folder, "a.bin").write_bytes(b"0123456789")
            ((_path, file),) = FolderSource(Path(folder)).files()
            self.assertEqual(file.read_head(4), b"0123")
            self.assertEqual(file.read_head(40), b"0123456789")
            self.assertEqual(file.read(), b"0123456789")


if __name__ == "__main__":
    unittest.main()
