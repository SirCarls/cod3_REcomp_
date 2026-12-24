"""What an Xbox 360's discs, packages and folders say about themselves, and a game's update beside its disc."""
from __future__ import annotations

import struct
import tempfile
import unittest
import zipfile
from pathlib import Path
from typing import Tuple, Dict, List

from c3w.converters.camos.camo_converter import CamoConverter
from c3w.converters.camos.camo_library import CamoLibrary
from c3w.converters.sources.archive_opener import ArchiveOpener
from c3w.converters.sources.console_games import ConsoleGames
from c3w.converters.sources.disc_images.xbox_360_title import Xbox360Program
from c3w.converters.sources.game_folders import GameFolders
from c3w.converters.sources.source_finder import SourceFinder
from c3w.converters.sources.title_updates import TitleUpdates
from disc_image_test_files import MadeUpXboxDisc, MadeUpXboxPackage, made_up_title, made_up_xex
from edge_case_files import Damage

WAW, BLACK_OPS = 0x4156081C, 0x41560855


class Xbox360ProgramTest(unittest.TestCase):
    @staticmethod
    def title(program: bytes):
        return Xbox360Program.title(lambda count: program[:count])

    def test_it_says_its_game_edition_disc_and_region(self) -> None:
        title = self.title(made_up_xex(made_up_title(BLACK_OPS, 0x1234ABCD, 5, 2, 3), regions=0x00FF0000))
        self.assertEqual((title.game, title.edition, title.version), ("41560855", "1234abcd", 5))
        self.assertEqual(str(title), "Europe, disc 2 of 3, edition 1234abcd")

    def test_regions(self) -> None:
        for regions, name in ((0xFFFFFFFF, "every region"), (0xFF, "North America"), (0x0000FE00, "Asia"),
                              (0x00FE0000, "Europe"), (0x00FF00FF, "North America and Europe"), (0, "")):
            with self.subTest(regions=hex(regions)):
                self.assertEqual(self.title(made_up_xex(made_up_title(WAW), regions)).region, name)

    def test_damaged_programs_are_told_apart(self) -> None:
        whole = made_up_xex(made_up_title(WAW))
        without_title = whole.replace(struct.pack(">I", 0x00040006), struct.pack(">I", 0x00040007))
        for name, program in (("empty", b""), ("short", whole[:20]), ("cut in the list", whole[:0x20]),
                              ("cut before the title", whole[:0x300]), ("another program", b"MZ" + bytes(4000)),
                              ("without a title", without_title), ("a title nowhere", made_up_xex(b"", facts=0))):
            with self.subTest(name):
                with self.assertRaises(ValueError):
                    self.title(program)


    def test_random_damage_is_only_ever_refused(self) -> None:
        read = refused = 0
        for program in Damage(7).of(made_up_xex(made_up_title(WAW)), 2000):
            try:
                self.title(program)
                read += 1
            except ValueError:
                refused += 1
        self.assertGreater(min(read, refused), 100)


class ConsoleSourcesTest(unittest.TestCase):
    def setUp(self) -> None:
        holder = tempfile.TemporaryDirectory()
        self.addCleanup(holder.cleanup)
        self.folder = Path(holder.name)

    def disc(self, name: str, title: bytes, files: Dict[str, bytes], **about) -> None:
        (self.folder / name).write_bytes(MadeUpXboxDisc({"default.xex": made_up_xex(title, **about), **files}).data)

    def update(self, name: str, title: bytes, files: Dict[str, bytes]) -> None:
        (self.folder / name).write_bytes(
            MadeUpXboxPackage(files, kind=MadeUpXboxPackage.UPDATE, title=title, magic=b"PIRS").data)

    def found(self) -> Dict[str, bytes]:
        with ArchiveOpener(lambda: None) as archives:
            finder = SourceFinder(self.folder, lambda path: path.endswith(".ff"), archives=archives)
            found = {file.path: file.read() for file in finder.files()}
            self.games = ConsoleGames(archives.console_titles)
        self.assertEqual(finder.refused, [])
        return found

    def lines(self) -> List[str]:
        self.found()
        return list(self.games.lines())

    def test_the_log_says_what_each_one_is(self) -> None:
        self.disc("one.iso", made_up_title(WAW, 0xA), {"a.ff": b"1"}, regions=0xFF)
        self.disc("other.iso", made_up_title(0x4D530001, 0xB, disc=2, discs=2), {"a.ff": b"1"})
        self.update("update", made_up_title(WAW, 0xA), {"a.ff": b"1"})
        self.assertEqual(self.lines(), [
            "update is Call of Duty: World at War (Xbox 360), an update, edition 0000000a",
            "one.iso is Call of Duty: World at War (Xbox 360), North America, edition 0000000a",
            "other.iso is a game that isn't in this tool's list (number 4d530001), every region, disc 2 of 2, "
            "edition 0000000b"])
        self.assertEqual(len(self.games.advice("gloves")), 1)

    def test_the_consoles_own_update_on_a_disc_is_no_game(self) -> None:
        own = MadeUpXboxPackage({"a.bin": b"1"}, kind=MadeUpXboxPackage.UPDATE, title=made_up_title(0xFFFE07D1)).data
        self.disc("one.iso", made_up_title(WAW, 0xA), {"a.ff": b"1", "$SystemUpdate/su20076000_00000000": own})
        self.assertEqual(self.lines(), [
            "one.iso is Call of Duty: World at War (Xbox 360), every region, edition 0000000a"])

    def test_a_disc_without_a_readable_program_is_read_all_the_same(self) -> None:
        for name, program in (("old.iso", b"XBEH"), ("damaged.iso", b"XEX2")):
            (self.folder / name).write_bytes(MadeUpXboxDisc({"default.xex": program, "a.ff": b"1"}).data)
        self.assertEqual(self.found(), {"old.iso/a.ff": b"1", "damaged.iso/a.ff": b"1"})
        self.assertEqual(list(self.games.lines()), [])

    def test_the_updates_files_win_whatever_their_order_and_folder(self) -> None:
        files = {"common.ff": b"disc", "maps/patch.ff": b"disc", "level.ff": b"disc"}
        self.disc("a disc.iso", made_up_title(WAW, 0xA), files)
        self.update("z update 2", made_up_title(WAW, 0xA, version=2), {"tu00000000/common.ff": b"second"})
        self.update("z update 1", made_up_title(WAW, 0xA, version=1), {"common.ff": b"first",
                                                                         "maps/patch.ff": b"first", "new.ff": b"first"})
        self.assertEqual(self.found(), {"z update 2/tu00000000/common.ff": b"second",
                                        "z update 1/maps/patch.ff": b"first", "z update 1/new.ff": b"first",
                                        "a disc.iso/level.ff": b"disc"})

    def found_in(self, *names: str, noted: Tuple[str, ...] = ()) -> List[bytes]:
        """The places as the player added them, read as one import does; noted: updates of an earlier import."""
        with ArchiveOpener(lambda: None) as archives:
            for name in noted:
                for _file in SourceFinder(self.folder / name, lambda _path: True, archives=archives).files():
                    pass
            places = TitleUpdates.in_line(self.folder / name for name in names)
            return sorted(file.read() for place in places
                          for file in SourceFinder(place, lambda path: path.endswith(".ff"), archives=archives).files())

    def test_an_update_and_its_disc_as_places_of_their_own(self) -> None:
        self.disc("disc.iso", made_up_title(WAW, 0xA), {"common.ff": b"disc", "level.ff": b"level"})
        self.update("first", made_up_title(WAW, 0xA, version=1), {"common.ff": b"first"})
        self.update("second", made_up_title(WAW, 0xA, version=2), {"common.ff": b"second"})
        self.assertEqual(self.found_in("disc.iso", "first", "second"), [b"level", b"second"])
        self.assertTrue(TitleUpdates.is_in(self.folder / "first"))
        self.assertFalse(TitleUpdates.is_in(self.folder / "disc.iso"))
        self.assertFalse(TitleUpdates.is_in(self.folder / "not there"))

    def test_an_update_of_an_earlier_import_still_counts(self) -> None:
        self.disc("disc.iso", made_up_title(WAW, 0xA), {"common.ff": b"disc", "level.ff": b"level"})
        self.update("first", made_up_title(WAW, 0xA, version=1), {"common.ff": b"first"})
        self.update("second", made_up_title(WAW, 0xA, version=2), {"common.ff": b"second"})
        self.assertEqual(self.found_in("disc.iso", noted=("first",)), [b"level"])
        self.assertEqual(self.found_in("second", noted=("first",)), [b"second"])          # a newer one is read
        self.assertEqual(self.found_in("first", noted=("second",)), [])                   # an older one isn't

    def test_an_update_of_another_edition_or_game_takes_nothing_away(self) -> None:
        self.disc("disc.iso", made_up_title(WAW, 0xA), {"common.ff": b"disc"})
        self.update("update 1", made_up_title(WAW, 0xB), {"common.ff": b"other edition"})
        self.update("update 2", made_up_title(BLACK_OPS, 0xA), {"common.ff": b"other game"})
        self.assertEqual(sorted(self.found().values()), [b"disc", b"other edition", b"other game"])

    def test_an_update_alone_is_read(self) -> None:
        self.update("update", made_up_title(WAW), {"common.ff": b"update"})
        self.assertEqual(self.found(), {"update/common.ff": b"update"})

    def test_two_discs_of_one_game_are_both_read(self) -> None:
        for disc in (1, 2):
            self.disc(f"disc {disc}.iso", made_up_title(WAW, 0xA0 + disc, disc=disc, discs=2),
                      {"common.ff": bytes([disc])})
        self.assertEqual(self.found(), {"disc 1.iso/common.ff": b"\1", "disc 2.iso/common.ff": b"\2"})

    def test_update_and_disc_in_one_download(self) -> None:
        inside = {"a.iso": MadeUpXboxDisc({"default.xex": made_up_xex(made_up_title(WAW)), "a.ff": b"disc"}).data,
                  "z/0123456789ABCDEF0123": MadeUpXboxPackage({"a.ff": b"update"}, title=made_up_title(WAW),
                                                              kind=MadeUpXboxPackage.UPDATE).data}
        with zipfile.ZipFile(self.folder / "both.zip", "w") as archive:
            for name, data in inside.items():
                archive.writestr(name, data)
        self.assertEqual(self.found(), {"both.zip/z/0123456789ABCDEF0123/a.ff": b"update"})

    def test_an_unpacked_disc_is_known_by_its_program(self) -> None:
        (self.folder / "game").mkdir()
        (self.folder / "game" / "Default.xex").write_bytes(made_up_xex(made_up_title(BLACK_OPS)))
        (self.folder / "broken").mkdir()
        (self.folder / "broken" / "default.xex").write_bytes(b"XEX2")
        self.assertEqual([game.title for _folder, game in GameFolders([self.folder]).found],
                         ["Call of Duty: Black Ops (Xbox 360)"])

    def test_the_player_is_told_what_to_do_about_a_console_game(self) -> None:
        self.disc("disc.iso", made_up_title(BLACK_OPS), {"a.ff": b"locked"})
        report = CamoConverter(CamoLibrary.in_game_folder(self.folder / "output")).convert([self.folder / "disc.iso"])
        self.assertTrue(any("Black Ops (Xbox 360)" in line and "for the PC" in line for line in report.advice))
        self.assertTrue(any(line.startswith("camos: disc.iso is Call of Duty: Black Ops") for line in report.lines))


if __name__ == "__main__":
    unittest.main()
