"""Tests for packed discs and map packs (c3w/my_games/packed_file.py and what uses it). The archives are made here with
this computer's 7-Zip, from made-up files; no game data."""
import subprocess
import sys
import threading
import unittest
import zipfile
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from test_my_games import COD3, Case, MadeUp  # noqa: E402

from c3w import common  # noqa: E402
from c3w.my_games import unpacked_files  # noqa: E402
from c3w.my_games.file_recogniser import FileRecogniser  # noqa: E402
from c3w.my_games.finder import Finder  # noqa: E402
from c3w.my_games.findings import FoundDisc, FoundPack, NotUsable  # noqa: E402
from c3w.my_games.known_archives import KnownArchives  # noqa: E402
from c3w.my_games.packed_file import PackedFile, SevenZipSource  # noqa: E402
from c3w.my_games.shelf import Shelf  # noqa: E402
from c3w.my_games.unpacked_files import UnpackedFiles, UnpackingFolder  # noqa: E402
from c3w.my_games.wording import GOOD, WARN, GameWords  # noqa: E402
from c3w.seven_zip import SevenZip  # noqa: E402

INSTALLED = SevenZip.installed()


@unittest.skipUnless(INSTALLED, "needs 7-Zip to make the archives")
class PackedCase(Case):
    def setUp(self):
        super().setUp()
        self.known = KnownArchives(self.catalog)
        self.work = self.root / "work"
        self.log, self.cancel = common.Log(), threading.Event()
        self.image = MadeUp.image({"default.xex": self.COD3_PROGRAMS["germany"], "zone.bin": b"z" * 5000})

    def recogniser(self) -> FileRecogniser:
        program = INSTALLED.program
        return FileRecogniser(self.catalog, SevenZipSource(lambda: program, lambda: None), self.known)

    def pack(self, name: str, files: dict, *switches: str) -> Path:
        source = self.root / "to pack" / name
        for inner, data in files.items():
            (source / inner).parent.mkdir(parents=True, exist_ok=True)
            (source / inner).write_bytes(data)
        path = self.root / "archives" / name
        path.parent.mkdir(exist_ok=True)
        subprocess.run([str(INSTALLED.program), "a", "-y", *switches, str(path), "."], cwd=source, check=True,
                       stdout=subprocess.DEVNULL)
        return path

    def unpacked(self) -> UnpackedFiles:
        return UnpackedFiles(self.recogniser().archives)


class RecognisingTests(PackedCase):
    def test_an_image_in_every_kind_of_archive(self):
        for name in ("a.7z", "b.zip"):
            found = self.look_at_one(self.pack(name, {"whatever.iso": self.image}))
            self.assertIsInstance(found, FoundDisc)
            self.assertEqual((found.game, found.release, found.unpacks_to), (COD3, "German", len(self.image)))

    def test_a_copied_disc_below_a_folder(self):
        program = self.COD3_PROGRAMS["usa_europe"]
        found = self.look_at_one(self.pack("c.7z", {"My disc/Default.XEX": program, "My disc/mp/a.cod": b"1234",
                                                    "read me.txt": b"not the disc's"}))
        self.assertEqual((found.release, found.unpacks_to), ("USA/Europe", len(program) + 4))

    def test_a_map_pack(self):
        pack = COD3.packs[0]
        data = MadeUp.package(COD3.title_id, content_id=pack.content_id)
        found = self.look_at_one(self.pack("d.7z", {"content/" + pack.content_id: data, "info.nfo": b"x"}))
        self.assertIsInstance(found, FoundPack)
        self.assertEqual((found.name, found.known, found.unpacks_to), (pack.name, True, len(data)))

    def test_what_has_no_use(self):
        several = self.look_at_one(self.pack("e.7z", {"1.iso": self.image, "2.iso": self.image}))
        nothing = self.look_at_one(self.pack("f.7z", {"notes.txt": b"hello"}))
        nested = self.look_at_one(self.pack("g.7z", {"inner.rar": b"Rar!"}))
        not_a_disc = self.look_at_one(self.pack("h.7z", {"film.iso": b"\0" * 100000}))
        locked = self.look_at_one(self.pack("i.7z", {"disc.iso": self.image}, "-psecret"))
        damaged = self.look_at_one(self.write("j.7z", b"7z\xbc\xaf\x27\x1c" + b"\xff" * 100))
        for finding, said in ((several, "several discs"), (nothing, "no disc"), (nested, "Another packed file"),
                              (not_a_disc, "not an Xbox"), (locked, "Unpack it"), (damaged, "can't be opened")):
            self.assertIsInstance(finding, NotUsable)
            self.assertIn(said, finding.why)

    def test_without_seven_zip_the_player_is_told(self):
        path = self.pack("k.7z", {"disc.iso": self.image})
        asked = []
        source = SevenZipSource(lambda: None, lambda: asked.append(1))
        recogniser = FileRecogniser(self.catalog, source, self.known)
        found = list(Finder(recogniser).look([path]))
        self.assertIn("7-Zip", found[0].why)
        self.assertEqual(asked, [])                  # never a question when nobody pressed a button
        list(Finder(recogniser, may_ask=True).look([path]))
        self.assertEqual(asked, [1])
        self.assertIsInstance(self.look_at_one(path), FoundDisc)     # and it isn't remembered as unusable

    def test_an_archive_is_gone_through_once(self):
        path = self.pack("l.7z", {"disc.iso": self.image})
        first = self.look_at_one(path)
        self.known = KnownArchives(self.catalog, self.known.to_save())
        with mock.patch.object(PackedFile, "read_program", side_effect=AssertionError("looked again")):
            self.assertEqual(self.look_at_one(path), first)

    def test_changed_settings_only_mean_another_look(self):
        path = self.pack("m.7z", {"disc.iso": self.image})
        first = self.look_at_one(path)
        saved = self.known.to_save()
        key = next(iter(saved))
        for note in ({"kind": "Path"}, {}, {**saved[key][0], "game": "none"}, {**saved[key][0], "rank": "x"}, 5):
            self.known = KnownArchives(self.catalog, {key: [note]})
            self.assertEqual(self.look_at_one(path), first)

    def test_it_can_be_stopped(self):
        path = self.pack("n.7z", {"disc.iso": self.image})
        with self.assertRaises(common.Cancelled):
            self.recogniser().archives.recognise(path, lambda: True, False)

    def test_later_parts_are_left_to_the_first(self):
        self.assertTrue(PackedFile.is_later_part(Path("disc.part02.rar")))
        self.assertTrue(PackedFile.is_later_part(Path("disc.part10.rar")))
        self.assertFalse(PackedFile.is_later_part(Path("disc.part01.rar")))
        self.assertFalse(PackedFile.is_later_part(Path("disc.rar")))


class UnpackingTests(PackedCase):
    def test_a_disc_is_there_for_the_job_and_gone_after_it(self):
        path = self.pack("a.7z", {"in/disc.iso": self.image})
        with self.unpacked().disc(path, self.work, self.log, self.cancel) as disc:
            self.assertEqual(disc.read_bytes(), self.image)
            self.assertFalse(common.is_within(disc, self.work))      # a build empties that folder
            folder = UnpackingFolder(self.work).path
            self.assertTrue(common.is_within(disc, folder))
        self.assertFalse(folder.exists())
        self.assertTrue(path.exists())

    def test_a_copied_disc_keeps_its_folders(self):
        path = self.pack("b.7z", {"My disc/default.xex": b"XEX2", "My disc/mp/a.cod": b"1234", "read me.txt": b"no"})
        with self.unpacked().disc(path, self.work, self.log, self.cancel) as disc:
            files = {file.relative_to(disc).as_posix() for file in disc.rglob("*") if file.is_file()}
        self.assertEqual(files - {UnpackingFolder.MARK}, {"default.xex", "mp/a.cod"})

    def test_a_disc_that_isnt_packed_is_read_where_it_is(self):
        path = self.write("disc.iso", self.image)
        with self.unpacked().disc(path, self.work, self.log, self.cancel) as disc:
            self.assertEqual(disc, path)
        self.assertFalse(UnpackingFolder(self.work).path.exists())

    def test_the_copy_goes_when_the_job_fails(self):
        path = self.pack("c.7z", {"disc.iso": self.image})
        with self.assertRaises(ZeroDivisionError):
            with self.unpacked().disc(path, self.work, self.log, self.cancel):
                raise ZeroDivisionError
        self.assertFalse(UnpackingFolder(self.work).path.exists())

    def test_too_little_room_is_said_before_anything_is_written(self):
        path = self.pack("d.7z", {"disc.iso": self.image})
        with mock.patch.object(unpacked_files, "free_space", return_value=1000), \
                mock.patch.object(PackedFile, "unpack", side_effect=AssertionError("unpacked")), \
                self.assertRaisesRegex(common.SetupError, "Make room"):
            with self.unpacked().disc(path, self.work, self.log, self.cancel):
                pass
        self.assertFalse(UnpackingFolder(self.work).path.exists())

    def test_canceling(self):
        path = self.pack("e.7z", {"disc.iso": self.image})
        self.cancel.set()
        with self.assertRaises(common.Cancelled):
            with self.unpacked().disc(path, self.work, self.log, self.cancel):
                pass
        self.assertFalse(UnpackingFolder(self.work).path.exists())

    def test_a_folder_of_the_players_own_is_never_emptied(self):
        path = self.pack("f.7z", {"disc.iso": self.image})
        mine = self.write("work-unpacked/holiday.jpg", b"mine")
        with self.assertRaisesRegex(common.SetupError, "other files"):
            with self.unpacked().disc(path, self.work, self.log, self.cancel):
                pass
        UnpackingFolder(self.work).clear_after_a_crash()
        self.assertEqual(mine.read_bytes(), b"mine")

    @unittest.skipIf(sys.platform == "win32", "links need rights there")
    def test_a_link_to_another_place_is_refused(self):
        elsewhere = self.write("elsewhere/" + UnpackingFolder.MARK, b"").parent
        self.write("elsewhere/kept.txt", b"kept")
        (self.root / "work-unpacked").symlink_to(elsewhere)
        with self.assertRaisesRegex(common.SetupError, "link"):
            UnpackingFolder(self.work).take()
        UnpackingFolder(self.work).clear_after_a_crash()
        self.assertTrue((elsewhere / "kept.txt").exists())

    def test_what_a_crash_left_is_cleared_but_not_what_another_window_uses(self):
        left = UnpackingFolder(self.work)
        left.take()
        (left.path / "disc.iso").write_bytes(b"old")
        UnpackingFolder(self.work).clear_after_a_crash()
        self.assertTrue((left.path / "disc.iso").exists())           # still held
        left._lock.let_go()                                          # as when the program ends
        UnpackingFolder(self.work).clear_after_a_crash()
        self.assertFalse(left.path.exists())

    def test_an_archive_in_the_work_folder_is_refused(self):
        inside = self.write("work/disc.7z", self.pack("g.7z", {"disc.iso": self.image}).read_bytes())
        with self.assertRaisesRegex(common.SetupError, "emptied after a build"):
            with self.unpacked().disc(inside, self.work, self.log, self.cancel):
                pass
        self.assertTrue(inside.exists())

    def test_a_name_that_leads_outside_is_refused(self):
        path = self.root / "h.zip"
        with zipfile.ZipFile(path, "w") as archive:
            archive.writestr("../../outside.iso", self.image)
        with self.assertRaises(common.SetupError):
            with self.unpacked().disc(path, self.work, self.log, self.cancel):
                pass
        self.assertFalse((self.root.parent / "outside.iso").exists())
        self.assertFalse((self.root / "outside.iso").exists())

    def test_a_damaged_archive_never_gives_a_disc(self):
        path = self.root / "i.zip"
        with zipfile.ZipFile(path, "w") as archive:
            archive.writestr("disc.iso", self.image)
        data = bytearray(path.read_bytes())
        data[len(self.image) // 2] ^= 0xFF
        path.write_bytes(data)
        with self.assertRaisesRegex(common.SetupError, "damaged"):
            with self.unpacked().disc(path, self.work, self.log, self.cancel):
                pass

    def test_map_packs(self):
        data = {pack.name: MadeUp.package(COD3.title_id, content_id=pack.content_id) for pack in COD3.packs}
        loose = self.write("loose", data["Champs"])
        both = self.pack("j.7z", {"valor": data["Valor"], "bravo": data["Bravo"], "readme": b"x"})
        found = [pack for pack in self.look(loose, both) if isinstance(pack, FoundPack)]
        with self.unpacked().packs(found, self.work, self.log, self.cancel) as ready:
            self.assertEqual({pack.name: pack.path.read_bytes() for pack in ready}, data)
        self.assertFalse(UnpackingFolder(self.work).path.exists())


class SayingTests(PackedCase):
    def test_the_room_it_needs(self):
        found = self.look_at_one(self.pack("a.7z", {"disc.iso": self.image}))
        words = GameWords(COD3, Shelf([found]))
        enough, too_little = words.disc(found, 1 << 40), words.disc(found, 1000)
        self.assertEqual((enough.tone, too_little.tone), (GOOD, WARN))
        self.assertIn(common.human(len(self.image)), enough.text)
        self.assertIn("only 1000", too_little.text)


if __name__ == "__main__":
    unittest.main()
