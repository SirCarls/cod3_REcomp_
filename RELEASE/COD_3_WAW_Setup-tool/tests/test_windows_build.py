"""[portable-1221] 2026-12-22 One way to make the Windows programs, on Linux and on Windows, with nothing installed:
the kits a game is built with (c3w/game_kit.py), the SDK's two builds (c3w/sdk_builds.py), the build's own temporary
folder (c3w/project_paths.py), the shortcut (c3w/windows_shortcut.py) and Smart App Control. Nothing is compiled.

    python -m unittest discover -s COD_3_WAW_Setup-tool/tests
"""
import os
import sys
import tempfile
import threading
import unittest
from pathlib import Path
from types import ModuleType
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from c3w import common, cross, deps, pc_check, pipeline, sdk_builds, windows_shortcut  # noqa: E402
from c3w.common import Log, write_json  # noqa: E402
from c3w.game_kit import LinuxKit, WindowsKit  # noqa: E402
from c3w.pipeline import BuildOptions, Pipeline  # noqa: E402
from c3w.project_paths import BuildCaches  # noqa: E402


class Patched(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.folder = Path(temporary.name).resolve()

    def patch(self, *patches):
        for p in patches:
            p.start()
            self.addCleanup(p.stop)

    def pipeline(self, windows: bool) -> Pipeline:
        self.patch(*(mock.patch.object(pipeline, name, value)
                     for name, value in (("IS_WINDOWS", windows), ("IS_LINUX", not windows))),
                   mock.patch.object(common, "IS_WINDOWS", windows), mock.patch.object(deps, "IS_WINDOWS", windows))
        p = Pipeline(BuildOptions(output_dir=str(self.folder / "out"), work_dir=str(self.folder / "work")),
                     Log(sinks=[]), threading.Event())
        p.tc = deps.Toolchain(git=Path("git"), cmake=Path("cmake"), ninja=Path("ninja"), cc=Path("clang"),
                              cxx=Path("clang++"), clang_version=20)
        return p


class SdkBuildsTests(Patched):
    def test_an_sdk_counts_only_when_it_is_there_and_made_from_the_same(self):
        checkout, work, made_from = self.folder / "rexglue-sdk", self.folder, {"commit": "abc"}
        build = sdk_builds.FOR_WINDOWS
        self.assertFalse(build.is_current(checkout, work, made_from))
        write_json(build.stamp(work), made_from)
        self.assertFalse(build.is_current(checkout, work, made_from))   # noted, but its files are gone
        (build.install_folder(checkout) / "lib" / "cmake" / "rexglue").mkdir(parents=True)
        self.assertTrue(build.is_current(checkout, work, made_from))
        self.assertFalse(build.is_current(checkout, work, {"commit": "def"}))

    def test_a_windows_pc_makes_the_sdk_the_linux_tool_makes_the_windows_games_with(self):
        """Same sources, patches, compiler release and options, so also the same programs."""
        commands = {}
        for windows in (False, True):
            p = self.pipeline(windows)
            seen = []
            p.runner = mock.Mock(run=lambda cmd, seen=seen, **kw: seen.append([str(c) for c in cmd]) or 0)
            folder = sdk_builds.FOR_WINDOWS.build_folder(p.sdk_src)
            p._configure_windows_sdk(folder, self.folder / "toolchain.cmake")
            commands[windows] = seen
        self.assertEqual(commands[False], commands[True])
        linux, windows = (self.pipeline(system)._sdk_stamp_data(sdk_builds.FOR_WINDOWS) for system in (False, True))
        self.assertNotEqual(linux.pop("toolchain"), windows.pop("toolchain"))   # one release, packed for each system
        self.assertEqual(linux, windows)

    def test_this_systems_sdk(self):
        self.assertIs(self.pipeline(windows=False).own_sdk, sdk_builds.FOR_LINUX)
        self.assertIs(self.pipeline(windows=True).own_sdk, sdk_builds.FOR_WINDOWS)


class KitTests(Patched):
    def test_the_windows_kit(self):
        kit = WindowsKit(Path("toolchain.cmake"), Path("/llvm/bin"), Path("/sdk"), Path("/own/rexglue"))
        self.assertEqual(kit.program_file("cod3"), "cod3.exe")
        args = kit.configure_args()
        self.assertIn("-DCMAKE_TOOLCHAIN_FILE=toolchain.cmake", args)
        self.assertIn(f"-DREXGLUE_CODEGEN={Path('/own/rexglue')}", args)   # the one that runs on this PC
        self.assertIn(cross.runtime_dll_folder(Path("/llvm/bin")), kit.library_folders())   # libc++.dll
        self.assertTrue(kit.system_library_check()("KERNEL32.dll"))
        self.assertFalse(kit.system_library_check()("libc++.dll"))
        self.assertIn("SDL3.dll", kit.missing_text("Call of Duty 3", [("cod3.exe", "SDL3.dll")]))

    def test_the_linux_kit(self):
        kit = LinuxKit(Path("/usr/bin/clang"), Path("/usr/bin/clang++"), Path("/sdk"))
        self.assertEqual(kit.program_file("cod3"), "cod3")
        self.assertIsNone(kit.toolchain_file)
        self.assertIn("-DCMAKE_CXX_COMPILER=/usr/bin/clang++", kit.configure_args())
        self.assertEqual(kit.libraries_built_in(self.folder), [])

    def test_the_kits_keep_to_folders_of_their_own(self):
        self.assertNotEqual(LinuxKit.build_name, WindowsKit.build_name)


class TemporaryFolderTests(Patched):
    def test_windows_builds_use_the_projects_own(self):
        """Windows' usual one is in the user's profile, on the drive Windows is on."""
        caches = BuildCaches(self.folder / "tools")
        usual = str(self.folder / "profile")
        os.mkdir(usual)
        self.patch(mock.patch.object(common, "IS_WINDOWS", True),
                   mock.patch.dict(os.environ, {"TEMP": usual, "TMP": usual}))
        with self.assertRaisesRegex(RuntimeError, "a failed build"), caches.during_build():
            self.assertEqual(os.environ["TEMP"], str(self.folder / "tools" / "caches" / "temp"))
            (Path(os.environ["TMP"]) / "left by a stopped compiler.o").write_bytes(b"x")
            (Path(os.environ["TMP"]) / "folder").mkdir()
            raise RuntimeError("a failed build")
        self.assertEqual((os.environ["TEMP"], os.environ["TMP"]), (usual, usual))
        self.assertEqual(list(caches.temp_folder.iterdir()), [])

    def test_linux_keeps_its_own(self):
        caches = BuildCaches(self.folder / "tools")
        self.patch(mock.patch.object(common, "IS_WINDOWS", False), mock.patch.dict(os.environ, {"TMPDIR": "/tmp"}))
        with caches.during_build():
            self.assertEqual(os.environ["TMPDIR"], "/tmp")
        self.assertFalse(caches.temp_folder.exists())


class SmartAppControlTests(Patched):
    def windows_says(self, state):
        registry = ModuleType("winreg")
        registry.HKEY_LOCAL_MACHINE = 0
        registry.OpenKey = mock.MagicMock()
        registry.QueryValueEx = mock.Mock(return_value=(state, 4)) if state is not None else \
            mock.Mock(side_effect=FileNotFoundError())
        self.patch(mock.patch.dict(sys.modules, {"winreg": registry}), mock.patch.object(common, "IS_WINDOWS", True))

    def test_what_windows_says(self):
        for state, meaning in ((0, "off"), (1, "on"), (2, "evaluation"), (None, "")):
            self.windows_says(state)
            self.assertEqual(pc_check.smart_app_control(), meaning)

    def test_the_check_names_it_only_when_it_is_on(self):
        for state, named in ((1, True), (2, False), (None, False)):
            self.windows_says(state)
            with mock.patch.multiple(pc_check, controlled_folder_access=lambda: None, windows_proxy_set=lambda: False,
                                     long_paths_enabled=lambda: True):
                notes = pc_check.system_notes(self.folder)
            found = [n for n in notes if "Smart App Control" in n.title]
            self.assertEqual(bool(found), named, state)
            self.assertTrue(all(n.level == pc_check.ERROR for n in found))


@unittest.skipUnless(common.IS_WINDOWS, "Windows' own shortcut maker")
class ShortcutTests(Patched):
    def test_it_holds_the_full_way_and_the_way_from_its_own_folder(self):
        program = self.folder / "Call of Duty 3" / "bin" / "cod3.exe"
        program.parent.mkdir(parents=True)
        program.write_bytes(b"MZ")
        link = self.folder / "Call of Duty 3" / "Call of Duty 3.lnk"
        for _ in range(2):   # made, then replaced
            windows_shortcut.create(program, link)
        data = link.read_bytes()
        self.assertEqual(data[:4], b"L\x00\x00\x00")
        self.assertIn(b"cod3.exe", data)
        self.assertNotIn(b".lnk", data)
        if not common.UNDER_WINE:   # (Wine doesn't work out the way from the shortcut's own folder)
            self.assertIn(r"\bin\cod3.exe".encode("utf-16-le"), data.replace(str(program).encode("utf-16-le"), b""))


if __name__ == "__main__":
    unittest.main()
