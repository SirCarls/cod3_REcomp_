"""[online-tests] 2026-12-22 Builds and runs tests/packet_sizes_test.cpp: the sizes a received packet names
(recomp/src/game/mp/packet_sizes.h). Skipped when there is no C++ compiler.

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
FILES = (TOOL / "tests" / "packet_sizes_test.cpp",)


def compiler():
    for name in (os.environ.get("CXX"), "c++", "g++", "clang++"):
        if name and shutil.which(name):
            return shutil.which(name)
    return None


class PacketSizesTest(unittest.TestCase):
    def test_sizes(self):
        cxx = compiler()
        if not cxx:
            self.skipTest("no C++ compiler")
        with tempfile.TemporaryDirectory() as folder:
            program = Path(folder) / ("packet_sizes_test.exe" if os.name == "nt" else "packet_sizes_test")
            build = subprocess.run([cxx, "-std=c++20", "-I", str(SOURCES), *map(str, FILES), "-o", str(program)],
                                   capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, build.stdout + build.stderr)
            run = subprocess.run([str(program)], capture_output=True, text=True, timeout=60)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)


if __name__ == "__main__":
    unittest.main()
