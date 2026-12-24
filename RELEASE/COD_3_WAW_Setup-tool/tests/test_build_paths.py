"""[waw-decomp] 2026-11-16 (rc2-paths; owner 14:33: "Please make sure ANY character that windows supports within a
path is allowed"): the setup tool's handling of folder names with every character Windows allows, checked on any
system. Windows' own rules are checked with PureWindowsPath, so a Linux PC keeps checking them too.

Windows allows every character in a file or folder name except < > : " / \\ | ? * and the control characters, with no
trailing space or period and none of the device names (CON, PRN, AUX, NUL, COM1-9, LPT1-9). Build tools don't: CMake
splits lists at ";" and expands "${...}", make and ninja read "$" and "#", .bat files "%", shells quotes, "$" and "`".
The tool keeps the user's folder as it is named and gives the build tools a link with a plain name instead
(common.alias_path); these tests check that every such character sends a path through the link, that the link
works, and that the files the tool writes for CMake and cmd read the paths back whole.

    python -m unittest discover -s COD_3_WAW_Setup-tool/tests
"""
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path, PurePosixPath, PureWindowsPath
from types import SimpleNamespace
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from c3w import bro_windows, common, cross, pipeline, wsl  # noqa: E402

# One folder name with a leading space, a "-" after it, every ASCII punctuation mark Windows allows, the patterns
# shells, CMake, make, .bat files and configure_file expand, accented letters, other scripts and an emoji outside the
# Basic Multilingual Plane.
TORTURE = " -T e!s#t$ %&'()+,;=@[]^_`{}~ \u00e9 \u00df \u65e5\u672c\u8a9e \u03a9 \U0001F600 ${v} %v% !v! @v@ $(v) [ab]"
ALLOWED_PUNCTUATION = " !#$%&'()+,-.;=@[]^_`{}~"
FORBIDDEN = '<>:"/\\|?*'
RESERVED = {"CON", "PRN", "AUX", "NUL", *(f"COM{i}" for i in range(1, 10)), *(f"LPT{i}" for i in range(1, 10))}
# Characters that need no link anywhere (PLAIN_PATH_CHARACTERS' punctuation)
PLAIN_PUNCTUATION = set("_-.+~")


def windows_allows(name: str) -> bool:
    """Whether Windows allows `name` as a file or folder name."""
    if not name or name in (".", "..") or name.endswith((" ", ".")):
        return False
    if any(c in FORBIDDEN or ord(c) < 32 for c in name):
        return False
    return name.split(".", 1)[0].rstrip(" ").upper() not in RESERVED


class NamesTests(unittest.TestCase):
    def test_the_names_here_are_ones_windows_allows(self):
        self.assertTrue(windows_allows(TORTURE))
        for c in ALLOWED_PUNCTUATION.strip():
            self.assertTrue(windows_allows(f"a{c}b"), c)
        for c in FORBIDDEN:
            self.assertFalse(windows_allows(f"a{c}b"), c)
        self.assertFalse(windows_allows("ends with a space "))
        self.assertFalse(windows_allows("NUL.txt"))


class AwkwardPathTests(unittest.TestCase):
    def test_windows_rules(self):
        plain = str(PureWindowsPath("C:/Games/COD3_v2.1-final+x~1/work"))
        self.assertFalse(common.awkward_path(plain, windows=True))
        for c in ALLOWED_PUNCTUATION:
            path = str(PureWindowsPath("C:/G") / f"a{c}b")
            self.assertEqual(common.awkward_path(path, windows=True), c not in PLAIN_PUNCTUATION, repr(c))
        for letter in ("\u00e9", "\u65e5", "\U0001F600"):   # the ANSI code page can't spell them
            self.assertTrue(common.awkward_path(str(PureWindowsPath("C:/G") / f"a{letter}b"), windows=True))
        self.assertTrue(common.awkward_path(str(PureWindowsPath("C:/") / TORTURE), windows=True))
        self.assertTrue(common.awkward_path("C:\\" + "x" * 70, windows=True))       # 260-character limit
        self.assertTrue(common.awkward_path("\\\\server\\share\\COD3", windows=True))  # a network share

    def test_linux_rules(self):
        self.assertFalse(common.awkward_path("/home/user/COD3_v2.1-final+x~1/work", windows=False))
        for c in ALLOWED_PUNCTUATION:
            self.assertEqual(common.awkward_path(f"/home/user/a{c}b", windows=False), c not in PLAIN_PUNCTUATION,
                             repr(c))
        # Letters outside ASCII: UTF-8 everywhere on Linux, no link needed (as before)
        self.assertFalse(common.awkward_path("/home/user/jos\u00e9/\u65e5\u672c\u8a9e/\U0001F600", windows=False))
        self.assertTrue(common.awkward_path(str(PurePosixPath("/home") / TORTURE), windows=False))

    def test_this_systems_rules_by_default(self):
        with mock.patch.object(common, "IS_WINDOWS", True):
            self.assertTrue(common.awkward_path("C:\\Users\\user\\caf\u00e9\\COD3"))
        with mock.patch.object(common, "IS_WINDOWS", False):
            self.assertFalse(common.awkward_path("/home/user/caf\u00e9/COD3"))
            self.assertTrue(common.awkward_path("/home/user/a;b"))


def private_link_places(tmp: Path) -> dict:
    """Environment that keeps every place alias_path may put a link inside `tmp` (the cache folder, AppData, the
    system drive's root, the user name in /var/tmp's), so a test never moves a link a real build uses."""
    return {"XDG_CACHE_HOME": str(tmp / "cache"), "LOCALAPPDATA": str(tmp / "local"),
            "SystemDrive": str(tmp / "drive"), "USER": "c3w-test", "LOGNAME": "c3w-test"}


class AliasTests(unittest.TestCase):
    def test_a_folder_with_every_character_gets_a_plain_link(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp) / TORTURE / "work"
            with mock.patch.dict(os.environ, private_link_places(Path(tmp))):
                link = common.alias_path(folder, "work")
                if link == folder:
                    self.skipTest("no link could be made on this system")
                self.assertFalse(common.awkward_path(str(link)))
                self.assertTrue(os.path.samefile(link, folder))
                (folder / "x.c").write_text("int x;\n", encoding="utf-8")
                self.assertEqual((link / "x.c").read_text(encoding="utf-8"), "int x;\n")
                self.assertEqual(common.alias_path(folder, "work"), link)       # reused
                common.remove_build_link(link, folder)
                self.assertTrue((folder / "x.c").exists())                    # the files stay

    def test_two_folders_get_two_links(self):
        a, b = Path("/x") / TORTURE / "one", Path("/x") / TORTURE / "two"
        self.assertNotEqual(common.path_digest(a), common.path_digest(b))
        self.assertRegex(common.path_digest(a), r"^[0-9a-f]{8}$")

    def test_two_work_folders_building_at_once_keep_their_own_links(self):
        # [waw-decomp] 2026-11-17 (S9): build_path's link name carries the work folder's digest, so making the
        # second folder's link doesn't repoint the first one's
        with tempfile.TemporaryDirectory() as tmp:
            one, two = Path(tmp) / TORTURE / "one", Path(tmp) / TORTURE / "two"
            with mock.patch.dict(os.environ, private_link_places(Path(tmp))):
                link_one, link_two = common.build_path(one), common.build_path(two)
                if link_one == one or link_two == two:
                    self.skipTest("no link could be made on this system")
                self.assertNotEqual(link_one, link_two)
                self.assertTrue(os.path.samefile(link_one, one))
                self.assertTrue(os.path.samefile(link_two, two))
                self.assertIn(common.work_link_name(one), link_one.name)

    def test_the_pcs_own_python_gets_its_link_in_the_project(self):
        """2026-12-22: Python in C:\\Program Files made the tool put a link in the root of C:."""
        with tempfile.TemporaryDirectory() as tmp:
            python = Path(tmp) / "Program Files" / "Python312"
            python.mkdir(parents=True)
            (python / "python3").write_text("")
            project = Path(tmp) / "SetupTool"
            with mock.patch.dict(os.environ, private_link_places(Path(tmp))), \
                    mock.patch.object(common, "project_dir", lambda: project), \
                    mock.patch.object(common.sys, "executable", str(python / "python3")):
                given = Path(common.console_python())
                self.assertEqual(given.parent.parent, project / "work" / "tools")
                self.assertTrue(os.path.samefile(given, python / "python3"))
                self.assertEqual(Path(common.console_python()), given)              # reused
            self.assertEqual(sorted(p.name for p in Path(tmp).iterdir()), ["Program Files", "SetupTool"])

    def test_cmake_is_told_which_python_to_use(self):
        """2026-12-22: on a PC with a Python 3.14 of its own, Call of Duty 3's build ran its scripts with that one."""
        run = SimpleNamespace(tc=SimpleNamespace(cmake="cmake", ninja="ninja"), _speed_args=lambda *a, **k: [],
                              _python_setting=pipeline.Pipeline._python_setting)
        kit = SimpleNamespace(configure_args=lambda: [], compilers=lambda: [], links_for_this_pc=True)
        command = pipeline.Pipeline._configure_command(run, kit, Path("src"), Path("build"))
        self.assertIn(f"-DPython3_EXECUTABLE={common.console_python()}", command)

    def test_only_the_build_folders_have_to_be_short(self):
        tools = "D:\\Games\\Recompiled\\Call_of_Duty_3\\SetupTool\\work\\tools\\python-12345678-link"
        self.assertTrue(common.awkward_path(tools, windows=True))
        self.assertFalse(common.awkward_path(tools, windows=True, longest=common.WINDOWS_PATH_LIMIT // 2))

    def test_project_link_is_the_project_or_a_plain_link_to_it(self):
        with tempfile.TemporaryDirectory() as tmp:
            with mock.patch.dict(os.environ, private_link_places(Path(tmp))):
                link = common.project_link()
            self.assertTrue(os.path.samefile(link, common.project_dir()))
            if link != common.project_dir():
                self.assertFalse(common.awkward_path(str(link)))
                common.remove_build_link(link, common.project_dir())


def cmake_reads(text: str, variable: str) -> str:
    """What CMake makes of `variable` after reading `text` (cmake -P), or "" without CMake."""
    cmake = shutil.which("cmake")
    if not cmake:
        return ""
    with tempfile.TemporaryDirectory() as tmp:
        script = Path(tmp) / "read.cmake"
        script.write_text(text + f'\nmessage(NOTICE "VALUE=[${{{variable}}}]")\n', encoding="utf-8")
        p = subprocess.run([cmake, "-P", str(script)], capture_output=True, text=True, encoding="utf-8")
    out = p.stdout + p.stderr
    return out.split("VALUE=[", 1)[1].rsplit("]", 1)[0] if "VALUE=[" in out else out


class FilesForCMakeTests(unittest.TestCase):
    def test_cmake_quote_keeps_dollars_and_quotes(self):
        name = "C:/G/" + TORTURE.replace(";", "")    # (a ";" makes a list in CMake whatever the quoting)
        quoted = common.cmake_quote(name)
        self.assertNotRegex(quoted, r"(?<!\\)\$")      # every $ escaped
        self.assertIn("\\${v}", quoted)
        got = cmake_reads(f"set(X {quoted})", "X")
        if got:
            self.assertEqual(got, name)

    def test_bro_windows_toolchain_file(self):
        tc_bin = PurePosixPath("/w") / TORTURE.replace(";", "") / "llvm-mingw" / "bin"
        text = bro_windows.toolchain_file_text(Path(str(tc_bin)))
        got = cmake_reads(text, "CMAKE_C_COMPILER")
        if got:
            self.assertEqual(got, cross.program(Path(str(tc_bin)), "clang").as_posix())
        self.assertIn("\\${v}", text)

    def test_cross_toolchain_file(self):
        with tempfile.TemporaryDirectory() as tmp:
            top = Path(tmp) / TORTURE.replace(";", "")
            tc_bin = top / "llvm-mingw" / "bin"
            (tc_bin.parent / cross.TOOLCHAIN_TRIPLE / "include").mkdir(parents=True)
            sdk = top / "sdk"
            for d in ("src", "include", "thirdparty"):
                (sdk / d).mkdir(parents=True)
            (top / "headers").mkdir()
            toolchain = cross.prepare(top / "work", tc_bin, top / "headers", sdk)
            text = toolchain.read_text(encoding="utf-8")
            self.assertIn("\\${v}", text)
            got = cmake_reads(text, "CMAKE_C_FLAGS_INIT")
            if got:
                inc = (top / "work" / "mingw" / "include").as_posix()
                self.assertEqual(got, f'-march=x86-64-v2 -idirafter "{inc}"')


class BatFileTests(unittest.TestCase):
    def test_glslc_bat_doubles_percent_signs(self):
        python = str(PureWindowsPath("C:/") / "a%v%b" / "python.exe")
        glslang = PureWindowsPath("C:/") / "100%" / "glslang.exe"
        text = bro_windows.glslc_wrapper_text(python, Path(str(glslang)))
        self.assertIn("a%%v%%b", text)
        self.assertIn("100%%", text)
        self.assertIn('"%~dp0bro_glslc.py"', text)     # the copy beside the .bat, not the tool's own folder
        self.assertTrue(text.rstrip("\r\n").endswith(" %*"))

    def test_bat_bytes(self):
        self.assertEqual(bro_windows.bat_bytes("@echo C:\\plain\r\n"), b"@echo C:\\plain\r\n")
        self.assertEqual(bro_windows.bat_bytes("@echo \U0001F600\r\n").decode("utf-8"), "@echo \U0001F600\r\n")


class WslTests(unittest.TestCase):
    def test_every_character_reaches_wsl(self):
        for name in (TORTURE, "-starts with a dash", "trailing.dots.inside"):
            win = PureWindowsPath("C:/") / name / "out"
            self.assertEqual(wsl.to_wsl_path(win), f"/mnt/c/{name}/out")


if __name__ == "__main__":
    unittest.main()
