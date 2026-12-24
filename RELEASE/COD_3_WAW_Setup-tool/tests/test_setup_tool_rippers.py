"""How the setup tool gets a ripper, and a job's question to the player. Nothing is downloaded or started here."""
import tempfile
import threading
import unittest
import zipfile
from pathlib import Path
from unittest import mock

from c3w import common, setup_tool_rippers
from c3w.common import Log, NotApproved, SetupError
from c3w.converters.rippers.ripper_list import RipperList
from c3w.converters.rippers.ripper_program import RipperProgram
from c3w.dependency_table import DependencyTable, ThisSystem
from c3w.question_from_job import QuestionFromJob
from c3w.setup_tool_rippers import SetupToolRippers

BLACK_OPS_2 = "Call of Duty: Black Ops II"


class SetupToolRippersTest(unittest.TestCase):
    def setUp(self):
        holder = tempfile.TemporaryDirectory()
        self.addCleanup(holder.cleanup)
        self.folder = Path(holder.name)
        self.said = []
        self.fetched = []                        # (program, system) of every download
        self.problem = None                      # what the download fails with
        log = Log(sinks=[lambda _kind, text, _fraction: self.said.append(text)])
        self.rippers = SetupToolRippers(self.folder / "tools", log, threading.Event(), lambda _question: False,
                                        self.folder / "input")
        self.rippers._download.fetch = self._fetch
        self._system_is("linux x86_64", wine="/usr/bin/wine")

    def _system_is(self, name, wine):
        for one in (mock.patch.object(ThisSystem, "name", staticmethod(lambda: name)),
                    mock.patch.object(RipperProgram, "wine", staticmethod(lambda: wine))):
            one.start()
            self.addCleanup(one.stop)

    def _fetch(self, dependency, system, folder, approval):
        self.fetched.append((dependency.name, system))
        self.approval = approval
        if self.problem:
            raise self.problem
        return self._archive(folder / dependency.file(system).name,
                             "Unlinker" if system.startswith("linux") else "Unlinker.exe")

    @staticmethod
    def _archive(path, program):
        path.parent.mkdir(parents=True, exist_ok=True)
        with zipfile.ZipFile(path, "w") as archive:
            archive.writestr(f"ripper/{program}", b"program")
        return path

    def folder_for(self, game):
        return self.rippers.folder_of(RipperList.for_game(game))

    def test_every_ripper_of_the_list_has_a_download(self):
        programs = DependencyTable.of_this_tool().programs
        for ripper in RipperList.all():
            with self.subTest(ripper=ripper.title):
                self.assertTrue(programs[ripper.download].systems)

    def test_it_is_fetched_once_and_unpacked(self):
        folder = self.folder_for(BLACK_OPS_2)
        self.assertEqual((folder / "Unlinker").read_bytes(), b"program")
        self.assertTrue(folder.is_relative_to(self.folder / "tools" / "rippers"))
        self.assertEqual(self.folder_for(BLACK_OPS_2), folder)
        self.assertEqual(self.fetched, [("openassettools", "linux x86_64")])
        self.assertEqual((self.approval.where, self.approval.source.split(",")[0]),
                         (str(self.folder / "tools" / "rippers"), "github.com"))

    def test_a_windows_program_is_fetched_where_wine_starts_it(self):
        self._system_is("linux aarch64", wine="/usr/bin/wine")        # its makers have no file for this one
        self.assertTrue((self.folder_for(BLACK_OPS_2) / "Unlinker.exe").is_file())
        self.assertEqual(self.fetched, [("openassettools", "windows x86_64")])

    def test_without_wine_nothing_is_fetched_and_the_log_says_what_to_do(self):
        self._system_is("linux aarch64", wine=None)
        self.assertIsNone(self.folder_for(BLACK_OPS_2))
        self.assertEqual(self.fetched, [])
        self.assertIn("Install Wine", self.said[0])

    def test_on_windows_no_wine_is_spoken_of(self):
        self._system_is("windows aarch64", wine=None)
        self.assertIsNone(self.folder_for(BLACK_OPS_2))
        self.assertIn("isn't made for this computer", self.said[0])

    def test_after_a_no_the_player_is_not_asked_again(self):
        self.problem = NotApproved("Not approved")
        self.assertIsNone(self.folder_for(BLACK_OPS_2))
        self.assertIsNone(self.folder_for(BLACK_OPS_2))
        self.assertEqual(len(self.fetched), 1)
        self.assertIn("nothing was downloaded", self.said[0])

    def test_a_failed_download_is_said_and_ends_nothing(self):
        self.problem = SetupError("no internet")
        self.assertIsNone(self.folder_for(BLACK_OPS_2))
        self.assertIn("OpenAssetTools: no internet", self.said[0])

    def test_a_program_that_an_antivirus_took_away_is_unpacked_again_the_next_time(self):
        with mock.patch.object(setup_tool_rippers.RipperFolders, "folder_of", return_value=None):
            self.assertIsNone(self.folder_for(BLACK_OPS_2))
        self.assertIn("allow the folder", self.said[0])
        self.assertEqual(list((self.folder / "tools" / "rippers").iterdir()), [])

    def test_a_pressed_cancel_ends_the_job(self):
        self.problem = common.Cancelled()
        with self.assertRaises(common.Cancelled):
            self.folder_for(BLACK_OPS_2)

    def test_the_players_own_version_comes_first(self):
        own = self.folder / "input" / "rippers"
        self._archive(own / "newer version.zip", "Unlinker.exe")
        (own / "damaged.zip").write_bytes(b"no archive")
        self.assertTrue((self.folder_for(BLACK_OPS_2) / "Unlinker.exe").is_file())
        self.assertEqual(self.fetched, [])
        self.assertTrue(any("damaged.zip" in line for line in self.said))
        self.assertTrue(any("your own version" in line for line in self.said))

    def test_an_own_version_that_is_unpacked_already(self):
        program = self.folder / "input" / "rippers" / "OpenAssetTools" / "Unlinker"
        program.parent.mkdir(parents=True)
        program.write_bytes(b"own")
        self.assertEqual(self.folder_for(BLACK_OPS_2), program.parent)
        self.assertEqual(self.fetched, [])


class QuestionFromJobTest(unittest.TestCase):
    def ask(self, in_window, answer=lambda _question: True, cancel=None):
        return QuestionFromJob(in_window, answer, cancel or threading.Event()).ask("Use it?")

    def test_the_answer_comes_from_the_windows_thread(self):
        asked = []

        def answer(question):
            asked.append((question, threading.current_thread()))
            return True
        self.assertTrue(self.ask(lambda show: threading.Timer(0.05, show).start(), answer))
        self.assertEqual(asked[0][0], "Use it?")
        self.assertIsNot(asked[0][1], threading.current_thread())
        self.assertFalse(self.ask(lambda show: show(), lambda _question: False))

    def test_a_stopped_job_does_not_wait(self):
        cancel = threading.Event()
        cancel.set()
        self.assertFalse(self.ask(lambda _show: None, cancel=cancel))

    def test_a_window_that_fails_counts_as_a_no(self):
        def fails(_question):
            raise RuntimeError("the window is gone")

        def in_window(show):
            with self.assertRaises(RuntimeError):
                show()
        self.assertFalse(self.ask(in_window, fails))


if __name__ == "__main__":
    unittest.main()
