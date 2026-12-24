"""[portable-1221] 2026-12-22 BUILD RESULT.txt (c3w/build_result.py): what it says while a build runs and after it
ended each way, where it is, and that no name or folder of the user's is in it.

    python -m unittest discover -s COD_3_WAW_Setup-tool/tests
"""
import hashlib
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from c3w import build_result, common  # noqa: E402
from c3w.build_result import FILE_NAME, BuildResult  # noqa: E402
from c3w.common import Cancelled, Log, SetupError  # noqa: E402


class BuildResultTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.game, self.work = Path(temporary.name) / "a player's game", Path(temporary.name) / "work"
        common.claim_work_dir(self.work)
        quiet = mock.patch.object(build_result.pc_check, "system_lines", lambda: ["Setup tool 1.2.3"])
        quiet.start()
        self.addCleanup(quiet.stop)
        self.result = BuildResult("Call of Duty 3", self.game, self.work, Log(sinks=[]))

    def text(self, folder: Path) -> str:
        return (folder / FILE_NAME).read_text(encoding="utf-8")

    def test_it_follows_the_build_to_a_game(self):
        shown = []
        on_step = self.result.follow(lambda *step: shown.append(step))
        with self.result.recording():
            self.assertTrue(self.text(self.work).startswith("Call of Duty 3: BUILDING\n"))   # no game folder yet
            on_step(0, 9, "Tools")
            self.assertRegex(self.text(self.work), r"Last step: +1 of 9, Tools\n")
            (self.game / "bin").mkdir(parents=True)
            (self.game / "bin" / "cod3.exe").write_bytes(b"MZ")
            on_step(8, 9, "Packing")
            self.assertFalse((self.work / FILE_NAME).exists())   # it moved to the game's folder
        self.assertEqual(shown, [(0, 9, "Tools"), (8, 9, "Packing")])
        text = self.text(self.game)
        self.assertTrue(text.startswith("Call of Duty 3: BUILT\n"))
        self.assertIn(hashlib.sha256(b"MZ").hexdigest() + "           2  bin/cod3.exe", text)
        self.assertIn("Setup tool 1.2.3", text)

    def test_it_says_what_went_wrong_without_the_users_folders(self):
        self.game.mkdir()
        with self.assertRaises(SetupError), self.result.recording():
            raise SetupError(f"Can't read {self.game / 'default.xex'}")
        text = self.text(self.game)
        self.assertTrue(text.startswith("Call of Duty 3: NOT BUILT\n"))
        self.assertIn("What went wrong:\nCan't read <OUTPUT>", text)
        self.assertNotIn(str(self.game), text)

    def test_a_stopped_build_is_no_failure(self):
        for stop in (Cancelled, KeyboardInterrupt):
            with self.assertRaises(stop), self.result.recording():
                raise stop()
            self.assertTrue(self.text(self.work).startswith("Call of Duty 3: STOPPED\n"))

    def test_nothing_is_written_into_a_folder_that_isnt_the_tools(self):
        theirs = self.work.with_name("Documents")
        theirs.mkdir()
        result = BuildResult("Call of Duty 3", self.game, theirs, Log(sinks=[]))
        with self.assertRaises(SetupError), result.recording():
            raise SetupError("The work folder already holds other files")
        self.assertEqual(list(theirs.iterdir()), [])


if __name__ == "__main__":
    unittest.main()
