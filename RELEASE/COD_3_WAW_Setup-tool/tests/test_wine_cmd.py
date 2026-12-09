"""[setup-layout] 2026-12-01 Command lines for cmd.exe never lean on "&&".

A bare Wine prefix showed that Wine's cmd runs the command after "&&" even when the one before it failed or
wasn't there at all (errorlevel 9009): setup.bat "found" py -3 in a prefix with no Python, and a failed
vcvars64.bat would have counted as a working compiler. "if not errorlevel 1" works on Windows and Wine alike.
"""
import subprocess
import sys
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from c3w import deps  # noqa: E402


class VcvarsCommandTests(unittest.TestCase):
    def run_vcvars(self, stdout: str):
        seen = []

        def fake_run(cmd, **kwargs):
            seen.append(cmd)
            return subprocess.CompletedProcess(cmd, 0, stdout.encode("utf-16-le"), b"")
        with mock.patch.object(deps.subprocess, "run", fake_run):
            found, _ = deps._run_vcvars(Path("C:/VS/vcvars64.bat"), {"ComSpec": "C:\\Windows\\cmd.exe"})
        return seen[0], found

    def test_success_is_judged_by_errorlevel(self):
        line, found = self.run_vcvars(f"{deps._VCVARS_OK}\r\nINCLUDE=C:\\inc\r\nLIB=C:\\lib\r\n"
                                      "PATH=C:\\VS\\VC\\Tools\\MSVC\\14.44\\bin\r\n")
        self.assertNotIn("&&", line)
        self.assertIn(f"& if not errorlevel 1 echo {deps._VCVARS_OK}& set", line)
        self.assertEqual((found or {}).get("INCLUDE"), "C:\\inc")

    def test_no_marker_is_a_failure(self):
        _, found = self.run_vcvars("ERROR: something failed\r\n")
        self.assertIsNone(found)


if __name__ == "__main__":
    unittest.main()
