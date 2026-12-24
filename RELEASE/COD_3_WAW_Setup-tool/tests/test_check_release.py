"""[acct2-main] 2026-11-27 Tests for tools/check_release.py: a release has everything it needs to build.

Each test builds a small made-up release and checks what the dependency check says about it. The first case is
the one that reached players in 2.55.1: a CMake file reading a file the release didn't carry.

    python -m unittest discover -s COD_3_WAW_Setup-tool/tests
"""
import importlib.util
import json
import sys
import tempfile
import unittest
from pathlib import Path

PROJECT = Path(__file__).resolve().parents[2]
SCRIPT = PROJECT / "tools" / "check_release.py"


def load_check_release():
    spec = importlib.util.spec_from_file_location("check_release_under_test", SCRIPT)
    module = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = module  # its dataclasses look themselves up here
    spec.loader.exec_module(module)
    return module


@unittest.skipUnless(SCRIPT.is_file(), "tools/check_release.py is not next to the setup tool")
class CheckReleaseTest(unittest.TestCase):
    def setUp(self):
        self.cr = load_check_release()
        self._tmp = tempfile.TemporaryDirectory()
        self.root = Path(self._tmp.name)

    def tearDown(self):
        self._tmp.cleanup()

    def write(self, rel, text="made-up file\n"):
        path = self.root / rel
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding="utf-8")

    def run_check(self):
        tree = self.cr.folder_tree(self.root)
        return self.cr.check(tree, None)

    def assertNamesMissing(self, report, name):
        self.assertTrue(any(name in e for e in report.errors), f"expected an error naming {name}: {report.errors}")

    def test_cmake_reading_a_file_the_release_lacks(self):
        self.write("COD_3_WAW_Setup-tool/recomp/CMakeLists.txt",
                   'file(READ "${CMAKE_CURRENT_SOURCE_DIR}/menus/pause_options.toml" MENU)\n'
                   'add_executable(game src/main.cpp)\n')
        self.write("COD_3_WAW_Setup-tool/recomp/src/main.cpp", "int main() { return 0; }\n")
        report = self.run_check()
        self.assertNamesMissing(report, "pause_options.toml")
        self.write("COD_3_WAW_Setup-tool/recomp/menus/pause_options.toml", "[menu]\n")
        self.assertEqual(self.run_check().errors, [])

    def test_windows_only_include_is_checked_too(self):
        self.write("COD_3_WAW_Setup-tool/recomp/src/main.cpp", '#ifdef _WIN32\n#include "win/app_icon.h"\n#endif\nint main() {}\n')
        self.assertNamesMissing(self.run_check(), "win/app_icon.h")

    def test_optional_test_and_made_files_are_fine(self):
        self.write("COD_3_WAW_Setup-tool/recomp/src/a.cpp",
                   '#if __has_include("renderdoc_app.h")\n#include "renderdoc_app.h"\n#endif\n'
                   '#if defined(NGL_CAMO_TEST)\n#include "camo_stubs.h"\n#endif\n'
                   '#include "generated/default/cod3_init.h"\n'
                   '#include "menus_data.inc"\n#include "mesh.frag.inc"\n')
        self.write("COD_3_WAW_Setup-tool/recomp/src/menus_data.inc.in", "@MENUS@\n")
        self.write("ngl_vk/shaders/mesh.frag", "void main() {}\n")
        self.assertEqual(self.run_check().errors, [])

    def test_the_sdks_own_cmake_packages_are_fine(self):
        self.write("xplat/cmake/XplatSdl3.cmake",
                   'if(NOT EXISTS "${package_dir}/SDL3Config.cmake")\n    return()\nendif()\n'
                   'if(NOT EXISTS "${package_dir}/../rexglue/rexglueConfig.cmake")\n    return()\nendif()\n')
        self.assertEqual(self.run_check().errors, [])
        self.write("xplat/cmake/XplatSdl3.cmake", 'include("${package_dir}/OtherConfig.cmake")\n')
        self.assertNamesMissing(self.run_check(), "OtherConfig.cmake")

    def test_setup_tool_import_of_a_missing_module(self):
        self.write("COD_3_WAW_Setup-tool/c3w/__init__.py", "")
        self.write("COD_3_WAW_Setup-tool/c3w/deps.py", "PINS = {}\n")
        self.write("COD_3_WAW_Setup-tool/c3w/pipeline.py", "from . import deps\nfrom c3w import native_args\nimport json\n"
                                            "try:\n    import c3w.optional_extra\nexcept ImportError:\n    pass\n")
        report = self.run_check()
        self.assertNamesMissing(report, "native_args.py")
        self.assertFalse(any("optional_extra" in e for e in report.errors))
        self.assertFalse(any("json" in e for e in report.errors))

    LIST = "COD_3_WAW_Setup-tool/data/dependencies.json"

    def write_list(self, **changes):
        """A made-up list of downloads: one program and one source, both as they should be, then the changes."""
        file = {"name": "ninja.zip", "size": 10, "sha256": "a" * 64}
        program = {"version": "1.12.1", "places": ["https://example.org/v{version}/{name}"],
                   "files": {"linux x86_64": dict(file), "windows x86_64": dict(file)}}
        source = {"commit": "b" * 40, "places": ["https://example.org/project.git"]}
        data = {"sites": {"example.org": {}}, "programs": {"ninja": {**program, **changes.get("program", {})}},
                "sources": {"project": {**source, **changes.get("source", {})}}, "sdk_parts": {}}
        self.write(self.LIST, json.dumps(data))

    def test_a_pinned_list_passes(self):
        self.write_list()
        report = self.run_check()
        self.assertEqual((report.errors, report.warnings), ([], []))

    def test_unpinned_downloads(self):
        for change, said in (
                ({"program": {"version": "newest"}}, "which is no version"),
                ({"program": {"places": ["https://example.org/ninja/{name}"]}}, "names no version"),
                ({"program": {"places": ["https://example.org/v{version}/latest/{name}"]}}, "can change under"),
                ({"program": {"places": ["https://example.org/v{version}/dev-latest/{name}"]}}, "can change under"),
                ({"program": {"current_release": "https://example.org/latest/n"}}, "who its maker is"),
                ({"program": {"places": ["http://example.org/v{version}/{name}"]}}, "no plain https"),
                ({"program": {"places": ["https://elsewhere.net/v{version}/{name}"]}}, "who runs elsewhere.net"),
                ({"program": {"files": {"any": {"name": "n", "size": 1, "sha256": ""}}}}, "no SHA-256"),
                ({"source": {"commit": "main"}}, "no full commit id"),
                ({"source": {"places": []}}, "no place to come from")):
            with self.subTest(said):
                self.write_list(**change)
                self.assertNamesMissing(self.run_check(), said)

    def test_a_download_in_the_code_instead_of_the_list(self):
        self.write("COD_3_WAW_Setup-tool/c3w/deps.py", 'NINJA = ("https://example.org/v1.12.1/"\n         "ninja.zip")\n')
        self.assertNamesMissing(self.run_check(), "https://example.org/v1.12.1/ninja.zip")

    def test_the_list_itself_is_needed(self):
        self.write("COD_3_WAW_Setup-tool/c3w/dependency_table.py", "")
        self.assertNamesMissing(self.run_check(), self.LIST)

    def test_program_for_one_platform_only(self):
        self.write_list(program={"files": {"linux x86_64": {"name": "n", "size": 1, "sha256": "a" * 64}}})
        report = self.run_check()
        self.assertTrue(any("ninja is there for linux and not for windows" in w for w in report.warnings),
                        report.warnings)

    def test_patch_numbers_used_twice(self):
        self.write("COD_3_WAW_Setup-tool/patches/0044-hdr.patch")
        self.write("COD_3_WAW_Setup-tool/patches/0044-other.patch")
        self.assertNamesMissing(self.run_check(), "patch number 0044")

    def test_only_release_content_and_no_programs(self):
        self.write("HANDOFF.md", "private notes\n")
        self.write(".claude/settings.local.json", "{}\n")
        (self.root / "tools").mkdir(exist_ok=True)
        (self.root / "tools" / "rip").write_bytes(b"\x7fELF" + b"\0" * 60)
        self.write("README.md", "# readme\n")
        report = self.run_check()
        for name in ("HANDOFF.md", ".claude/settings.local.json", "tools/rip"):
            self.assertNamesMissing(report, name)
        self.assertFalse(any(e.startswith("README.md") for e in report.errors), report.errors)

    def test_private_text(self):
        # Built from pieces so this file passes the same check.
        gpu, strong = "RT" + "X 3080", "fu" + "cked"
        self.write("docs/a.md", f"measured on an {gpu}\n\"menu is {strong}\"\nthe [broken] menu\n")
        self.write("dev/release/private_words.txt", "# made up\nsecret-drive\n")
        self.write("docs/b.md", "copied from Secret-Drive/x\n")
        old_root = self.cr.ROOT
        self.cr.ROOT = self.root
        try:
            report = self.run_check()
        finally:
            self.cr.ROOT = old_root
        self.assertNamesMissing(report, "docs/a.md:1: names a graphics card")
        self.assertNamesMissing(report, "docs/a.md:2: strong language")
        self.assertFalse(any("docs/a.md:3" in e for e in report.errors), report.errors)
        self.assertNamesMissing(report, "docs/b.md:1: a private word")

    def test_stale_copy_against_the_project(self):
        project_dir = tempfile.TemporaryDirectory()
        self.addCleanup(project_dir.cleanup)
        proj = Path(project_dir.name)
        (proj / "docs").mkdir()
        (proj / "docs" / "a.txt").write_text("new\n", encoding="utf-8")
        (proj / "docs" / "b.txt").write_text("only in the project\n", encoding="utf-8")
        self.write("docs/a.txt", "old\n")
        report = self.cr.check(self.cr.folder_tree(self.root), self.cr.folder_tree(proj))
        self.assertTrue(any("docs/a.txt: STALE" in w for w in report.warnings), report.warnings)
        self.assertTrue(any("docs/b.txt" in n for n in report.notes), report.notes)


if __name__ == "__main__":
    unittest.main()
