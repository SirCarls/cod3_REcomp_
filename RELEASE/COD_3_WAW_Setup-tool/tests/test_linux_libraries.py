"""[missing-deps] 2026-12-23 (owner "check for missing dep"): the development libraries a Linux build looks for
(c3w/linux_libraries.py). libudev was in no package list and no check, so SDL was built without its drivers for
PlayStation and Nintendo controllers and nothing said so. Nothing is installed, configured or compiled here: the
commands are only recorded.

    python -m unittest discover -s COD_3_WAW_Setup-tool/tests
"""
import sys
import tempfile
import threading
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from c3w import deps, pc_check, pipeline, sdk_builds  # noqa: E402
from c3w.common import Log, Runner, SetupError  # noqa: E402
from c3w.linux_libraries import LINUX_LIBRARIES, VULKAN_HEADERS  # noqa: E402
from c3w.pipeline import BuildOptions, Pipeline  # noqa: E402


class LinuxLibraryTests(unittest.TestCase):
    def setUp(self):
        for patch in (mock.patch.object(deps, "IS_LINUX", True), mock.patch.object(deps, "IS_WINDOWS", False),
                      mock.patch.object(pc_check.common, "IS_LINUX", True),
                      mock.patch.object(pc_check.common, "IS_WINDOWS", False),
                      mock.patch.object(deps, "_linux_package_manager", lambda: "apt")):
            patch.start()
            self.addCleanup(patch.stop)
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)

    def test_every_library_is_in_each_package_managers_list(self):
        for pm, spec in deps.LINUX_PACKAGES.items():
            for library in (*LINUX_LIBRARIES.all, VULKAN_HEADERS):
                self.assertTrue(library.package(pm), f"{library.module} has no package for {pm}")
                self.assertIn(library.package(pm), spec["libs"], f"{pm}: {library.module}")

    def test_what_sdl_stops_or_leaves_drivers_out_without_is_needed(self):
        needed = {lib.module for lib in LINUX_LIBRARIES.all if lib.needed}
        # SDL's configure stops without the X extensions; without libudev it builds no HIDAPI controller drivers.
        self.assertLessEqual({"libudev", "xtst", "xscrnsaver", "xrandr", "xi"}, needed)

    def test_the_message_names_the_library_and_its_package(self):
        tc = deps.Toolchain(missing_libs=["libudev", "pkg-config"])
        self.assertIn("development libraries: libudev (package libudev-dev), pkg-config", tc.problems())
        with mock.patch.object(deps, "_linux_package_manager", lambda: None):
            self.assertIn("development libraries: libudev, pkg-config", tc.problems())
        notes = [n for n in pc_check.tool_notes(tc) if n.title.startswith("Development libraries")]
        self.assertEqual(notes[0].title, "Development libraries: libudev (package libudev-dev), pkg-config")

    def test_an_optional_library_is_named_and_stops_nothing(self):
        tc = deps.Toolchain(missing_optional=["libdecor-0"])
        self.assertFalse(any("libdecor" in p for p in tc.problems()))
        line, = tc.optional_library_notes()
        self.assertIn("libdecor-0 (package libdecor-0-dev) isn't installed", line)
        self.assertIn("title bar", line)
        note, = [n for n in pc_check.tool_notes(tc) if n.title == "Optional library"]
        self.assertEqual((note.level, note.detail), (pc_check.WARN, line))
        rows = {name: (found, detail) for name, found, detail in tc.rows()}
        self.assertEqual(rows["Development libraries"],
                         (True, "all there; optional, not installed: libdecor-0 (package libdecor-0-dev)"))

    def test_detect_sorts_what_is_missing(self):
        with mock.patch.object(deps, "_pkgconfig_missing", lambda runner, env: ["libudev", "libdecor-0"]), \
                mock.patch.object(deps, "find_cargo", lambda tools_dir=None: None), \
                mock.patch.object(deps, "_find_linux_compiler", lambda tc, path, runner: None), \
                mock.patch.object(deps, "_which", lambda *a, **k: None):
            tc = deps.detect(self.root / "tools", Runner(Log(sinks=[]), threading.Event()))
        self.assertEqual((tc.missing_libs, tc.missing_optional), (["libudev"], ["libdecor-0"]))
        self.assertNotIn("libudev", tc.libraries_present())
        self.assertNotIn("libdecor-0", tc.libraries_present())
        self.assertIn("gtk+-3.0", tc.libraries_present())

    def pipe(self, tc) -> Pipeline:
        o = BuildOptions(output_dir=str(self.root / "out"), work_dir=str(self.root / "work"))
        with mock.patch.object(pipeline, "IS_LINUX", True), mock.patch.object(pipeline, "IS_WINDOWS", False):
            p = Pipeline(o, Log(sinks=[]), threading.Event())
        p.tc = tc
        return p

    def test_the_sdk_is_made_again_once_a_library_is_there(self):
        before = self.pipe(deps.Toolchain(missing_libs=["libudev"]))._sdk_stamp_data(sdk_builds.FOR_LINUX)
        after = self.pipe(deps.Toolchain())._sdk_stamp_data(sdk_builds.FOR_LINUX)
        self.assertNotEqual(before, after)
        self.assertIn("libudev", after["libraries"])

    def test_the_sdk_is_configured_afresh(self):
        # CMake keeps a header it didn't find (libudev.h) as not found until its cache is thrown away.
        p = self.pipe(deps.Toolchain(cmake=Path("cmake"), cc=Path("clang"), cxx=Path("clang++")))
        commands = []
        p.runner = SimpleNamespace(run=lambda cmd, **kw: commands.append([str(c) for c in cmd]) or 0)
        p._configure_linux_sdk(sdk_builds.FOR_LINUX.build_folder(p.sdk_src))
        self.assertIn("--fresh", commands[0])

    def test_a_build_names_missing_vulkan_headers_before_the_sdk(self):
        tc = deps.Toolchain(glslc=Path("/usr/bin/glslc"))
        p = self.pipe(tc)
        p.o.install_deps = False
        with mock.patch.object(pipeline, "IS_LINUX", True), mock.patch.object(pipeline, "IS_WINDOWS", False), \
                mock.patch.object(deps, "ensure", lambda *a, **k: tc), \
                mock.patch.object(p, "_glslc_names", lambda: ("NGL_VK_GLSLC",)):
            with self.assertRaises(SetupError) as error:
                p.dependencies()
        self.assertIn("the Vulkan headers (package libvulkan-dev)", str(error.exception))


if __name__ == "__main__":
    unittest.main()
