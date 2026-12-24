"""Tests for the SDL3 of Big Red One and Finest Hour. [portable-1221] 2026-12-21

It is always the ReXGlue SDK's own copy, never one that happens to be installed on the PC. Two places see to that: the
setup tool makes the SDK first and passes its SDL3 on (c3w/borrowed_sdk.py), and the games' CMake files stop when they
weren't given it (xplat/cmake/XplatSdl3.cmake). Nothing is downloaded and no game is built; the CMake tests build a
program of three lines and are left out on a PC without CMake or a C compiler.

    python -m unittest discover -s COD_3_WAW_Setup-tool/tests
"""
import os
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from c3w import borrowed_sdk, bro, common, fh, shared_sdk  # noqa: E402
from c3w.common import Cancelled, Install, Log, SetupError  # noqa: E402

PROJECT = Path(__file__).resolve().parent.parent.parent
MODULE = PROJECT / "xplat" / "cmake" / "XplatSdl3.cmake"
PATCHES = PROJECT / "COD_3_WAW_Setup-tool" / "patches"


def write(path: Path, text: str = "") -> Path:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text, encoding="utf-8")
    return path


class WorkFolder(unittest.TestCase):
    """An output and a work folder of its own, with Finest Hour's layout in them."""

    def setUp(self):
        self.root = Path(tempfile.mkdtemp(prefix="borrowed sdk "))
        self.addCleanup(shutil.rmtree, self.root, ignore_errors=True)
        self.out, self.work = self.root / "out", self.root / "work"
        self.layout = fh.layout(self.out, self.work, self.root / "repo")
        self.options = fh.BuildOptions(source="disc.iso", output_dir=str(self.out), work_dir=str(self.work), jobs=3)

    def put_sdk_parts(self, sdl3=True, ffmpeg=True, imgui=True):
        if sdl3:
            write(self.layout.sdk_sdl3 / "SDL3Config.cmake")
        if ffmpeg:
            write(self.layout.sdk / "thirdparty" / "FFmpeg" / "configure")
        if imgui:
            write(self.layout.sdk / "thirdparty" / "imgui" / "imgui.h")


class MakingTheSdk(WorkFolder):
    def borrowed(self, build=lambda: None, downloads=()):
        """A BorrowedSdk whose SDK steps are `build`; self.made: what they were made with."""
        self.made = []
        test = self

        class SdkSteps:
            def __init__(self, *arguments):
                test.made.append(arguments)

            def build(self):
                build()

            def downloads(self):
                return list(downloads)

        with mock.patch.object(shared_sdk, "SharedSdk", SdkSteps):
            return borrowed_sdk.BorrowedSdk("Finest Hour", self.options, self.layout, self.work, Log(),
                                            threading.Event())

    def test_it_is_made_in_the_games_work_folder_and_its_parts_are_used(self):
        parts = self.borrowed(self.put_sdk_parts).make()
        self.assertEqual(self.made[0][:4], (str(self.out), str(self.work), 3, True))
        self.assertEqual(parts.sdl3, self.layout.sdk_sdl3)
        for folder in (parts.sdl3, parts.ffmpeg, parts.imgui):
            self.assertIn(self.work, folder.parents)

    def test_a_build_without_it_stops_and_says_why(self):
        def fail():
            raise RuntimeError("no C++ compiler")
        with self.assertRaises(SetupError) as stopped:
            self.borrowed(fail).make()
        for words in ("Finest Hour", "SDL3", "no C++ compiler"):
            self.assertIn(words, str(stopped.exception))

    def test_an_sdk_without_a_part_stops_too(self):
        with self.assertRaises(SetupError) as stopped:
            self.borrowed(lambda: self.put_sdk_parts(sdl3=False)).make()
        self.assertIn("no SDL3", str(stopped.exception))
        self.assertIn(str(self.layout.sdk), str(stopped.exception))
        self.assertNotIn("FFmpeg", str(stopped.exception))

    def test_the_users_stop_is_no_error(self):
        def stop():
            raise Cancelled()
        with self.assertRaises(Cancelled):
            self.borrowed(stop).make()

    def test_only_whole_parts_count(self):
        self.assertEqual(borrowed_sdk.SdkParts.in_work_folder(self.layout), borrowed_sdk.SdkParts())
        self.layout.sdk_sdl3.mkdir(parents=True)          # the folder alone
        self.put_sdk_parts(sdl3=False, ffmpeg=False)
        parts = borrowed_sdk.SdkParts.in_work_folder(self.layout)
        self.assertEqual(parts.missing(), ["SDL3", "FFmpeg's source"])
        self.assertEqual(parts.imgui, self.layout.sdk / "thirdparty" / "imgui")


class TheGamesBuilds(WorkFolder):
    """Both games' first step on Linux, up to the SDK: with everything else there, the build ends with the SDK's error
    instead of going on with another SDL3."""

    def first_step(self, game, options, layout):
        asked = []
        stopped = SetupError("the SDK couldn't be made")
        tools = bro.Tools(git=Path("git"), cmake=Path("cmake"), cmake_version=(3, 28, 3), cc=Path("cc"),
                          glslc=Path("glslc"), pkgconfig=Path("pkg-config"))
        sdk = mock.Mock()
        sdk.downloads.return_value = [Install("the-sdk", "the SDK's source", str(self.work))]
        sdk.make.side_effect = stopped
        with mock.patch.object(game, "IS_WINDOWS", False), mock.patch.object(bro, "IS_WINDOWS", False), \
                mock.patch.object(game, "BorrowedSdk", return_value=sdk) as borrowed, \
                mock.patch.object(bro, "find_tools", return_value=tools), \
                mock.patch.object(bro, "downloads", return_value=[]), \
                mock.patch.object(bro, "ensure_tools", return_value=tools), \
                mock.patch.object(game.APPROVAL, "require", side_effect=lambda items, log: asked.extend(items)):
            with self.assertRaises(SetupError) as error:
                game._build_steps(options, layout, self.work, mock.Mock(), mock.Mock(), Log(), threading.Event(),
                                  lambda number: None)
        self.assertIs(error.exception, stopped)
        self.assertEqual(asked[-1].key, "the-sdk")          # on the one list that the user approves first
        self.assertEqual(borrowed.call_args[0][3], self.work)
        return borrowed.call_args[0][0]

    def test_big_red_one(self):
        options = bro.BuildOptions(source="disc.iso", output_dir=str(self.out), work_dir=str(self.work))
        self.assertEqual(self.first_step(bro, options, bro.layout(self.out, self.work, self.root / "repo")),
                         "Big Red One")

    def test_finest_hour(self):
        self.assertEqual(self.first_step(fh, self.options, self.layout), "Finest Hour")

    def test_the_room_the_sdk_takes_is_asked_for_only_when_it_is_made(self):
        with mock.patch.object(bro, "IS_WINDOWS", False):
            self.assertEqual(bro.sdk_room(self.layout), bro.SDK_ROOM)
            self.put_sdk_parts()
            self.assertEqual(bro.sdk_room(self.layout), 0)
        shutil.rmtree(self.layout.sdk)
        with mock.patch.object(bro, "IS_WINDOWS", True):
            self.assertEqual(bro.sdk_room(self.layout), 0)


class TheSdksSteps(WorkFolder):
    """shared_sdk.SharedSdk, with its two steps doing nothing."""

    def sdk(self, log=None):
        return shared_sdk.SharedSdk(str(self.out), str(self.work), 2, False, log or Log(), threading.Event())

    def test_an_sdk_built_with_tracy_stays_as_it_is(self):
        self.assertFalse(self.sdk().o.tracy)
        write(self.work / "sdk.stamp.json", '{"tracy": true}')
        self.assertTrue(self.sdk().o.tracy)

    def test_they_write_into_the_games_own_log(self):
        log = Log()
        log.file = self.root / "the game's build.log"
        sdk = self.sdk(log)
        with mock.patch.object(shared_sdk.SharedSdk, "dependencies"), mock.patch.object(shared_sdk.SharedSdk, "sdk"):
            sdk.build()
        self.assertEqual(log.file, self.root / "the game's build.log")
        self.assertIn("The ReXGlue SDK is ready", log.file.read_text(encoding="utf-8"))
        self.assertFalse((self.work / "setup.log").exists())
        self.assertEqual([p for p in self.out.rglob("*") if p.is_file()] if self.out.exists() else [], [])


class TheProjectsFixesToSdl3(unittest.TestCase):
    """The Windows versions' SDL3 is built from SDL's own source, without the project's patches (bro_windows.py). That is
    right only while every one of them changes code that isn't in a Windows build."""

    LINUX_ONLY = re.compile(r"src/(audio/(alsa|pipewire|pulseaudio)|video/(wayland|x11|kmsdrm)|core/(linux|unix)|"
                            r"joystick/linux|haptic/linux)/")

    def test_each_one_changes_code_for_linux_only(self):
        changed = {}
        for patch in sorted(PATCHES.glob("*.patch")):
            for file in re.findall(r"^\+\+\+ b/thirdparty/sdl3/(\S+)", patch.read_text(encoding="utf-8"), re.M):
                changed.setdefault(file, patch.name)
        self.assertTrue(changed, "no patch changes SDL3: is this test still needed?")
        for file, patch in changed.items():
            self.assertRegex(file, self.LINUX_ONLY, f"{patch} changes SDL3 for Windows too: bro_windows.py's SDL3 has "
                                                    "to be built with it")


SDL_SOURCE = "int SDL_GetVersion(void) { return 3005000; }\n"
GAME_CMAKE = """cmake_minimum_required(VERSION 3.20)
project(tiny C)
include("{module}")
xplat_find_sdl3(TINY)
add_executable(tiny main.c)
target_link_libraries(tiny PRIVATE xplat::sdl3)
"""
GAME_SOURCE = "#include <SDL3/SDL.h>\nint main(void) { return SDL_GetVersion() == 3005000 ? 0 : 1; }\n"
PACKAGE = """add_library(SDL3::SDL3-{kind} {KIND} IMPORTED)
set_target_properties(SDL3::SDL3-{kind} PROPERTIES IMPORTED_LOCATION "${{CMAKE_CURRENT_LIST_DIR}}/../../{file}"
                      INTERFACE_INCLUDE_DIRECTORIES "${{CMAKE_CURRENT_LIST_DIR}}/../../../include")
"""


@unittest.skipUnless(shutil.which("cmake") and shutil.which("cc") and shutil.which("ar") and not common.IS_WINDOWS,
                     "no CMake or no C compiler on this PC")
class TheGamesCMake(unittest.TestCase):
    """xplat_find_sdl3 in a program of its own, on a PC that also has an SDL3 installed ("system")."""

    def setUp(self):
        self.root = Path(tempfile.mkdtemp(prefix="find sdl3 "))
        self.addCleanup(shutil.rmtree, self.root, ignore_errors=True)
        self.game = self.root / "game"
        write(self.game / "CMakeLists.txt", GAME_CMAKE.format(module=MODULE.as_posix()))
        write(self.game / "main.c", GAME_SOURCE)
        self.sdk = self.install("work/rexglue-sdk/out/install/linux-amd64", with_rexglue=True)
        self.system = self.install("system")

    def install(self, folder: str, kind: str = "static", with_rexglue: bool = False) -> Path:
        """An installed SDL3; returns the folder of its CMake package."""
        root = self.root / folder
        write(root / "include" / "SDL3" / "SDL.h", "int SDL_GetVersion(void);\n")
        source = write(root / "lib" / "sdl.c", SDL_SOURCE)
        library = root / "lib" / ("libSDL3.a" if kind == "static" else "libSDL3.so")
        if kind == "static":
            self.command("cc", "-c", source, "-o", source.with_suffix(".o"))
            self.command("ar", "rcs", library, source.with_suffix(".o"))
        else:
            self.command("cc", "-shared", "-fPIC", source, "-o", library)
        package = root / "lib" / "cmake" / "SDL3"
        write(package / "SDL3Config.cmake", PACKAGE.format(kind=kind, KIND=kind.upper(), file=library.name))
        if with_rexglue:
            write(root / "lib" / "cmake" / "rexglue" / "rexglueConfig.cmake")
        return package

    @staticmethod
    def command(*words, **options):
        return subprocess.run([str(word) for word in words], stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                              text=True, timeout=120, check=options.pop("check", True), **options)

    def configure(self, *arguments: str):
        """Configures the game where CMake could find the system's SDL3 by itself, if it were asked to."""
        environment = dict(os.environ, CMAKE_PREFIX_PATH=str(self.root / "system"), SDL3_DIR=str(self.system))
        return self.command("cmake", "-S", self.game, "-B", self.root / "build", *arguments, env=environment,
                            check=False)

    def assert_runs(self, *arguments: str):
        configured = self.configure(*arguments)
        self.assertEqual(configured.returncode, 0, configured.stdout)
        built = self.command("cmake", "--build", self.root / "build", check=False)
        self.assertEqual(built.returncode, 0, built.stdout)
        self.assertEqual(self.command(self.root / "build" / "tiny", check=False).returncode, 0)
        return configured.stdout

    def assert_stops(self, words: str, *arguments: str):
        """Configuring ends with `words` and says what to pass."""
        configured = self.configure(*arguments)
        said = " ".join(configured.stdout.split())
        self.assertNotEqual(configured.returncode, 0, said)
        for part in (words, "-DSDL3_DIR=<work folder>/rexglue-sdk/out/install/linux-amd64/lib/cmake/SDL3",
                     "-DTINY_SDL3_LIBRARY=", "An SDL3 installed on this PC isn't used"):
            self.assertIn(part, said)

    def test_the_sdks_is_linked(self):
        said = self.assert_runs(f"-DSDL3_DIR={self.sdk}")
        self.assertIn(f"the ReXGlue SDK's ({self.sdk})", said)

    def test_the_header_folder_and_the_library(self):
        installed = self.sdk.parents[2]
        self.assert_runs(f"-DTINY_SDL3_INCLUDE_DIR={installed / 'include'}",
                         f"-DTINY_SDL3_LIBRARY={installed / 'lib' / 'libSDL3.a'}")

    def test_without_it_the_systems_is_not_taken(self):
        self.assert_stops("No SDL3 was given to this build.")

    def test_the_systems_is_refused_when_passed_too(self):
        self.assert_stops("isn't the ReXGlue SDK's", f"-DSDL3_DIR={self.system}")

    def test_a_folder_without_it(self):
        self.assert_stops("There is no SDL3Config.cmake in", f"-DSDL3_DIR={self.root / 'nowhere'}")

    def test_a_shared_library_is_refused(self):
        shared = self.install("shared/out/install/linux-amd64", kind="shared", with_rexglue=True)
        self.assert_stops("has no static library", f"-DSDL3_DIR={shared}")
        installed = shared.parents[2]
        self.assert_stops("isn't a static library", f"-DTINY_SDL3_INCLUDE_DIR={installed / 'include'}",
                          f"-DTINY_SDL3_LIBRARY={installed / 'lib' / 'libSDL3.so'}")

    def test_half_a_pair_or_a_missing_file(self):
        installed = self.sdk.parents[2]
        include, library = installed / "include", installed / "lib" / "libSDL3.a"
        for words, arguments in (
                ("belong together, and one is missing", [f"-DTINY_SDL3_LIBRARY={library}"]),
                ("There is no SDL3/SDL.h in", [f"-DTINY_SDL3_INCLUDE_DIR={self.root}",
                                               f"-DTINY_SDL3_LIBRARY={library}"]),
                ("(TINY_SDL3_LIBRARY).", [f"-DTINY_SDL3_INCLUDE_DIR={include}",
                                          f"-DTINY_SDL3_LIBRARY={self.root / 'libSDL3.a'}"])):
            with self.subTest(words):
                shutil.rmtree(self.root / "build", ignore_errors=True)
                self.assert_stops(words, *arguments)

    def test_both_games_ask_for_it_this_way(self):
        for game, prefix in (("bro", "BRO"), ("fh", "FH")):
            text = (PROJECT / game / "CMakeLists.txt").read_text(encoding="utf-8")
            self.assertIn(f"xplat_find_sdl3({prefix})", text)
            self.assertNotIn("find_package(SDL3", text)


if __name__ == "__main__":
    unittest.main()
