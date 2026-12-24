"""The SDK's git submodules are downloaded with repair: a clone that was cut
off leaves a broken copy in .git/modules, after which git only says "could
not get a repository handle for submodule" (seen on a Windows build,
2026-10-09). These tests break a submodule that way in a small local repo and
check the download recovers. They need git; no network.

    python -m unittest discover -s COD_3_WAW_Setup-tool/tests
"""
import os
import shutil
import subprocess
import sys
import tempfile
import threading
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from c3w import common, git_folder, pinned_sources, pipeline  # noqa: E402
from c3w.pinned_files import PinnedSource  # noqa: E402

GIT = shutil.which("git")


def git(*args, cwd):
    subprocess.run([GIT, "-c", "protocol.file.allow=always", *args], cwd=cwd, check=True,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


@unittest.skipUnless(GIT, "git is not installed")
class SubmoduleRepairTests(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp())
        ident = {"GIT_AUTHOR_NAME": "t", "GIT_AUTHOR_EMAIL": "t@example.invalid",
                 "GIT_COMMITTER_NAME": "t", "GIT_COMMITTER_EMAIL": "t@example.invalid"}
        self.env = dict(os.environ, **ident, GIT_CONFIG_COUNT="1", GIT_CONFIG_KEY_0="protocol.file.allow",
                        GIT_CONFIG_VALUE_0="always")
        os.environ.update(ident)
        lib = self.tmp / "lib"
        lib.mkdir()
        git("init", "-q", cwd=lib)
        (lib / "a.txt").write_text("a")
        git("add", ".", cwd=lib)
        git("commit", "-q", "-m", "lib", cwd=lib)
        self.sdk = self.tmp / "work" / "sdk"
        self.sdk.mkdir(parents=True)
        git("init", "-q", cwd=self.sdk)
        git("submodule", "add", "-q", lib.as_uri(), "thirdparty/lib", cwd=self.sdk)
        git("commit", "-q", "-m", "sdk", cwd=self.sdk)
        # A fresh checkout of the superproject, like the setup tool's.
        self.clone = self.tmp / "work" / "clone"
        git("clone", "-q", str(self.sdk), str(self.clone), cwd=self.tmp)

    def tearDown(self):
        shutil.rmtree(self.tmp, ignore_errors=True)

    def fake_pipeline(self):
        log = common.Log()
        runner = common.Runner(log, threading.Event())
        p = SimpleNamespace(log=log, runner=runner, sdk_src=self.clone, protected=[], tools_dir=self.tmp / "tools",
                            tc=SimpleNamespace(git=Path(GIT), env=self.env))
        for name in ("_git", "_git_config", "_repair_submodules", "_fetch_submodules", "_start_submodules_over",
                     "_clean_checkout", "_source_fetcher", "_sdk_parts_approval"):
            setattr(p, name, getattr(pipeline.Pipeline, name).__get__(p))
        p._SUBMODULE_ERROR = pipeline.Pipeline._SUBMODULE_ERROR
        return p

    def test_fresh_download(self):
        self.fake_pipeline()._fetch_submodules()
        self.assertTrue((self.clone / "thirdparty" / "lib" / "a.txt").is_file())

    def test_repairs_a_clone_that_was_cut_off(self):
        # What an interrupted clone leaves: a module folder that isn't a repo.
        broken = self.clone / ".git" / "modules" / "thirdparty" / "lib"
        broken.mkdir(parents=True)
        (broken / "HEAD").write_text("garbage")
        (self.clone / "thirdparty" / "lib").mkdir(parents=True, exist_ok=True)
        (self.clone / "thirdparty" / "lib" / ".git").write_text("gitdir: ../../.git/modules/thirdparty/lib\n")
        self.fake_pipeline()._fetch_submodules()
        self.assertTrue((self.clone / "thirdparty" / "lib" / "a.txt").is_file())

    def test_a_project_that_is_gone_is_fetched_from_its_next_place(self):
        """2026-12-22: the address the SDK names can disappear; the commit is what counts, wherever it comes from."""
        moved = self.tmp / "another site"
        (self.tmp / "lib").rename(moved)
        commit = subprocess.run([GIT, "rev-parse", "HEAD"], cwd=moved, stdout=subprocess.PIPE, check=True,
                                universal_newlines=True).stdout.strip()
        lib = PinnedSource("lib", commit, ((self.tmp / "lib").as_uri(), (self.tmp / "gone too").as_uri(),
                                           moved.as_uri()))
        with mock.patch.dict(pinned_sources.SDK_PARTS, {"lib": lib}):
            self.fake_pipeline()._fetch_submodules()
        self.assertTrue((self.clone / "thirdparty" / "lib" / "a.txt").is_file())

    def test_a_project_that_is_gone_everywhere_is_an_error_that_names_it(self):
        shutil.rmtree(self.tmp / "lib")
        with self.assertRaisesRegex(common.SetupError, "thirdparty/lib"):
            self.fake_pipeline()._fetch_submodules()

    def test_a_checkout_that_was_cut_off_is_put_right(self):
        """2026-12-22: a build stopped while git wrote a submodule's files left its lock file and one emptied header;
        the next build only warned, and compiled the empty header."""
        p = self.fake_pipeline()
        p._fetch_submodules()
        module, file = self.clone / ".git" / "modules" / "thirdparty" / "lib", self.clone / "thirdparty/lib/a.txt"
        (module / "index.lock").write_bytes(b"")
        (self.clone / ".git" / "index.lock").write_bytes(b"")
        file.write_bytes(b"")
        with git_folder.InUse(self.clone / ".git"):
            git_folder.remove_locks_left_behind(self.clone / ".git", p.log)
            p._clean_checkout("HEAD")
        self.assertEqual(file.read_text(), "a")
        self.assertFalse((module / "index.lock").exists())

    def test_a_submodule_that_cannot_be_put_back_is_downloaded_again(self):
        p = self.fake_pipeline()
        p._fetch_submodules()
        (self.clone / ".git" / "modules" / "thirdparty" / "lib" / "index").write_bytes(b"not an index")
        (self.clone / "thirdparty" / "lib" / "a.txt").write_bytes(b"")
        p._clean_checkout("HEAD")
        p._fetch_submodules()
        self.assertEqual((self.clone / "thirdparty" / "lib" / "a.txt").read_text(), "a")

    def test_only_one_copy_works_in_the_folder(self):
        with git_folder.InUse(self.clone / ".git"):
            with self.assertRaises(common.SetupError):
                git_folder.InUse(self.clone / ".git").__enter__()
        with git_folder.InUse(self.clone / ".git"):
            pass   # free again

    def test_repair_stays_inside_the_checkout(self):
        p = self.fake_pipeline()
        outside = self.tmp / "keep"
        outside.mkdir()
        self.assertEqual(p._repair_submodules([str(outside), "../keep", str(self.clone)]), [])
        self.assertTrue(outside.is_dir())
        self.assertTrue(self.clone.is_dir())


if __name__ == "__main__":
    unittest.main()
