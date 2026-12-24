"""[portable-1221] 2026-12-22 A build asks its own program files whether the game runs from their folder.

It used to look for any program named cod3.exe, so a build stopped while another copy of the game ran from another
folder (the Windows build's proof, 2026-12-22: a test of another copy ran on the same PC)."""
import builtins
import os
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from c3w import common  # noqa: E402


class ProgramsInUseTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.bin = Path(self.tmp.name) / "bin"
        self.bin.mkdir()
        for name in ("cod3.exe", "rexruntime.dll", "gamecontrollerdb.txt"):
            (self.bin / name).write_bytes(b"MZ")

    def on_windows(self, *running):
        """Windows, where opening one of `running` for writing fails."""
        real_open = builtins.open

        def windows_open(path, mode="r", *args, **kwargs):
            if Path(path).name in running and "+" in mode:
                raise PermissionError(13, "Permission denied", str(path))
            return real_open(path, mode, *args, **kwargs)
        for patch in (mock.patch.object(common, "IS_WINDOWS", True), mock.patch.object(builtins, "open", windows_open)):
            patch.start()
            self.addCleanup(patch.stop)

    def test_a_running_game_stops_its_own_build(self):
        self.on_windows("cod3.exe", "rexruntime.dll")
        self.assertEqual(common.programs_in_use(self.bin), ["cod3.exe", "rexruntime.dll"])
        with self.assertRaises(common.SetupError) as stop:
            common.refuse_running("Call of Duty 3", self.bin)
        self.assertIn("Call of Duty 3 is running (cod3.exe in ", str(stop.exception))
        self.assertIn("Close it first", str(stop.exception))

    def test_a_game_in_another_folder_does_not(self):
        self.on_windows()                       # whatever else runs, these files can be replaced
        common.refuse_running("Call of Duty 3", self.bin)
        self.assertEqual((self.bin / "cod3.exe").read_bytes(), b"MZ")   # asked, not changed

    def test_a_first_build_has_nothing_in_the_way(self):
        self.on_windows("cod3.exe")
        common.refuse_running("Call of Duty 3", self.bin.parent / "not-there")

    def test_a_read_only_program_is_not_a_running_one(self):
        self.on_windows("cod3.exe")
        with mock.patch.object(common.os, "access", return_value=False):
            self.assertEqual(common.programs_in_use(self.bin), [])

    @unittest.skipIf(os.name == "nt", "Linux replaces a running program's file")
    def test_linux_has_nothing_to_wait_for(self):
        self.assertEqual(common.programs_in_use(self.bin), [])


if __name__ == "__main__":
    unittest.main()
