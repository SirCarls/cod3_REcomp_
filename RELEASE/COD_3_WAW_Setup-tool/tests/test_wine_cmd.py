"""[setup-layout] 2026-12-01 Command lines for cmd.exe never lean on "&&" or "||".

A bare Wine prefix showed that Wine's cmd runs the command after "&&" even when the one before it failed or
wasn't there at all (errorlevel 9009): setup.bat "found" py -3 in a prefix with no Python.
[portable-1221] 2026-12-22 The same holds for "||" (Wine 9.0 runs what follows it after a success too), so an
unattended setup.bat gives its exit code through "if errorlevel", which Windows and Wine read alike.
"""
import re
import sys
import types
import unittest
from pathlib import Path
from unittest import mock

TOOL = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(TOOL))
from c3w import common, pipeline  # noqa: E402


class ExitCodeTests(unittest.TestCase):
    def test_the_unattended_start_gives_0_or_1(self):
        lines = (TOOL / "setup.bat").read_text().splitlines()
        start = lines[lines.index(":run_unattended") + 2]
        self.assertEqual(start, '%PY% "%~dp0cod3_waw_setup.py" %* & (if errorlevel 1 exit /b 1) & '
                                "(if not errorlevel 0 exit /b 1) & exit /b 0")

    def test_the_projects_own_starter_hands_that_number_on(self):
        text = (TOOL.parent / "setup.bat").read_text()
        # ("exit /b" without a number is always 0 in Wine: a failed build looked like one that worked)
        self.assertIn('call "%~dp0COD_3_WAW_Setup-tool\\setup.bat" %* & (if errorlevel 1 exit /b 1) & '
                      "(if not errorlevel 0 exit /b 1) & exit /b 0\n", text)

    def test_the_launcher_leans_on_neither(self):
        self.assertIsNone(re.search(r"&&|\|\|", pipeline.launcher_bat("pythonw.exe")))


class CopyTests(unittest.TestCase):
    def test_files_are_copied_without_the_function_wine_9_lacks(self):
        """Python 3.12's shutil uses _winapi.CopyFile2 when it is there; Wine 9.0 ends the program that calls it."""
        winapi = types.ModuleType("_winapi")
        winapi.CopyFile2 = None
        with mock.patch.dict(sys.modules, {"_winapi": winapi}):
            common._copy_without_copyfile2()
            self.assertFalse(hasattr(winapi, "CopyFile2"))
            common._copy_without_copyfile2()   # an older Python never had it


if __name__ == "__main__":
    unittest.main()
