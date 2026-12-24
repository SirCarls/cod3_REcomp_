"""The jobs behind the page "Camos & gloves" (c3w/camos_gloves.py), without its window."""
import tempfile
import threading
import unittest
from pathlib import Path

from arms_test_models import TestArms
from converter_test_files import TestPixels, TestPng
from model_test_files import TestSemodel

from c3w.camos_gloves import KINDS, Camos, Collection, Gloves, WayToAdd
from c3w.common import Cancelled, SetupError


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
            (self.pack / f"{name}.png").write_bytes(TestPng.of_pixels(4, 4, TestPixels.rgba(4, 4)))

    def add(self, kind, way: WayToAdd, picked=None, cancel=None) -> str:
        return kind(self.output).add([picked or self.pack], way, self.log, cancel or threading.Event())

    def names(self, kind) -> list:
        return [entry.name for entry in kind(self.output).entries()]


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
        self.add(Camos, Camos.WAYS[0])
        full = camos.list_state()
        self.assertNotEqual(full, empty)
        self.assertEqual(camos.list_state(), full)
        camos.remove([camos.entries()[0].asset_id])
        self.assertNotEqual(camos.list_state(), full)
        self.assertNotEqual(Camos(None).list_state(), empty)


class CamosTest(PageTest):
    PACK, GAME, PICTURES = Camos.WAYS

    def test_every_picture_of_a_pack_becomes_a_camo(self):
        self.pictures("gold", "snow")
        said = self.add(Camos, self.PACK)
        self.assertIn("2 of 2 camos imported (0 moving), 0 not usable.", said)
        self.assertIn("F2 > GAME > Camos", said)
        self.assertEqual(self.names(Camos), ["My pack / gold", "My pack / snow"])
        self.assertEqual(self.log.steps, [0.0, 0.5, 1.0])

    def test_of_a_game_only_camos_are_taken(self):
        self.pictures("camo_gold", "wall")
        self.add(Camos, self.GAME)
        self.assertEqual(len(self.names(Camos)), 1)

    def test_a_folder_without_camos_says_what_to_try(self):
        self.pictures("wall")
        with self.assertRaisesRegex(SetupError, "No camos found there.*Add a camo pack"):
            self.add(Camos, self.GAME)

    def test_one_picture_picked_itself(self):
        self.pictures("wall", "snow")
        self.add(Camos, self.PICTURES, self.pack / "wall.png")
        self.assertEqual(len(self.names(Camos)), 1)

    def test_a_picture_that_cannot_be_used(self):
        (self.pack / "broken.png").write_bytes(b"\x89PNG\r\n\x1a\n")
        with self.assertRaisesRegex(SetupError, "No camos added: 0 of 1 .*Log page"):
            self.add(Camos, self.PACK)
        self.pictures("gold")
        self.assertIn("Why some can't be used is on the Log page.", self.add(Camos, self.PACK))
        self.assertTrue(any("broken" in line for line in self.log.lines), self.log.lines)

    def test_cancel_keeps_what_was_made(self):
        self.pictures("gold", "snow", "tiger")
        with self.assertRaises(Cancelled):
            self.add(Camos, self.PACK, cancel=CancelAfter(0))
        self.assertEqual(self.names(Camos), [])
        said = self.add(Camos, self.PACK, cancel=CancelAfter(1))
        self.assertIn("Not all were tried: it was stopped. What was made is kept.", said)
        self.assertEqual(self.names(Camos), ["My pack / gold"])

    def test_remove(self):
        self.pictures("gold", "snow", "tiger")
        self.add(Camos, self.PACK)
        camos = Camos(self.output)
        ids = [entry.asset_id for entry in camos.entries()]
        self.assertEqual(camos.remove(ids[:1]), "Removed 1 camo.")
        self.assertEqual(self.names(Camos), ["My pack / snow", "My pack / tiger"])
        self.assertEqual(camos.remove(ids[1:]), "Removed 2 camos.")
        self.assertEqual(list((self.output / "data" / "cod3" / "camos").glob("*.c3camo")), [])
        self.assertTrue((self.pack / "gold.png").is_file())


class GlovesTest(PageTest):
    GAME, FILES = Gloves.WAYS

    def model(self, name: str) -> Path:
        path = self.pack / f"{name}.semodel"
        path.write_bytes(TestSemodel.file(TestArms().model()))
        return path

    def test_arms_are_known_by_their_names_in_a_folder(self):
        self.model("viewhands_marine")
        self.model("barrel")
        self.assertIn("1 pair of arms made from 1 model, 0 not usable.", self.add(Gloves, self.GAME))
        self.assertEqual(self.names(Gloves), ["marine"])
        gloves = Gloves(self.output)
        self.assertEqual(gloves.remove([gloves.entries()[0].asset_id]), "Removed 1 pair of gloves.")
        self.assertEqual(self.names(Gloves), [])

    def test_a_model_picked_itself_may_be_called_anything(self):
        self.add(Gloves, self.FILES, self.model("barrel"))
        self.assertEqual(self.names(Gloves), ["barrel"])

    def test_a_locked_game_says_what_to_do(self):
        (self.pack / "s2_sp64_ship.exe").touch()
        with self.assertRaisesRegex(SetupError, r"(?s)No gloves found there\..*WWII: its models are packed.*exporter"):
            self.add(Gloves, self.GAME)


class WordsTest(unittest.TestCase):
    def test_every_kind_is_described_whole(self):
        for kind in KINDS:
            with self.subTest(kind.NAME):
                self.assertTrue(issubclass(kind, Collection))
                self.assertTrue(all((kind.NAME, kind.ONE, kind.MANY, kind.TITLE, kind.ABOUT, kind.WAYS)))
                for way in kind.WAYS:
                    self.assertTrue(way.button.endswith("..."))
                    self.assertTrue(way.help.endswith(".") and way.nothing_there.endswith("."))
                    self.assertEqual(bool(way.files), bool(way.endings))


if __name__ == "__main__":
    unittest.main()
