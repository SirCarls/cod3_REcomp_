"""Tests for "Check this PC" on Windows and Linux (detection and the table it
shows), Wine, and the setup scripts. Windows is simulated: nothing is
installed or run.

    python -m unittest discover -s COD_3_WAW_Setup-tool/tests
"""
import subprocess
import sys
import tempfile
import threading
import unittest
from pathlib import Path
from unittest import mock

TOOL = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(TOOL))

from c3w import common, deps  # noqa: E402
from c3w.common import Log, Runner  # noqa: E402


def windows(**extra):
    """Patches that make deps behave as on Windows (nothing found)."""
    patches = [mock.patch.object(deps, "IS_WINDOWS", True), mock.patch.object(deps, "IS_LINUX", False),
               mock.patch.object(deps, "refresh_windows_path", lambda: None),
               mock.patch.object(deps, "_windows_extra_dirs", lambda: []),
               mock.patch.object(deps, "_which", lambda names, extra, env_path=None: None),
               mock.patch.object(deps, "find_cargo", lambda tools_dir=None: None),
               mock.patch.object(deps.shutil, "which", lambda *a, **k: None)]
    patches += [mock.patch.object(*p) for p in extra.get("more", [])]
    return patches


class CheckThisPcTests(unittest.TestCase):
    def run_patched(self, patches, func):
        for p in patches:
            p.start()
        try:
            return func()
        finally:
            for p in reversed(patches):
                p.stop()

    def test_detect_on_windows_with_nothing_installed(self):
        with tempfile.TemporaryDirectory() as tmp:
            tc = self.run_patched(windows(), lambda: deps.detect(Path(tmp), Runner(Log(sinks=[]),
                                                                                    threading.Event())))
            rows = self.run_patched(windows(), tc.rows)
            problems = self.run_patched(windows(), lambda: tc.problems(recomp=True))
        names = [r[0] for r in rows]
        self.assertIn("C++ compiler", names)
        self.assertNotIn("Development libraries", names)   # Linux only
        self.assertTrue(all(not found for name, found, _ in rows if "optional" not in name))
        self.assertIn("llvm-mingw (the C++ compiler)", problems)
        self.assertFalse(any("Visual Studio" in text for text in [*names, *problems]))

    def test_rows_on_linux(self):
        tc = deps.Toolchain(cargo=Path("/usr/bin/cargo"), rust_version=(1, 90))
        with mock.patch.object(deps, "IS_WINDOWS", False), mock.patch.object(deps, "IS_LINUX", True):
            rows = tc.rows()
            summary = tc.summary()
        self.assertEqual(rows[0], ("Rust", True, "/usr/bin/cargo (1.90)"))
        self.assertIn("Development libraries", [r[0] for r in rows])
        self.assertIn("MISSING", summary)   # git etc. in the plain-text log version

    def test_wine_gets_the_same_downloads_as_windows(self):
        """[portable-1221] 2026-12-22 Every tool is a folder to unpack, so nothing needs an installer that Wine lacks."""
        for under_wine in (False, True):
            with mock.patch.object(deps, "IS_WINDOWS", True), mock.patch.object(deps, "IS_LINUX", False), \
                    mock.patch.object(common, "UNDER_WINE", under_wine), tempfile.TemporaryDirectory() as tmp:
                keys = [i.key for i in deps.plan(deps.Toolchain(), Path(tmp), True)]
            self.assertEqual(sorted(keys), ["7zip-win", "7zr-win", "cmake-win", "git-win", "innoextract-win",
                                            "llvm-mingw-win", "ninja-win", "rust"])

    def test_a_build_from_console_discs_alone_gets_no_unpackers(self):
        """[portable-1221] 2026-12-22 7-Zip and innoextract open World at War's PC disc and map pack installers;
        without those files, nothing is downloaded for them."""
        with mock.patch.object(deps, "IS_WINDOWS", True), mock.patch.object(deps, "IS_LINUX", False), \
                tempfile.TemporaryDirectory() as tmp:
            keys = [i.key for i in deps.plan(deps.Toolchain(), Path(tmp), True, archives=False)]
        self.assertEqual(sorted(keys), ["cmake-win", "git-win", "llvm-mingw-win", "ninja-win", "rust"])

    def test_not_wine_on_linux(self):
        if not common.IS_WINDOWS:
            self.assertEqual(common.wine_version(), "")
            self.assertFalse(common.UNDER_WINE)


class SetupScriptTests(unittest.TestCase):
    def test_bat_is_windows_only_and_crlf(self):
        for bat in (TOOL / "setup.bat", TOOL.parent / "setup.bat"):
            data = bat.read_bytes()
            self.assertNotIn(b"\n", data.replace(b"\r\n", b""), bat)   # cmd wants CRLF
            self.assertTrue(data.startswith(b":; echo"), bat)            # a label to cmd, a stop to sh
            if not common.IS_WINDOWS:
                r = subprocess.run(["sh", str(bat)], capture_output=True, text=True, timeout=30)
                self.assertEqual(r.returncode, 1)
                self.assertIn("sh setup.sh", r.stdout)

    def test_bat_knows_wine(self):
        text = (TOOL / "setup.bat").read_text()
        self.assertIn(r'reg query "HKCU\Software\Wine"', text)

    def test_sh_runs_on_windows_shells_too(self):
        text = (TOOL / "setup.sh").read_text()
        for marker in ("MINGW*|MSYS*|CYGWIN*", "py -3", "cmd.exe //c", "cygpath -w"):
            self.assertIn(marker, text)
        if not common.IS_WINDOWS:
            for sh in (TOOL / "setup.sh", TOOL.parent / "setup.sh"):
                self.assertEqual(subprocess.run(["sh", "-n", str(sh)]).returncode, 0, sh)


class ApprovalTests(unittest.TestCase):
    """Nothing is downloaded or installed without a yes (owner, 2026-10-10)."""

    def setUp(self):
        self.saved = common.APPROVAL.ask
        common.APPROVAL.reset()

    def tearDown(self):
        common.APPROVAL.ask = self.saved
        common.APPROVAL.reset()

    def test_no_answer_means_no(self):
        common.APPROVAL.ask = None
        with self.assertRaises(common.SetupError):
            common.APPROVAL.require([common.Install("x", "X", "/somewhere")], Log(sinks=[]))

    def test_asked_once_per_item(self):
        asked = []
        common.APPROVAL.ask = lambda items: asked.append([i.key for i in items]) or True
        items = [common.Install("a", "A", "/a"), common.Install("b", "B", "/b"), common.Install("a", "A", "/a")]
        common.APPROVAL.require(items, Log(sinks=[]))
        common.APPROVAL.require([common.Install("b", "B", "/b")], Log(sinks=[]))   # already approved
        self.assertEqual(asked, [["a", "b"]])

    def test_refused_download_never_starts(self):
        common.APPROVAL.ask = lambda items: False
        with tempfile.TemporaryDirectory() as tmp:
            with mock.patch.object(common.HttpsOnlyRedirects, "open") as fetch:
                with self.assertRaises(common.SetupError):
                    common.download("https://example.invalid/tool.zip", Path(tmp) / "tool.zip", Log(sinks=[]),
                                    threading.Event())
                fetch.assert_not_called()

    def test_plan_lists_tools_with_their_folders(self):
        with tempfile.TemporaryDirectory() as tmp:
            tools = Path(tmp) / "tools"
            tc = deps.Toolchain()   # nothing installed
            with mock.patch.object(deps, "IS_WINDOWS", False), mock.patch.object(deps, "IS_LINUX", True), \
                    mock.patch.object(deps, "_linux_package_manager", lambda: None), \
                    mock.patch.object(deps, "_which", lambda names, extra, env_path=None: None):
                items = deps.plan(tc, tools, True, recomp=True)
        keys = {i.key: i for i in items}
        for key in ("cmake-linux", "ninja-linux", "7zip-linux", "llvm-linux", "rust"):
            self.assertIn(key, keys)
        self.assertEqual(keys["cmake-linux"].where, str(tools / "cmake-linux"))
        self.assertEqual(keys["rust"].where, str(tools / "rust"))   # in the project folder, not ~/.cargo

    def test_the_projects_own_rust_is_used_with_its_own_compiler(self):
        with tempfile.TemporaryDirectory() as tmp:
            tools = Path(tmp)
            rust = deps.own_rust(tools)
            rust.cargo.parent.mkdir(parents=True)
            rust.cargo.write_text("")
            common.write_json(rust.record, {part: rust.release.file(part).sha256 for part in rust.wanted()})
            with mock.patch.dict("os.environ", {}, clear=False):
                self.assertEqual(deps.find_cargo(tools), rust.cargo)
                import os
                self.assertEqual(os.environ["RUSTC"], str(rust.rustc))

    def test_settings_in_the_project_folder(self):
        with tempfile.TemporaryDirectory() as tmp:
            project = Path(tmp) / "project"
            project.mkdir()
            with mock.patch.object(common, "project_dir", lambda: project), \
                    mock.patch.object(common, "legacy_config_dir", lambda: Path(tmp) / "profile"):
                self.assertEqual(common.config_dir(), project / "config")
            self.assertEqual(list((project / "config").iterdir()), [])     # trying to write there left nothing behind

    def test_settings_stay_in_the_profile_when_the_project_cant_be_written(self):
        with tempfile.TemporaryDirectory() as tmp:
            project, profile = Path(tmp) / "project", Path(tmp) / "profile"
            project.write_text("", encoding="ascii")                       # a file, so no folder can be made in it
            with mock.patch.object(common, "project_dir", lambda: project), \
                    mock.patch.object(common, "legacy_config_dir", lambda: profile):
                self.assertEqual(common.config_dir(), profile)


if __name__ == "__main__":
    unittest.main()
