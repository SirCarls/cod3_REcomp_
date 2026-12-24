"""What the search for gloves and the one for camos share: nothing is unpacked or listed twice, and each still finds all
that it would find by itself."""
import tempfile
import unittest
from pathlib import Path
from unittest import mock

from disc_image_test_files import MadeUpXboxDisc, MadeUpXboxPackage, made_up_title, made_up_xex
from test_camos_gloves import PageTest
from test_converters_archives import RAR, MadeUpArchive, MadeUpSevenZip, zipped

from c3w.converters.camos.camo_converter import CamoConverter
from c3w.converters.camos.camo_library import CamoLibrary
from c3w.converters.errors import ImportEnded
from c3w.converters.import_lock import ImportLock
from c3w.converters.one_press import OnePress
from c3w.converters.opened_places import OpenedPlaces
from c3w.converters.pool.found_thing import FoundThing
from c3w.converters.pool.pool_look import PoolLook
from c3w.converters.sources.archive_opener import ArchiveOpener
from c3w.converters.sources.file_kinds import FileKinds
from c3w.converters.sources.source_finder import SourceFinder
from c3w.converters.sources.source_list import SourceList
from c3w.converters.sources.title_updates import TitleUpdates


class SharedArchivesTest(PageTest):
    def setUp(self) -> None:
        super().setUp()
        self.pictures("camo_gold", "camo_red")
        files = {path.name: path.read_bytes() for path in self.pack.iterdir()}
        self.seven_zip = MadeUpSevenZip(MadeUpArchive(files))
        for path in self.pack.iterdir():
            path.unlink()
        self.sources = SourceList.in_game_folder(self.output)
        self.sources.add([self.pack])

    def test_an_archive_is_opened_once_by_a_look_and_once_by_a_press(self) -> None:
        for data in (RAR, None):                              # on the disk, and in a .zip, from where it is unpacked
            for path in self.pack.iterdir():
                path.unlink()
            if data:
                (self.pack / "camos.rar").write_bytes(data)
            else:
                (self.pack / "camos.zip").write_bytes(zipped({"inside/camos.rar": RAR}))
            self.seven_zip.opened.clear()
            contents = PoolLook(self.output, lambda: self.seven_zip).run()
            self.assertEqual((2, 1), (contents.count(FoundThing.CAMO), len(self.seven_zip.opened)))
            report = OnePress(self.output, lambda: self.seven_zip).run(self.sources)
            self.assertEqual((2, 2), (report.added + sum(sum(part.doubles_from.values()) for part in report.parts),
                                      len(self.seven_zip.opened)))

    def test_the_game_is_locked_until_both_are_done_and_free_afterwards(self) -> None:
        library = CamoLibrary.in_game_folder(self.output)
        work_in = library.folder.parent
        with OpenedPlaces(lambda: self.seven_zip, None, work_in) as opened:
            for _time in range(2):
                self.assertEqual("", CamoConverter(library).convert([self.pack], opened=opened).ended_early)
            self.assertEqual(ImportLock.HELD_BY_ANOTHER, CamoConverter(library).convert([self.pack]).ended_early)
            with self.assertRaises(ImportEnded), OpenedPlaces(lambda: None, None, work_in) as another:
                another.lock_game()
        self.assertEqual("", CamoConverter(library).convert([self.pack]).ended_early)


class FolderCase(unittest.TestCase):
    def setUp(self) -> None:
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.folder = Path(folder.name)

    def put(self, name: str, data: bytes) -> None:
        path = self.folder / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)


class SecondSearchTest(FolderCase):
    """The same opener for two searches."""

    def search(self, archives: ArchiveOpener, ending: str) -> dict:
        archives.start_over()
        finder = SourceFinder(self.folder, lambda path: path.endswith(ending), archives=archives)
        return {file.path: file for file in finder.files()}

    def test_it_finds_what_the_first_was_not_looking_for(self) -> None:
        self.put("pack.zip", zipped({"a.png": b"a", "inside.zip": zipped({"b.png": b"b", "b.cast": b"model"})}))
        with ArchiveOpener(lambda: None) as archives:
            models, pictures = self.search(archives, ".cast"), self.search(archives, ".png")
            self.assertEqual(["pack.zip/inside.zip/b.cast"], list(models))
            self.assertEqual({"pack.zip/a.png": b"a", "pack.zip/inside.zip/b.png": b"b"},
                             {path: file.read() for path, file in pictures.items()})
            self.assertIs(pictures["pack.zip/a.png"], self.search(archives, ".png")["pack.zip/a.png"])

    def test_an_update_gives_its_files_to_both(self) -> None:
        title = made_up_title(0x4156081C, 0xA)
        self.put("disc.iso", MadeUpXboxDisc({"default.xex": made_up_xex(title), "a.ff": b"disc"}).data)
        self.put("update", MadeUpXboxPackage({"a.ff": b"update"}, kind=MadeUpXboxPackage.UPDATE, title=title,
                                             magic=b"PIRS").data)
        with ArchiveOpener(lambda: None) as archives:
            for _search in range(2):
                self.assertEqual([b"update"], [file.read() for file in self.search(archives, ".ff").values()])
                self.assertEqual(2, len(archives.console_titles))


class PossiblePackagesTest(FolderCase):
    def test_only_what_can_be_a_package_is_opened_to_find_an_update(self) -> None:
        for name in ("a.ff", "b.iwd", "c.wav", "d.exe", "E.BIK", "0123456789ABCDEF0123", "tu.bin", "f.iso"):
            self.put(f"game/{name}", b"x")
        opened, place_in_line = [], TitleUpdates.place_in_line
        with mock.patch.object(TitleUpdates, "place_in_line",
                                        side_effect=lambda file: opened.append(file.path) or place_in_line(file)):
            TitleUpdates.is_in(self.folder / "game")
            self.assertEqual(["0123456789ABCDEF0123", "f.iso", "tu.bin"], sorted(opened))
            opened.clear()
            self.assertEqual([self.folder], TitleUpdates.in_line([self.folder]))         # one place needs no order
            self.assertEqual([], opened)

    def test_the_endings(self) -> None:
        self.assertEqual({"": True, ".bin": True, ".iso": True, ".zip": False, ".ff": False, ".mp3": False},
                         {ending: FileKinds.may_be_a_package(ending)
                          for ending in ("", ".bin", ".iso", ".zip", ".ff", ".mp3")})


if __name__ == "__main__":
    unittest.main()
