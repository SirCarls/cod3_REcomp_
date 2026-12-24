"""The jobs behind the page "Camos & gloves" (c3w/camos_gloves.py), without its window."""
import shutil
import tempfile
import threading
import time
import unittest
import zipfile
from pathlib import Path
from unittest import mock

from arms_test_models import TestArms
from converter_test_files import TestPng
from edge_case_files import FailingDrive
from model_test_files import TestSemodel

from c3w.camos_gloves import KINDS, Camos, Collection, Gloves, Sources, TestedPacks, Unsure
from c3w.common import Cancelled, SetupError
from c3w.converters.camos.camo_library import CamoLibrary
from c3w.converters.models.material import Material
from c3w.converters.models.model_finder import ModelFinder
from c3w.converters.sources.source_list import SourceList
from c3w.converters.unsure_shelf import UnsureShelf


class QuietLog:
    """Takes what a job says, as the window's log does."""

    def __init__(self) -> None:
        self.lines, self.steps = [], []

    def info(self, line: str) -> None:
        self.lines.append(line)

    def progress(self, share) -> None:
        self.steps.append(share)


class CancelAfter(threading.Event):
    """A Cancel button that is pressed once the job has asked about it so many times."""

    def __init__(self, questions: int) -> None:
        super().__init__()
        self._left = questions

    def is_set(self) -> bool:
        self._left -= 1
        return self._left < 0


class PageTest(unittest.TestCase):
    def setUp(self) -> None:
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.output, self.pack = Path(folder.name, "output"), Path(folder.name, "My pack")
        (self.output / "data" / "cod3").mkdir(parents=True)
        self.pack.mkdir()
        self.log = QuietLog()

    def pictures(self, *names: str) -> None:
        for name in names:
            shade = sum(name.encode()) % 256                        # equal pictures would be one camo
            (self.pack / f"{name}.png").write_bytes(TestPng.of_pixels(4, 4, bytes((shade, 80, 20, 255)) * 16))

    def press(self, *places, cancel=None, **options) -> str:
        """Adds the places (or the pack) to the list and presses the big button."""
        sources = Sources(self.output)
        sources.add(places or [self.pack])
        return sources.convert(self.log, cancel or threading.Event(), **options)

    def names(self, kind) -> list:
        return [entry.name for entry in kind(self.output).entries()]

    def model(self, name: str, folder: Path = None) -> Path:
        path = (folder or self.pack) / f"{name}.semodel"
        path.parent.mkdir(exist_ok=True)
        path.write_bytes(TestSemodel.file(TestArms().model()))
        return path


class WhenItCanBeUsedTest(PageTest):
    def test_the_game_has_to_be_there(self):
        for kind in KINDS:
            with self.subTest(kind.NAME):
                self.assertIn("output folder", kind(None).why_not())
                self.assertIn("Build the game first", kind(self.pack).why_not())
                self.assertEqual(kind(self.output).why_not(), "")

    def test_without_a_game_there_is_nothing_to_show(self):
        for kind in KINDS:
            with self.subTest(kind.NAME):
                self.assertEqual(kind(None).entries(), [])
                self.assertEqual(kind(self.output).entries(), [])

    def test_the_list_is_read_again_only_when_it_changed(self):
        self.pictures("gold", "snow")
        camos = Camos(self.output)
        empty = camos.list_state()
        self.assertEqual(camos.list_state(), empty)
        self.press()
        full = camos.list_state()
        self.assertNotEqual(full, empty)
        self.assertEqual(camos.list_state(), full)
        camos.remove([camos.entries()[0].asset_id])
        self.assertNotEqual(camos.list_state(), full)
        self.assertNotEqual(Camos(None).list_state(), empty)


class SourcesTest(PageTest):
    """The list of places."""

    def test_the_list_is_kept(self):
        sources = Sources(self.output)
        self.assertEqual(sources.places(), [])
        self.assertIn("Add a folder", sources.why_no_job())
        sources.add([self.pack, self.output])
        sources.add([self.pack])
        self.assertEqual(Sources(self.output).places(), [self.pack, self.output])
        self.assertEqual(sources.why_no_job(), "")
        sources.remove([self.output])
        self.assertEqual(Sources(self.output).places(), [self.pack])
        self.assertEqual(Sources(None).places(), [])

    def test_a_list_that_cannot_be_read_is_an_empty_one(self):
        for text in ("", "null", "[]", '{"sources": 3}', '{"sources": [{"place": 1}]}'):
            self.output.joinpath(*SourceList.FILE).write_text(text)
            self.assertEqual(Sources(self.output).places(), [], text)

    def test_every_kind_of_file_can_be_picked(self):
        endings = [ending for _name, endings in Sources.FILES for ending in endings]
        for ending in (".zip", ".rar", ".7z", ".xpak", ".png", ".gif", ".iwi", ".semodel", ".cast"):
            self.assertIn(ending, endings)


class OnePressTest(PageTest):
    def test_every_picture_of_a_pack_becomes_a_camo(self):
        self.pictures("gold", "snow")
        said = self.press()
        self.assertIn("Added 2 camos.", said)
        self.assertIn("F2 > GAME > Camos", said)
        self.assertEqual(self.names(Camos), ["My pack / gold", "My pack / snow"])
        self.assertEqual((self.log.steps[-1], self.log.steps), (1.0, sorted(self.log.steps)))

    def test_many_places_of_every_kind_at_once(self):
        folder = self.pack.parent
        self.pictures("gold", "snow")
        self.model("viewhands_marine", folder / "exports")
        (folder / "exports" / "skin_c.png").write_bytes(TestPng.of_pixels(8, 8))      # a model's, so no camo
        single, broken = folder / "wall.png", folder / "broken.zip"
        single.write_bytes(TestPng.of_pixels(16, 16))
        broken.write_bytes(b"PK\x03\x04 and no more")
        said = self.press(folder / "gone", broken, self.pack, folder / "exports", single)
        self.assertIn("Added 3 camos and 1 pair of gloves.", said)
        for line in ("gone: not there now", "broken.zip: nothing found that can be used", "My pack: 2 camos",
                     "exports: 1 pair of gloves", "wall.png: 1 camo"):
            self.assertIn(line, said.splitlines())
        self.assertEqual(self.names(Gloves), ["marine"])

    def test_many_places_make_no_endless_note(self):
        places = []
        for number in range(20):
            places.append(self.pack.parent / f"pack {number}")
            places[-1].mkdir()
            (places[-1] / "a.png").write_bytes(TestPng.of_pixels(4, 4, bytes((number, 80, 20, 255)) * 16))
        said = self.press(*places)
        self.assertIn("Added 20 camos.", said)
        self.assertIn("The rest is on the Log page.", said)
        self.assertLess(len(said.splitlines()), 13)
        self.assertIn("pack 19: 1 camo", self.log.lines)

    def test_what_has_not_changed_is_skipped(self):
        self.pictures("gold", "snow")
        self.press()
        sources, camos = Sources(self.output), Camos(self.output)
        self.assertIn("Nothing new", sources.convert(self.log, threading.Event()))
        camos.remove([camos.entries()[0].asset_id])                       # taken out by the player: stays out
        self.assertIn("Nothing new", sources.convert(self.log, threading.Event()))
        self.assertEqual(self.names(Camos), ["My pack / snow"])
        self.pictures("tiger")
        self.assertIn("Added 3 camos.", sources.convert(self.log, threading.Event()))

    def test_a_place_that_is_added_again_is_done_again(self):
        self.pictures("gold")
        self.press()
        camos = Camos(self.output)
        camos.remove([camos.entries()[0].asset_id])
        self.assertIn("Added 1 camo.", self.press())

    def test_the_same_camo_from_two_places_is_there_once(self):
        self.pictures("gold", "snow")
        (self.pack / "snow.png").write_bytes(TestPng.of_pixels(8, 8))
        other = self.pack.parent / "Other pack"
        shutil.copytree(self.pack, other)
        (other / "tiger.png").write_bytes(TestPng.of_pixels(16, 16))
        said = self.press(self.pack, other)
        self.assertIn("Added 3 camos.", said)
        self.assertIn("Other pack: 1 camo, 2 the game has already", said.splitlines())

    def test_skins_find_their_arms_in_another_place_and_wait_for_them(self):
        """The pack stands first in the list, and at first without the game its skins are made for."""
        exports = self.pack.parent / "exports"
        self.skin("viewarm_rus_c", self.pack / "red", 90)
        with self.assertRaisesRegex(SetupError, "1 skin left out: the arms they are made for"):
            self.press(self.pack)
        exports.mkdir()
        (exports / "viewhands_rus.semodel").write_bytes(TestSemodel.file(TestArms().model(
            materials=[Material("rus", {Material.COLOUR: "viewarm_rus_c.png"})])))
        self.skin("viewarm_rus_c", exports, 10)
        said = self.press(exports)
        self.assertIn("Added 2 pairs of gloves.", said)
        self.assertEqual(self.names(Camos), [])

    @staticmethod
    def skin(name: str, folder: Path, shade: int) -> None:
        folder.mkdir(parents=True, exist_ok=True)
        (folder / f"{name}.png").write_bytes(TestPng.of_pixels(8, 8, bytes((shade, 80, 20, 255)) * 64))

    def test_of_a_game_or_a_mod_only_camos_are_taken(self):
        for sign in ("iw4mp.exe", "zone/mod.ff", "xmodel/gun.semodel"):
            with self.subTest(sign):
                folder = self.pack.parent / sign.replace("/", " ")
                (folder / sign).parent.mkdir(parents=True)
                (folder / sign).write_bytes(b"")
                (folder / "wall.png").write_bytes(TestPng.of_pixels(4, 4))
                with self.assertRaisesRegex(SetupError, "nothing found that can be used"):
                    self.press(folder)
                Sources(self.output).remove([folder])
                self.assertEqual(self.names(Camos), [])

    def test_pictures_and_models_picked_themselves_may_be_called_anything(self):
        self.pictures("snow_c", "snow_s", "wall")
        (self.pack / "wall.png").write_bytes(TestPng.of_pixels(8, 8))
        said = self.press(self.pack / "snow_c.png", self.pack / "snow_s.png", self.model("barrel"))
        self.assertIn("Added 1 camo and 1 pair of gloves.", said)              # two pictures of one camo; no wall
        self.assertEqual(self.names(Gloves), ["barrel"])

    def test_a_pack_that_names_its_camos_as_a_game_does(self):
        self.pictures("weapon_camo_gold_c", "wall", "tree")
        self.press()
        self.assertEqual(len(self.names(Camos)), 1)

    def test_a_pack_is_picked_as_it_was_downloaded(self):
        self.pictures("gold", "snow")
        (self.pack / "snow.png").write_bytes(TestPng.of_pixels(8, 8))
        archive = self.pack.parent / "Snow pack.zip"
        with zipfile.ZipFile(archive, "w") as packed:
            for picture in sorted(self.pack.iterdir()):
                packed.write(picture, picture.name)
        self.press(archive)
        self.assertEqual(self.names(Camos), ["Snow pack / gold", "Snow pack / snow"])

    def test_seven_zip_is_asked_for_only_when_a_pack_needs_it(self):
        asked = []
        self.pictures("gold")
        self.press(get_seven_zip=lambda: asked.append(True))
        self.assertEqual(asked, [])
        packed = self.pack.parent / "Gold pack.rar"
        packed.write_bytes(b"Rar!\x1a\x07\x01\x00")
        Sources(self.output).add([packed])
        for _time in range(2):                                             # without one the pack isn't done
            asked.clear()
            self.assertIn("Gold pack.rar: nothing found", Sources(self.output).convert(
                self.log, threading.Event(), lambda: asked.append(True)))
            self.assertTrue(asked)
        self.assertTrue(any("needs 7-Zip" in line for line in self.log.lines), self.log.lines)

    def test_a_picture_that_cannot_be_used(self):
        (self.pack / "broken.png").write_bytes(b"\x89PNG\r\n\x1a\n")
        with self.assertRaisesRegex(SetupError, r"(?s)No camos or gloves added.*Log page"):
            self.press()
        self.pictures("gold")
        self.assertIn("Why some can't be used is on the Log page.", self.press())
        self.assertTrue(any("broken" in line for line in self.log.lines), self.log.lines)

    def test_cancel_keeps_what_was_made_and_the_next_press_goes_on(self):
        for number, name in enumerate(("gold", "snow", "tiger")):
            (self.pack / f"{name}.png").write_bytes(TestPng.of_pixels(4 << number, 4))
        with self.assertRaises(Cancelled):
            self.press(cancel=CancelAfter(0))
        self.assertEqual(self.names(Camos), [])
        said = self.press(cancel=CancelAfter(2))
        self.assertIn("Not all were tried: it was stopped. What was made is kept", said)
        self.assertEqual(len(self.names(Camos)), 1)
        Sources(self.output).convert(self.log, threading.Event())
        self.assertEqual(len(self.names(Camos)), 3)

    def test_a_locked_game_says_what_to_do(self):
        (self.pack / "s2_sp64_ship.exe").touch()
        with self.assertRaisesRegex(SetupError, r"(?s)No camos or gloves added\..*WWII: its models are packed.*exporter"):
            self.press()


class UnsureTest(PageTest):
    """What may be something else is shown with a picture, and in the game only when the player adds it."""

    def setUp(self) -> None:
        super().setUp()
        self.mod = self.pack.parent / "A mod"
        self.mod.mkdir()
        with zipfile.ZipFile(self.mod / "images.iwd", "w") as packed:
            for shade, name in enumerate(("camo_gold_c", "c_rus_camo_body_c", "c_usa_hat_camo_c")):
                pixels = bytes((shade * 90, 80, 20, 255)) * 3200
                packed.writestr(f"images/{name}.png", TestPng.of_pixels(80, 40, pixels))
        self.unsure = Unsure(self.output)

    def test_they_are_told_of_and_kept_apart(self):
        said = self.press(self.mod)
        self.assertIn("Added 1 camo.", said)
        self.assertIn("2 more may be something else: look at them under \"Not sure about these\"", said)
        self.assertEqual(len(self.names(Camos)), 1)
        things = self.unsure.things()
        self.assertEqual((len(things), self.unsure.count()), (2, 2))
        for thing in things:
            self.assertIn("uniform", thing.why)
            self.assertEqual(thing.picture.read_bytes()[16:24], bytes((0, 0, 0, 64, 0, 0, 0, 32)))    # its size
        self.assertEqual(list((self.output / "data/cod3/camos").glob("*.png")), [])

    def test_add_puts_them_in_the_game_and_there_they_stay(self):
        self.press(self.mod)
        before, first = self.unsure.list_state(), self.unsure.things()[0]
        self.assertIn("Added 1.", self.unsure.add([first.asset_id]))
        self.assertNotEqual(self.unsure.list_state(), before)
        self.assertEqual((self.unsure.count(), len(self.names(Camos))), (1, 2))
        self.assertIn(first.name, self.names(Camos))
        self.assertFalse(first.picture.exists())
        self.assertIn("Added 2 camos.", self.press(self.mod))                   # made anew where it is now
        self.assertEqual((self.unsure.count(), len(self.names(Camos))), (1, 2))

    def test_not_wanted(self):
        self.press(self.mod)
        self.assertEqual(self.unsure.drop([thing.asset_id for thing in self.unsure.things()]), "Taken off the list: 2.")
        self.assertEqual((self.unsure.things(), len(self.names(Camos))), ([], 1))
        self.assertIn("Nothing new", Sources(self.output).convert(self.log, threading.Event()))
        self.assertEqual(self.unsure.count(), 0)

    def test_one_that_the_game_has_already_is_not_shown(self):
        self.pictures("gold")
        with zipfile.ZipFile(self.mod / "images.iwd", "a") as packed:
            packed.writestr("images/hat_camo_copy.png", (self.pack / "gold.png").read_bytes())
        self.press()
        self.press(self.mod)
        self.assertEqual(self.unsure.count(), 2)

    def test_only_unsure_ones_are_no_failure(self):
        """Call of Duty 1 names its pictures after what they are on."""
        self.pictures("metal@tigertank_camo", "body@snowcamo")
        (self.pack / "iw4mp.exe").write_bytes(b"")
        said = self.press()
        self.assertIn("No camos or gloves added.", said)
        self.assertIn("My pack: 2 to look at yourself", said)
        self.assertEqual(self.unsure.count(), 2)

    def test_there_is_an_end_to_the_list(self):
        with mock.patch.object(UnsureShelf, "MOST", 1):
            self.press(self.mod)
        self.assertEqual(self.unsure.count(), 1)
        self.assertTrue(any("too many such pictures" in line for line in self.log.lines))

    def test_without_a_game_and_with_a_damaged_list(self):
        self.assertEqual((Unsure(None).things(), Unsure(None).count(), Unsure(None).list_state()), ([], 0, ()))
        self.press(self.mod)
        notes = self.output / "data/cod3/unsure/camos" / UnsureShelf.NOTES
        for text in ("", "[]", "{"):
            notes.write_text(text)
            self.assertEqual([thing.why for thing in self.unsure.things()], ["", ""])

    def test_a_drive_that_fails_while_they_are_added(self):
        """At every single file: none is lost, and the next Add takes the rest."""
        failed = 0
        for number in range(20):
            shutil.rmtree(self.output / "data", ignore_errors=True)
            self.press(self.mod)
            wanted = [thing.asset_id for thing in self.unsure.things()]
            with FailingDrive(number) as drive:
                try:
                    self.unsure.add(wanted)
                except SetupError as error:
                    self.assertIn("Not all could be added: ", str(error))
            if not drive.has_failed:
                break
            failed += 1
            self.assertEqual(self.unsure.count() + len(self.names(Camos)), 3, f"write {number}")
            self.unsure.add(wanted)
            self.assertEqual((self.unsure.count(), len(self.names(Camos))), (0, 3), f"write {number}")
        self.assertGreater(failed, 3)
        self.assertLess(failed, 20)

    def test_the_search_field(self):
        self.press(self.mod)
        things = self.unsure.things()
        for words, count in (("", 2), ("  ", 2), ("BODY", 1), ("rus  camo", 1), ("80", 2), ("uniform", 2), ("body menu", 0),
                             ("[", 0)):
            self.assertEqual(len(Unsure.fitting(things, words)), count, words)

    def test_thousands_of_them(self):
        """Neither showing nor adding them may take longer for each one the more there are."""
        shelf = UnsureShelf(CamoLibrary.in_game_folder(self.output))
        self.press(self.mod)
        first = self.unsure.things()[0]
        row_file = shelf.library.folder / CamoLibrary.INDEX_NAME
        row = row_file.read_text("utf-8").splitlines()[1]
        data = shelf.library.files_of(first.asset_id)[0].read_bytes()
        with open(row_file, "a", encoding="utf-8") as rows:
            for number in range(3000):
                camo_id = f"camo_{number:012x}"
                (row_file.parent / f"{camo_id}.c3camo").write_bytes(data)
                rows.write(row.replace(first.asset_id, camo_id) + "\n")
        start = time.process_time()
        things = self.unsure.things()
        self.assertEqual(len(things), 3002)
        self.assertEqual(len(Unsure.fitting(things, "camo")), 3002)
        self.unsure.add([thing.asset_id for thing in things])
        self.assertEqual((self.unsure.count(), len(self.names(Camos))), (0, 3003))
        self.assertLess(time.process_time() - start, 10.0)           # it takes about half a second

    def test_unsure_arms(self):
        """A search says why it doubts a model; the arms with their pictures go the same way."""
        self.model("viewhands_marine")
        real_find = ModelFinder.find

        def doubting(finder, *args):
            for found in real_find(finder, *args):
                found.doubt = "Only its bones look like arms."
                yield found

        with mock.patch.object(ModelFinder, "find", doubting):
            said = self.press()
        self.assertIn("1 to look at yourself", said)
        (thing,) = self.unsure.things()
        self.assertEqual((thing.why, self.names(Gloves)), ("Only its bones look like arms.", []))
        self.unsure.add([thing.asset_id])
        self.assertEqual((self.unsure.count(), self.names(Gloves)), (0, ["marine"]))


class TestedPacksTest(unittest.TestCase):
    def test_every_pack_is_described_whole(self):
        packs = TestedPacks.all()
        self.assertTrue(packs)
        for pack in packs:
            with self.subTest(pack.name):
                self.assertTrue(all(pack))
                self.assertTrue(pack.page.startswith("https://") and pack.download.startswith("https://"))
                self.assertRegex(pack.sha256, "^[0-9a-f]{64}$")
                self.assertNotIn("/u/", pack.download)                 # that part would belong to one person's account


class CollectionTest(PageTest):
    def test_remove(self):
        for number, name in enumerate(("gold", "snow", "tiger")):
            (self.pack / f"{name}.png").write_bytes(TestPng.of_pixels(4 << number, 4))
        self.press()
        camos = Camos(self.output)
        ids = [entry.asset_id for entry in camos.entries()]
        self.assertEqual(camos.remove(ids[:1]), "Removed 1 camo.")
        self.assertEqual(self.names(Camos), ["My pack / snow", "My pack / tiger"])
        self.assertEqual(camos.remove(ids[1:]), "Removed 2 camos.")
        self.assertEqual(list((self.output / "data" / "cod3" / "camos").glob("*.c3camo")), [])
        self.assertTrue((self.pack / "gold.png").is_file())

    def test_every_kind_is_described_whole(self):
        for kind in KINDS:
            with self.subTest(kind.NAME):
                self.assertTrue(issubclass(kind, Collection))
                self.assertTrue(all((kind.NAME, kind.ONE, kind.MANY, kind.TITLE, kind.ABOUT)))


if __name__ == "__main__":
    unittest.main()
