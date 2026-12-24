"""The project folder is portable (docs/PORTABLE.md): it works after a move, and what the setup tool downloads and
caches stays inside it.

    python -m unittest discover -s COD_3_WAW_Setup-tool/tests
"""
from __future__ import annotations

import hashlib
import io
import os
import sys
import tempfile
import threading
import unittest
import zipfile
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from c3w import common, cross, deps, profiles, rippers  # noqa: E402
from c3w.common import Cancelled, Install, Log, SetupError  # noqa: E402
from c3w import project_paths  # noqa: E402
from c3w.game_kit import LinuxKit, WindowsKit  # noqa: E402
from c3w.project_paths import BuildCaches, ProjectPaths  # noqa: E402

KEYS = ("work_dir", "cod3_source", "waw_map_packs")


class TemporaryFolder(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory(prefix="c3w portable ")   # with spaces, as the owner's folder has
        self.addCleanup(temporary.cleanup)
        self.folder = Path(temporary.name).resolve()


class ProjectPathsTests(TemporaryFolder):
    def test_a_moved_project_finds_its_own_folders(self):
        old, new = self.folder / "old place", self.folder / "new place"
        elsewhere = str(self.folder / "discs" / "cod3.iso")
        saved = ProjectPaths(old).for_saving(
            {"work_dir": str(old / "work"), "cod3_source": elsewhere, "jobs": 4,
             "waw_map_packs": [str(old / "input" / "pack 1.zip"), elsewhere]}, KEYS)
        self.assertEqual(saved["work_dir"], "work")
        self.assertEqual(saved["waw_map_packs"], ["input/pack 1.zip", elsewhere])
        loaded = ProjectPaths(new).after_loading(saved, KEYS)
        self.assertEqual(Path(loaded["work_dir"]), new / "work")
        self.assertEqual(Path(loaded["waw_map_packs"][0]), new / "input" / "pack 1.zip")
        self.assertEqual(loaded["cod3_source"], elsewhere)
        self.assertEqual(loaded["jobs"], 4)

    def test_settings_saved_before_keep_working(self):
        before = {"work_dir": str(self.folder / "work"), "cod3_source": "", "waw_map_packs": []}
        self.assertEqual(ProjectPaths(self.folder).after_loading(before, KEYS), before)

    def test_values_that_are_no_paths_are_left_alone(self):
        odd = {"work_dir": None, "cod3_source": 5, "waw_map_packs": [None, "../outside"]}
        paths = ProjectPaths(self.folder)
        self.assertEqual(paths.for_saving(odd, KEYS), odd)
        self.assertEqual(paths.after_loading(odd, KEYS), odd)

    @unittest.skipIf(common.IS_WINDOWS, "links need admin rights on Windows")
    def test_a_link_in_the_input_folder_belongs_to_the_project(self):
        project, disc = self.folder / "project", self.folder / "drive" / "cod3.iso"
        (project / "input").mkdir(parents=True)
        disc.parent.mkdir()
        disc.write_bytes(b"iso")
        (project / "input" / "cod3.iso").symlink_to(disc)
        self.assertEqual(ProjectPaths(project).relative(str(project / "input" / "cod3.iso")), "input/cod3.iso")
        self.assertIsNone(ProjectPaths(project).relative(str(project / ".." / "drive" / "cod3.iso")))

    def test_a_profile_moves_with_the_project(self):
        old, new = self.folder / "old", self.folder / "new"
        with mock.patch.object(common, "project_dir", lambda: old):
            profiles.save_profile(self.folder, "mine", {"work_dir": str(old / "work")})
        with mock.patch.object(common, "project_dir", lambda: new):
            self.assertEqual(Path(profiles.load_profile(self.folder, "mine")["work_dir"]), new / "work")


class CacheTests(TemporaryFolder):
    def setUp(self):
        super().setUp()
        nothing_chosen = mock.patch.dict(project_paths.CHOSEN_BY_USER, clear=True)
        nothing_chosen.start()
        self.addCleanup(nothing_chosen.stop)

    def test_a_cache_folder_the_user_chose_stays(self):
        project_paths.CHOSEN_BY_USER["CARGO_HOME"] = "/company/cargo"
        with mock.patch.dict("os.environ"):
            BuildCaches(self.folder).use()
            self.assertEqual(os.environ["CARGO_HOME"], "/company/cargo")
            self.assertEqual(os.environ["PIP_CACHE_DIR"], str(self.folder / "caches" / "pip"))

    def test_every_cache_is_in_the_tools_folder(self):
        for name, value in BuildCaches(self.folder).environment().items():
            self.assertTrue(common.is_within(Path(value), self.folder), f"{name}={value}")

    def test_detect_gives_the_build_the_caches(self):
        with mock.patch.dict("os.environ"), mock.patch.object(deps, "_which", lambda *a, **k: None), \
                mock.patch.object(deps, "_pkgconfig_missing", lambda *a: []):
            tc = deps.detect(self.folder, mock.Mock(capture=lambda *a, **k: (1, "")))
        self.assertEqual(tc.env["CARGO_HOME"], str(self.folder / "rust" / "cargo"))
        self.assertEqual(tc.env["CCACHE_DIR"], str(self.folder / "caches" / "ccache"))


class RustTests(TemporaryFolder):
    def tool_chain(self, **changes) -> deps.Toolchain:
        return deps.Toolchain(cargo=Path("/usr/bin/cargo"), rust_version=deps.MIN_RUST, **changes)

    def test_when_the_project_needs_its_own_rust(self):
        self.assertFalse(self.tool_chain().needs_own_rust())
        self.assertTrue(self.tool_chain().needs_own_rust(windows_exe=True))
        self.assertFalse(self.tool_chain(rust_windows_target=True).needs_own_rust(windows_exe=True))
        self.assertFalse(self.tool_chain(rust_is_ours=True).needs_own_rust(windows_exe=True))
        self.assertTrue(deps.Toolchain().needs_own_rust())

    def test_downloaded_libraries_alone_are_no_rust(self):
        (deps.rust_dir(self.folder) / "cargo" / "registry").mkdir(parents=True)
        self.assertFalse(deps.has_own_rust(self.folder))

    def test_the_pcs_rust_gets_no_windows_target(self):
        runner = mock.Mock(capture=lambda *a, **k: (0, str(self.folder)))
        with self.assertRaisesRegex(SetupError, "its own Rust"):
            rippers.build_windows_rip(self.folder, self.folder, Path("/usr/bin/cargo"), Path("gcc"), 1, runner, Log())
        runner.run.assert_not_called()

    def test_installing_rust_leaves_the_pcs_alone(self):
        commands = []
        runner = mock.Mock(run=lambda cmd, **k: commands.append(([str(c) for c in cmd], k.get("env") or {})))
        init = self.folder / "rustup-init"
        init.write_bytes(b"")
        with mock.patch.dict("os.environ"), mock.patch.object(deps, "download", lambda *a, **k: init), \
                mock.patch.object(deps, "_published_sha256", lambda *a: "0" * 64), \
                mock.patch.object(deps, "_which", lambda *a, **k: Path("/usr/bin/rustup")), \
                mock.patch.object(deps.APPROVAL, "require", lambda *a: None):
            deps.install_rust(self.folder, runner, Log(), threading.Event())
        self.assertEqual([command[0] for command, _ in commands], [str(init)])
        self.assertEqual(commands[0][1]["RUSTUP_HOME"], str(self.folder / "rust" / "rustup"))
        self.assertIn("--no-modify-path", commands[0][0])

    def test_windows_gets_the_rust_that_brings_its_own_linker(self):
        commands = []
        runner = mock.Mock(run=lambda cmd, **k: commands.append([str(c) for c in cmd]))
        with mock.patch.dict("os.environ"), mock.patch.object(deps, "download", lambda *a, **k: Path("rustup-init.exe")), \
                mock.patch.object(deps, "_published_sha256", lambda *a: "0" * 64), \
                mock.patch.object(deps, "IS_WINDOWS", True), \
                mock.patch.object(deps.APPROVAL, "require", lambda *a: None):
            deps.install_rust(self.folder, runner, Log(), threading.Event())
        self.assertEqual(commands[0][commands[0].index("--default-host") + 1], "x86_64-pc-windows-gnu")
        self.assertIn("--no-modify-path", commands[0])   # neither PATH nor the registry


class DownloadTests(TemporaryFolder):
    def download(self, answer, cancel=None):
        target = self.folder / "a tool.zip"
        with mock.patch.object(common.urllib.request, "urlopen", lambda *a, **k: answer):
            common.download("https://example.org/tool.zip", target, Log(), cancel or threading.Event(),
                            approval=self.approved())
        return target

    def approved(self) -> Install:
        common.APPROVAL._approved.add("portable-test")
        self.addCleanup(common.APPROVAL._approved.discard, "portable-test")
        return Install("portable-test", "a tool", "", "", "")

    @staticmethod
    def answer(data: bytes, length=None):
        reply = io.BytesIO(data)
        reply.headers = {"Content-Length": str(len(data) if length is None else length)}
        return reply

    def test_a_finished_download_is_the_only_file(self):
        self.assertEqual(self.download(self.answer(b"tool")).read_bytes(), b"tool")
        self.assertEqual([p.name for p in self.folder.iterdir()], ["a tool.zip"])

    def test_a_cancelled_download_leaves_nothing(self):
        cancel = threading.Event()
        cancel.set()
        with self.assertRaises(Cancelled):
            self.download(self.answer(b"tool"), cancel)
        self.assertEqual(list(self.folder.iterdir()), [])

    def test_a_cut_off_download_leaves_nothing(self):
        with self.assertRaises(SetupError):
            self.download(self.answer(b"tool", length=99))
        self.assertEqual(list(self.folder.iterdir()), [])

    def test_the_build_ubuntu_is_announced_where_it_is_kept(self):
        """Windows: the Ubuntu a Linux build is made in is kept in <work>/wsl. That folder is the one the user is
        asked about, not one beside the downloads."""
        store = self.folder / "work" / "wsl"
        asked = []

        def fake_download(url, target, log, cancel, sha256=None, approval=None):
            asked.append(approval)
            return target

        with mock.patch.object(deps, "published_sha256_in_list", lambda *found: "0" * 64), \
                mock.patch.object(deps, "download", fake_download):
            deps.fetch_wsl_image(self.folder / "work" / "tools" / "downloads", store, Log(), threading.Event())
        self.assertEqual(asked[0].where, str(store))
        self.assertEqual(asked[0].where, deps.wsl_install(self.folder / "work").where)   # what the plan showed


class UnpackTests(TemporaryFolder):
    def fetch(self, files: dict, checksum: str = "") -> Path:
        archive = self.folder / "tool.zip"
        with zipfile.ZipFile(archive, "w") as z:
            for name, text in files.items():
                z.writestr(name, text)
        checksum = hashlib.sha256(archive.read_bytes()).hexdigest()
        with mock.patch.dict(deps.PORTABLE, {"tool": ("https://example.org/tool.zip", "bin", checksum)}), \
                mock.patch.object(deps, "download", lambda *a, **k: archive):
            return deps.fetch_portable("tool", self.folder / "tools", mock.Mock(), Log(), threading.Event())

    def test_a_new_version_replaces_the_old_one(self):
        self.fetch({"bin/tool": "1", "bin/old library": "1"})
        self.assertEqual([p.name for p in self.fetch({"bin/tool": "2"}).iterdir()], ["tool"])

    def test_an_archive_without_its_programs_is_an_error(self):
        with self.assertRaisesRegex(SetupError, "didn't contain bin/"):
            self.fetch({"readme.txt": "nothing here"})


@unittest.skipIf(common.IS_WINDOWS, "symbolic links")
class DeadLinkTests(TemporaryFolder):
    def test_only_links_to_folders_that_are_gone_are_removed(self):
        cache, project = self.folder / "cache", self.folder / "my project"
        cache.mkdir()
        (cache / "project-00000000-link").symlink_to(self.folder / "gone")
        (cache / "project-11111111-link").symlink_to(self.folder)
        (cache / "project-notes-link").symlink_to(self.folder / "gone")
        (cache / "project-22222222-link").mkdir()
        with tempfile.TemporaryDirectory(prefix="c3wplain") as plain:
            (Path(plain) / "cache").symlink_to(cache)   # a plain path, which the links need
            with mock.patch.object(common, "cache_dir", lambda: Path(plain) / "cache"):
                link = common.alias_path(project, "project-33333333")
                self.assertTrue(os.path.samefile(link, project))
        self.assertEqual({p.name for p in cache.iterdir()},
                         {f"project-{n}-link" for n in ("11111111", "notes", "22222222", "33333333")})


class SdkInstallTests(unittest.TestCase):
    """SDK patch 0369: installing the SDK writes no entry in the user's CMake package registry (a file in the home
    folder on Linux and macOS, a value in the registry on Windows) unless that is asked for."""
    TOOL = Path(__file__).resolve().parent.parent
    PATCH = TOOL / "patches" / "0369-no-user-package-registry.patch"

    def test_the_registration_is_off_unless_asked_for(self):
        lines = self.PATCH.read_text(encoding="utf-8").split("diff --git", 1)[1].splitlines()
        removed = [line for line in lines if line.startswith("-") and not line.startswith("---")]
        self.assertEqual(removed, [], "upstream's own lines stay as they are")
        self.assertIn('+option(REXGLUE_REGISTER_PACKAGE "Register the install prefix in the CMake User Package '
                      'Registry" OFF)', lines)
        opens = lines.index("+if(REXGLUE_REGISTER_PACKAGE)")   # right above the install step that writes the entry
        self.assertEqual(lines[opens + 1], " install(CODE [[")
        self.assertEqual(lines[-2:], [" ]])", "+endif()"])

    def test_no_build_asks_for_it_and_the_sdk_is_found_without_the_registry(self):
        # Every game is configured with its kit's arguments (c3w/game_kit.py), the Windows SDK with cross.py's.
        off = "-DCMAKE_FIND_USE_PACKAGE_REGISTRY=OFF"
        here = Path("somewhere")
        for kit in (LinuxKit(here, here, here), WindowsKit(here, here, here, here)):
            self.assertIn(off, kit.configure_args(), kit.label)
        self.assertIn(off, cross.sdk_configure_args(here, here))
        for source in (self.TOOL / "c3w").glob("*.py"):
            self.assertNotIn("REXGLUE_REGISTER_PACKAGE", source.read_text("utf-8"), source.name)


if __name__ == "__main__":
    unittest.main()
