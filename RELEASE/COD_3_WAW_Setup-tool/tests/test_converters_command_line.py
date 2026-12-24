"""The converters' command line, on made-up files in a folder of its own."""
import contextlib
import io
import tempfile
import unittest
from pathlib import Path

from c3w.converters.command_line import CommandLine

from arms_test_models import TestArms
from converter_test_files import TestPixels, TestPng
from model_test_files import TestSemodel


class CommandLineTest(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.files, self.game = Path(folder.name) / "files", Path(folder.name) / "game"
        self.files.mkdir()
        (self.files / "hands.semodel").write_bytes(TestSemodel.file(TestArms().model()))
        (self.files / "hands_c.png").write_bytes(TestPng.of_pixels(16, 16, TestPixels.rgba(16, 16)))

    def run_line(self, *arguments):
        """(exit code, what it said, what it complained about)"""
        said, complained = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(said), contextlib.redirect_stderr(complained):
            code = CommandLine().run([str(argument) for argument in arguments])
        return code, said.getvalue(), complained.getvalue()

    def test_camos_are_imported_listed_and_removed(self):
        self.assertEqual(self.run_line("camos", "list", self.game)[1], "no camos yet\n")
        code, said, _ = self.run_line("camos", "import", self.files / "hands_c.png", self.game)
        self.assertEqual(code, 0, said)
        camo_id, shown = self.run_line("camos", "list", self.game)[1].rstrip().split("  ", 1)
        self.assertRegex(camo_id, "^camo_[0-9a-f]{12}$")
        self.assertEqual(shown, "files / hands  (16 x 16)")
        self.assertEqual(self.run_line("camos", "remove", self.game, camo_id)[0], 0)
        self.assertEqual(self.run_line("camos", "list", self.game)[1], "no camos yet\n")

    def test_gloves_are_imported_listed_and_removed(self):
        code, said, _ = self.run_line("gloves", "import", self.files, self.game)
        self.assertEqual(code, 0, said)
        arms_id, shown = self.run_line("gloves", "list", self.game)[1].rstrip().split("  ", 1)
        self.assertRegex(arms_id, "^hands_[0-9a-f]{8}$")
        self.assertRegex(shown, r"^hands  \([0-9]+ triangles, 1 picture\)$")
        self.assertEqual(self.run_line("gloves", "remove", self.game, arms_id)[0], 0)
        self.assertEqual(self.run_line("gloves", "list", self.game)[1], "no gloves yet\n")

    def test_all_at_once_and_again(self):
        (self.files / "wall.png").write_bytes(TestPng.of_pixels(8, 8))
        code, said, _ = self.run_line("all", "import", self.files, self.files / "wall.png", self.game)
        self.assertEqual(code, 0, said)
        self.assertEqual(said.splitlines()[-2:], [f"{self.files}: 1 pair of gloves", f"{self.files / 'wall.png'}: 1 camo"])
        code, said, _ = self.run_line("all", "import", self.game)              # the list is kept
        self.assertEqual((code, said.count("nothing new since last time")), (0, 2))

    def test_models_are_listed(self):
        code, said, _ = self.run_line("models", "list", self.files)
        self.assertEqual(code, 0)
        self.assertRegex(said, r"^hands\.semodel: \d+ bones, 1 surfaces, \d+ corners, \d+ triangles, 1 materials\n$")

    def test_a_folder_that_is_not_there_is_named(self):
        for kind in ("camos", "gloves"):
            code, _, complained = self.run_line(kind, "import", self.files / "nowhere", self.game)
            self.assertEqual(code, 2)
            self.assertIn("nowhere does not exist", complained)


if __name__ == "__main__":
    unittest.main()
