"""[split-detail] 2026-12-22 Builds and runs tests/view_places_test.cpp: where the native renderers put each player's
view of a split screen (recomp/src/split_screen/view_places.h). Skipped when there is no C++ compiler.

    python -m unittest discover -s COD_3_WAW_Setup-tool/tests
"""
import os
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

TOOL = Path(__file__).resolve().parent.parent
SOURCES = TOOL / "recomp" / "src"
FILES = (TOOL / "tests" / "view_places_test.cpp", SOURCES / "split_screen" / "view_places.cpp")


def compiler():
    for name in (os.environ.get("CXX"), "c++", "g++", "clang++"):
        if name and shutil.which(name):
            return shutil.which(name)
    return None


class ViewPlacesTest(unittest.TestCase):
    def test_places(self):
        cxx = compiler()
        if not cxx:
            self.skipTest("no C++ compiler")
        with tempfile.TemporaryDirectory() as folder:
            program = Path(folder) / ("view_places_test.exe" if os.name == "nt" else "view_places_test")
            build = subprocess.run([cxx, "-std=c++20", "-I", str(SOURCES), *map(str, FILES), "-o", str(program)],
                                   capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, build.stdout + build.stderr)
            run = subprocess.run([str(program)], capture_output=True, text=True, timeout=60)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)


if __name__ == "__main__":
    unittest.main()
