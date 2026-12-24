"""Tests for the Windows setup path (2026-10-13, "users are reporting issues
building on Windows"). Windows is simulated: IS_WINDOWS, subprocess and the
environment are patched; nothing is installed, downloaded or run for real.

    python -m unittest discover -s COD_3_WAW_Setup-tool/tests
"""
import os
import re
import sys
import tempfile
import threading
import unittest
from pathlib import Path
from unittest import mock

TOOL = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(TOOL))

from c3w import common, cross, deps, pc_check, pipeline  # noqa: E402
from c3w.common import Log, Runner, SetupError  # noqa: E402
from c3w.dependency_table import DependencyTable  # noqa: E402


def on_windows():
    """Patches that make common, deps and pc_check take their Windows paths."""
    return [mock.patch.object(common, "IS_WINDOWS", True), mock.patch.object(common, "IS_LINUX", False),
            mock.patch.object(deps, "IS_WINDOWS", True), mock.patch.object(deps, "IS_LINUX", False)]


class Patched(unittest.TestCase):
    def patch_all(self, patches):
        for p in patches:
            p.start()
            self.addCleanup(p.stop)


class FailureHintTests(Patched):
    def test_known_windows_errors_get_a_fix(self):
        self.patch_all(on_windows())
        cases = {
            "error: unable to create file thirdparty/x/y.h: Filename too long": "C:\\Games\\COD3",
            "fatal: unable to access 'https://github.com/x': SSL certificate problem: unable to get local issuer "
            "certificate": "http.sslBackend schannel",
            "lld: error: failed to write output 'cod3.exe': Permission denied": "Close the game",
            "An Application Control policy has blocked this file.": "Smart App Control",
            "fatal: unable to access 'https://github.com/': Could not resolve host: github.com": "HTTPS_PROXY",
            "There is not enough space on the disk.": "disk is full",
        }
        for line, wanted in cases.items():
            hint = pc_check.failure_hint(["[12/900] compiling", line])
            self.assertTrue(hint.startswith("What to do: "), line)
            self.assertIn(wanted, hint, line)
        self.assertEqual(pc_check.failure_hint(["all fine"]), "")

    def test_linux_messages_unchanged(self):
        with mock.patch.object(common, "IS_WINDOWS", False):
            self.assertEqual(pc_check.failure_hint(["Filename too long"]), "")

    def test_runner_adds_the_hint(self):
        runner = Runner(Log(sinks=[]), threading.Event())
        runner.failure_hint = lambda lines: "HINT " + lines[-1] if lines else ""
        with self.assertRaises(SetupError) as ctx:
            runner.run([sys.executable, "-c", "print('Filename too long'); raise SystemExit(3)"], quiet=True)
        self.assertIn("exit code 3", str(ctx.exception))
        self.assertIn("HINT Filename too long", str(ctx.exception))

    def test_blocked_program_is_explained_on_windows(self):
        self.patch_all([mock.patch.object(common, "IS_WINDOWS", True),
                        mock.patch.object(common.subprocess, "CREATE_NEW_PROCESS_GROUP", 0x200, create=True),
                        mock.patch.object(common.subprocess, "Popen",
                                          side_effect=PermissionError(13, "Access is denied"))])
        runner = Runner(Log(sinks=[]), threading.Event())
        with self.assertRaises(SetupError) as ctx:
            runner.run(["C:\\work\\tools\\cmake.exe", "--version"])
        self.assertIn("antivirus", str(ctx.exception))


class CompilerOnWindowsTests(Patched):
    """[portable-1221] 2026-12-22 Windows builds with the llvm-mingw in tools/, whatever else the PC has."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.tools = Path(self.tmp.name) / "tools"
        self.patch_all(on_windows() + [
            mock.patch.dict(os.environ, {"PATH": "C:\\LLVM\\bin"}),
            mock.patch.object(deps, "refresh_windows_path", lambda: None),
            mock.patch.object(deps, "console_python", lambda: "/project/work/tools/python/python.exe")])

    def unpack_llvm_mingw(self) -> Path:
        compiler = deps.PORTABLE["llvm-mingw-win"]
        folder = self.tools / "llvm-mingw-win" / compiler.folder
        folder.mkdir(parents=True)
        for name in ("clang", "clang++"):
            cross.program(folder, name).write_bytes(b"MZ")
        (self.tools / "llvm-mingw-win" / ".verified").write_text(compiler.file.sha256, encoding="ascii")
        return folder

    def detect(self) -> deps.Toolchain:
        return deps.detect(self.tools, mock.Mock(capture=lambda *a, **k: (0, "clang version 23.1.0")))

    def test_the_downloaded_compiler_is_the_one(self):
        self.assertIsNone(self.detect().cc)
        folder = self.unpack_llvm_mingw()
        tc = self.detect()
        self.assertEqual(tc.cc, cross.program(folder, "clang"))
        self.assertTrue(tc.cc.name.endswith(".exe"))
        self.assertEqual(tc.clang_version, 23)
        self.assertNotIn("llvm-mingw (the C++ compiler)", tc.problems())

    def test_what_the_builds_programs_find(self):
        folder = self.unpack_llvm_mingw()
        env = self.detect().env
        parts = env["PATH"].split(os.pathsep)
        self.assertEqual(parts[0], str(Path("/project/work/tools/python")))   # for the SDK's CMake files
        self.assertEqual(parts[1], str(cross.runtime_dll_folder(folder)))       # rexglue.exe's libc++.dll
        self.assertNotIn(str(folder), parts)     # the compiler is only called by its full path
        self.assertEqual((env["GIT_CONFIG_COUNT"], env["GIT_CONFIG_KEY_0"], env["GIT_CONFIG_VALUE_0"]),
                         ("1", "core.longpaths", "true"))


class ToolchainOnWindowsTests(Patched):
    def test_a_rust_that_needs_visual_studio_is_left_alone(self):
        self.patch_all(on_windows())
        tc = deps.Toolchain(cargo=Path("cargo.exe"), rust_version=(1, 95), rust_host="x86_64-pc-windows-msvc")
        self.assertTrue(tc.needs_own_rust())
        self.assertTrue(any("links with Visual Studio" in p for p in tc.rust_problems()))
        with tempfile.TemporaryDirectory() as tmp:
            keys = [i.key for i in deps.plan(tc, Path(tmp), True, recomp=False)]
        self.assertEqual(sorted(keys), ["7zip-win", "7zr-win", "rust"])
        tc.rust_host = "x86_64-pc-windows-gnu"
        self.assertFalse(tc.needs_own_rust())

    def test_old_git_is_replaced_by_mingit(self):
        self.patch_all(on_windows() + [mock.patch.object(common, "UNDER_WINE", False),
                                       mock.patch.object(deps, "_which", lambda *a, **k: None)])
        tc = deps.Toolchain(git=Path("git.exe"), git_version=(2, 20, 1))
        self.assertFalse(tc.git_ok())
        self.assertTrue(any(p.startswith("git >= 2.31") for p in tc.problems()))
        with tempfile.TemporaryDirectory() as tmp:
            keys = [i.key for i in deps.plan(tc, Path(tmp), True)]
        self.assertIn("git-win", keys)

    def test_every_problem_has_a_fix(self):
        self.patch_all(on_windows() + [mock.patch.object(common, "UNDER_WINE", False)])
        tc = deps.Toolchain()   # nothing installed
        notes = pc_check.tool_notes(tc)
        self.assertEqual(len(notes), len(tc.problems()))
        self.assertTrue(all(n.fix and n.detail for n in notes))
        self.assertFalse(any("winget" in n.fix or "visualstudio.microsoft" in n.fix for n in notes))

    def test_rows_show_versions(self):
        tc = deps.Toolchain(git=Path("/usr/bin/git"), git_version=(2, 48, 1), ninja=Path("/usr/bin/ninja"),
                            ninja_version=(1, 12, 1), cargo=Path("/c/cargo"), rust_version=(1, 90),
                            rust_host="x86_64-pc-windows-msvc")
        rows = {name: detail for name, _, detail in tc.rows()}
        self.assertEqual(rows["Git"], "/usr/bin/git (2.48.1)")
        self.assertEqual(rows["Ninja"], "/usr/bin/ninja (1.12.1)")
        self.assertEqual(rows["Rust"], "/c/cargo (1.90, x86_64-pc-windows-msvc)")


class PathTests(Patched):
    def test_awkward_paths_on_windows(self):
        with mock.patch.object(common, "IS_WINDOWS", True):
            self.assertTrue(common.awkward_path("C:\\Users\\user\\Jos\u00e9\\COD3\\work"))
            self.assertTrue(common.awkward_path("C:\\Users\\user\\My Games\\COD3\\work"))
            self.assertTrue(common.awkward_path("C:\\" + "x" * 70))
            self.assertFalse(common.awkward_path("C:\\Games\\COD3\\work"))
        with mock.patch.object(common, "IS_WINDOWS", False):   # Linux: only spaces, as before
            self.assertFalse(common.awkward_path("/home/user/jos\u00e9/" + "x" * 80))
            self.assertTrue(common.awkward_path("/media/user/games and more/work"))

    def test_store_python(self):
        store = ("C:\\Users\\user\\AppData\\Local\\Microsoft\\WindowsApps\\"
                 "PythonSoftwareFoundation.Python.3.12_qbz5n2kfra8p0\\python.exe")
        with mock.patch.object(common, "IS_WINDOWS", True), mock.patch.object(common.sys, "executable", store):
            self.assertTrue(common.store_python())
            self.assertEqual(pc_check.python_kind(store, store), "Microsoft Store")
        with mock.patch.object(common, "IS_WINDOWS", True), \
                mock.patch.object(common.sys, "executable", "C:\\Python312\\python.exe"):
            self.assertFalse(common.store_python())

    def test_onedrive_and_long_work_folder_notes(self):
        with tempfile.TemporaryDirectory() as tmp:
            onedrive = Path(tmp) / "OneDrive"
            work = onedrive / "Documents" / "COD3 project" / "work"
            work.mkdir(parents=True)
            self.patch_all(on_windows() + [
                mock.patch.dict(os.environ, {"OneDrive": str(onedrive)}),
                mock.patch.object(pc_check, "long_paths_enabled", lambda: False),
                mock.patch.object(pc_check, "windows_proxy_set", lambda: True),
                mock.patch.object(common, "UNDER_WINE", False)])
            for var in ("HTTPS_PROXY", "https_proxy", "HTTP_PROXY", "http_proxy"):
                self.patch_all([mock.patch.dict(os.environ, {var: ""})])
            titles = [n.title for n in pc_check.system_notes(work)]
        self.assertTrue(any("work folder is inside OneDrive" in t for t in titles), titles)
        self.assertTrue(any("path has spaces" in t for t in titles), titles)
        self.assertTrue(any("long path support is off" in t for t in titles), titles)
        self.assertTrue(any("HTTPS_PROXY isn't set" in t for t in titles), titles)

    def test_controlled_folder_access_note(self):
        with tempfile.TemporaryDirectory() as tmp:
            work = Path(tmp) / "Documents" / "COD3" / "work"
            work.mkdir(parents=True)
            self.patch_all(on_windows() + [
                mock.patch.dict(os.environ, {"USERPROFILE": tmp}),
                mock.patch.object(pc_check, "controlled_folder_access", lambda: True),
                mock.patch.object(pc_check, "long_paths_enabled", lambda: True),
                mock.patch.object(pc_check, "windows_proxy_set", lambda: False),
                mock.patch.object(common, "UNDER_WINE", False)])
            titles = [n.title for n in pc_check.system_notes(work)]
            self.assertTrue(any(t.startswith("Controlled folder access is on, and the work folder") for t in titles),
                            titles)
            with mock.patch.object(pc_check, "controlled_folder_access", lambda: None):   # can't tell: quiet
                self.assertFalse(any("Controlled" in n.title for n in pc_check.system_notes(work)))

    def test_system_lines_name_the_versions(self):
        lines = pc_check.system_lines()
        self.assertTrue(lines[0].startswith(f"Setup tool {pipeline.TOOL_VERSION}, Python "))
        self.assertIn("CPUs", lines[1])


class PipelineHelpersTests(unittest.TestCase):
    def test_crlf_patch_gets_an_lf_copy(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp = Path(tmp)
            lf = tmp / "0001-a.patch"
            lf.write_bytes(b"diff --git a/x b/x\n--- a/x\n+++ b/x\n@@ -1 +1 @@\n-a\n+b\n")
            self.assertEqual(pipeline.lf_patch(lf, tmp / "lf"), lf)
            crlf = tmp / "0002-b.patch"
            crlf.write_bytes(lf.read_bytes().replace(b"\n", b"\r\n"))
            copy = pipeline.lf_patch(crlf, tmp / "lf")
            self.assertNotEqual(copy, crlf)
            self.assertEqual(copy.read_bytes(), lf.read_bytes())
            mixed = tmp / "0003-c.patch"   # one CRLF line in a file that changes a CRLF file: left alone
            mixed.write_bytes(b"diff --git a/x b/x\n--- a/x\n+++ b/x\n@@ -1 +1 @@\n-a\r\n+b\r\n")
            self.assertEqual(pipeline.lf_patch(mixed, tmp / "lf"), mixed)

    def test_codegen_runs_again_after_an_sdk_change(self):
        with tempfile.TemporaryDirectory() as tmp:
            proj = Path(tmp)
            gen = proj / "generated"
            for module in ("default", "saint_lo"):
                (gen / module).mkdir(parents=True)
                (gen / module / "codegen.stamp").write_text("fingerprint")
                (gen / module / "code.cpp").write_text("// code")
            (gen / "default" / "codegen.build.stamp").write_text("x")
            old_sdk, new_sdk = {"patches": ["a"]}, {"patches": ["a", "0027"]}
            # No record yet (a work folder from before this check): translate again.
            self.assertTrue(pipeline.codegen_sdk_changed(proj, old_sdk))
            common.write_json(gen / pipeline.CODEGEN_SDK_STAMP, old_sdk)
            self.assertFalse(pipeline.codegen_sdk_changed(proj, old_sdk))
            self.assertTrue(pipeline.codegen_sdk_changed(proj, new_sdk))
            self.assertTrue(pipeline.forget_codegen(proj))
            self.assertEqual(sorted(gen.glob("*/codegen*stamp")), [])
            self.assertTrue((gen / "saint_lo" / "code.cpp").is_file())   # the code itself stays
            self.assertFalse(pipeline.forget_codegen(proj))

    def test_launcher_bat(self):
        bat = pipeline.launcher_bat("..\\work\\tools\\python\\pythonw.exe", "C:\\Py 100%\\pythonw.exe")
        self.assertTrue(bat.endswith("\r\n"))
        self.assertNotIn("\n", bat.replace("\r\n", ""))
        lines = bat.splitlines()
        near = lines.index('if not defined PYW if exist "..\\work\\tools\\python\\pythonw.exe" '
                           'set PYW="..\\work\\tools\\python\\pythonw.exe"')
        self.assertIn('if not defined PYW if exist "C:\\Py 100%%\\pythonw.exe"', lines[near + 1])   # % for cmd
        self.assertIn(":no_python", bat)
        # [setup-layout] 2026-12-01 Under Wine "where" finds everything and "&&" runs after a missing command.
        self.assertNotIn("where ", bat)
        self.assertNotIn("&&", bat)
        self.assertIn("if not defined PYW if not errorlevel 1 set PYW=pyw -3", bat)
        self.assertNotIn("if exist", pipeline.launcher_bat())

    def test_the_launchers_python_is_found_after_a_move(self):
        """[portable-1221] 2026-12-22 First by its place seen from the output folder."""
        python = os.path.join(os.sep, "project", "work", "tools", "python", "python.exe")
        output = Path(os.sep) / "project" / "output"
        with mock.patch.object(pipeline, "IS_WINDOWS", True), mock.patch.object(pipeline.sys, "executable", python):
            self.assertEqual(pipeline.launcher_pythons(output),
                             [os.path.join("..", "work", "tools", "python", "pythonw.exe"),
                              os.path.join(os.sep, "project", "work", "tools", "python", "pythonw.exe")])
            with mock.patch.object(pipeline.os.path, "relpath", side_effect=ValueError("another drive")):
                self.assertEqual(len(pipeline.launcher_pythons(output)), 1)
        with mock.patch.object(pipeline, "IS_WINDOWS", False):
            self.assertEqual(pipeline.launcher_pythons(output), [])


class SetupBatTests(unittest.TestCase):
    INNER, TOP = TOOL / "setup.bat", TOOL.parent / "setup.bat"
    TRIED = ('py -3 -c "%CHECK%"', 'python -c "%CHECK%"', '"%PYDIR%\\python.exe" -c "%CHECK%"')

    @staticmethod
    def commands(bat: Path) -> list:
        """Its lines that cmd runs: no comments and nothing that is only shown."""
        lines = [line.strip() for line in bat.read_text().splitlines()]
        return [line for line in lines if line and not line.lower().startswith(("echo", "rem", ":", "::"))]

    def test_what_both_say_when_the_zip_wasnt_extracted(self):
        inner = self.INNER.read_text()
        self.assertIn('if not exist "%~dp0cod3_waw_setup.py"', inner)
        for text in (inner, self.TOP.read_text()):
            self.assertIn(":not_extracted", text)

    def test_each_python_is_judged_by_its_own_exit_code(self):
        # [setup-layout] 2026-12-01 A bare Wine prefix "found" py -3: Wine's cmd runs "&&" after a missing command.
        # [portable-1221] 2026-12-22 And a program that can't start leaves a negative number, which "if errorlevel 1"
        # takes for a success.
        lines = self.commands(self.INNER)
        tries = [i for i, line in enumerate(lines) if line.startswith(self.TRIED)]
        self.assertEqual(len(tries), 4)   # three Pythons, and the one just unpacked
        for i in tries:
            self.assertTrue(lines[i].endswith(" >nul 2>&1"), lines[i])
            self.assertRegex(lines[i + 1], r'^if (not )?"%ERRORLEVEL%"=="0" ')
        self.assertEqual([line for line in lines if "&&" in line],
                         [r'reg query "HKCU\Software\Wine" >nul 2>&1 && set C3W_WINE=1'])
        self.assertIn("sys.maxsize < 2**32", self.INNER.read_text())

    def test_no_blocks_in_parentheses(self):
        """A ")" in a folder name would end them early."""
        for bat in (self.INNER, self.TOP):
            for line in self.commands(bat):
                if not line.lower().startswith("set "):
                    self.assertFalse(line.endswith("("), line)

    def test_python_is_downloaded_checked_and_unpacked_never_installed(self):
        text = self.INNER.read_text()
        self.assertNotRegex(text, r"[0-9a-f]{64}")   # the version, SHA-256 and places are in the list alone
        self.assertEqual(text.count('find.exe" /i "%PYSHA256%"'), 1)
        steps = [text.index(step) for step in ("curl.exe\" --fail", "certutil.exe\" -hashfile", "goto wrong_file", "set PYREADY=1",
                                               "tar.exe\" -xf", 'set PY="%PYDIR%\\python.exe"\ngoto run')]
        self.assertEqual(steps, sorted(steps))   # nothing is unpacked or run before its hash was right
        for installer in ("winget", "msiexec", "/quiet", "InstallAllUsers"):
            self.assertNotIn(installer, text)

    def test_the_list_it_reads_says_the_same_as_the_table(self):
        lines = [line.split(" ") for line in
                 (TOOL / "data" / "python-for-windows.txt").read_text(encoding="ascii").splitlines()[1:]]
        python = DependencyTable.of_this_tool().programs["python"]
        file = python.file("windows x86_64")
        self.assertEqual(lines, [["version", python.version], ["file", file.name], ["sha256", file.sha256],
                                 *(["from", address] for address in file.addresses)])
        words = set(re.findall(r'if "%%A"=="(\w+)"', self.INNER.read_text()))
        self.assertEqual(words, {line[0] for line in lines})

    def test_yes_asks_nothing_and_waits_for_no_key(self):
        text = self.INNER.read_text()
        self.assertIn('if /i "%~1"=="--yes" set "ASK="', text)
        questions = [i for i, line in enumerate(self.commands(self.INNER)) if line.startswith("set /p ")]
        lines = self.commands(self.INNER)
        self.assertEqual(len(questions), 2)
        for i in questions:   # skipped when nobody is there to answer
            self.assertTrue(lines[i - 2].startswith("if not defined ASK goto "), lines[i - 2])
        waits = [line for line in lines if "pause" in line]
        self.assertEqual(waits, ["pause",   # the zip that wasn't extracted: before the arguments are read
                                 "if defined ASK pause",
                                 '%PY% "%~dp0cod3_waw_setup.py" %* || pause & exit /b'])
        self.assertIn("if not defined ASK goto run_unattended", lines)

    def test_smart_app_control_is_said_before_anything_is_downloaded(self):
        text = self.INNER.read_text()
        self.assertLess(text.index("VerifiedAndReputablePolicyState"), text.index("curl.exe\" --fail"))
        self.assertIn("Nothing was changed or downloaded.", text)

    def test_sh_wants_64_bit_on_windows(self):
        self.assertIn("sys.maxsize < 2**32", (TOOL / "setup.sh").read_text())


if __name__ == "__main__":
    unittest.main()
