"""[acct2-decomp] 2026-11-21 Tests for logic fixes in the setup tool (owner: "Start looking for logical problems and
fix them within the setup tool. Think about windows and linux, their dependencies and various edge cases."):

- a change of disc: the game files are taken from the new disc again, also those of the same size (the discs share
  most paths and sizes), and the earlier disc's own files go when they are untouched (Pipeline.cod3_assets,
  XisoImage.extract, common.copy_tree);
- a download cut off halfway is an error, not a finished file (common.download);
- setup.sh takes a Python that has Tkinter when one is there, and starts setup.bat through "call".

Small made-up files only; no game data, no network.

    python -m unittest discover -s COD_3_WAW_Setup-tool/tests
"""
import hashlib
import http.client
import io
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import threading
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from c3w import common, disc_files, xiso  # noqa: E402
from c3w.pipeline import BuildOptions, Pipeline  # noqa: E402

TOOL = Path(__file__).resolve().parent.parent


def make_xiso(path: Path, files: dict) -> None:
    """A minimal XDVDFS image (no video partition) with `files` (name -> bytes) in its root folder."""
    names = sorted(files)
    table = b""
    offsets = []
    for name in names:   # each entry's size padded to 4 bytes
        offsets.append(len(table))
        table += b"\0" * ((14 + len(name) + 3) & ~3)
    data_sector = 34
    table = bytearray(table)
    sector = data_sector
    sectors = []
    for i, name in enumerate(names):
        right = offsets[i + 1] // 4 if i + 1 < len(names) else 0
        struct.pack_into("<HHIIBB", table, offsets[i], 0, right, sector, len(files[name]), 0, len(name))
        table[offsets[i] + 14:offsets[i] + 14 + len(name)] = name.encode("latin-1")
        sectors.append(sector)
        sector += max(1, (len(files[name]) + xiso.SECTOR - 1) // xiso.SECTOR)
    table += b"\xff" * (xiso.SECTOR - len(table))
    header = bytearray(xiso.SECTOR)
    header[:20] = xiso.MAGIC
    struct.pack_into("<II", header, 20, 33, xiso.SECTOR)
    header[0x7EC:0x7EC + 20] = xiso.MAGIC
    image = bytearray(sector * xiso.SECTOR)
    image[32 * xiso.SECTOR:33 * xiso.SECTOR] = header
    image[33 * xiso.SECTOR:34 * xiso.SECTOR] = table
    for name, start in zip(names, sectors):
        image[start * xiso.SECTOR:start * xiso.SECTOR + len(files[name])] = files[name]
    Path(path).write_bytes(bytes(image))


class Collect:
    def __init__(self):
        self.lines = []

    def __call__(self, kind, text, frac):
        if kind != "progress":
            self.lines.append((kind, text))

    def has(self, kind, part):
        return any(k == kind and part in t for k, t in self.lines)


def quiet_log(sink=None) -> common.Log:
    return common.Log(sinks=[sink] if sink else [])


class ExtractOverwriteTests(unittest.TestCase):
    def test_same_size_is_kept_unless_overwrite(self):
        with tempfile.TemporaryDirectory() as tmp:
            iso = Path(tmp) / "disc.iso"
            make_xiso(iso, {"default.xex": b"NEW-XEX-01", "a.cod": b"new-a"})
            dest = Path(tmp) / "assets"
            with xiso.XisoImage(iso) as img:
                self.assertEqual(sorted(e.path for e in img.files), ["a.cod", "default.xex"])
                img.extract(dest, quiet_log(), threading.Event())
                self.assertEqual((dest / "a.cod").read_bytes(), b"new-a")
                (dest / "a.cod").write_bytes(b"old-a")          # another disc's file of the same size
                img.extract(dest, quiet_log(), threading.Event())
                self.assertEqual((dest / "a.cod").read_bytes(), b"old-a")   # kept: same size
                img.extract(dest, quiet_log(), threading.Event(), overwrite=True)
                self.assertEqual((dest / "a.cod").read_bytes(), b"new-a")
                self.assertFalse(list(dest.glob("*.part")))


class CopyTreeOverwriteTests(unittest.TestCase):
    def test_overwrite_rewrites_files_of_the_same_size(self):
        with tempfile.TemporaryDirectory() as tmp:
            src, dst = Path(tmp) / "src", Path(tmp) / "dst"
            (src / "sp").mkdir(parents=True)
            (src / "sp" / "x.cod").write_bytes(b"new!")
            (dst / "sp").mkdir(parents=True)
            (dst / "sp" / "x.cod").write_bytes(b"old!")
            common.copy_tree(src, dst, quiet_log(), threading.Event(), "t")
            self.assertEqual((dst / "sp" / "x.cod").read_bytes(), b"old!")
            common.copy_tree(src, dst, quiet_log(), threading.Event(), "t", overwrite=True)
            self.assertEqual((dst / "sp" / "x.cod").read_bytes(), b"new!")
            self.assertEqual((src / "sp" / "x.cod").read_bytes(), b"new!")   # the source is never written

    def test_overwrite_with_hard_links(self):
        with tempfile.TemporaryDirectory() as tmp:
            src, dst = Path(tmp) / "src", Path(tmp) / "dst"
            src.mkdir()
            dst.mkdir()
            (src / "a.bin").write_bytes(b"new!")
            (dst / "a.bin").write_bytes(b"old!")
            common.copy_tree(src, dst, quiet_log(), threading.Event(), "t", hardlink=True, overwrite=True)
            self.assertEqual((dst / "a.bin").read_bytes(), b"new!")
            self.assertEqual((src / "a.bin").read_bytes(), b"new!")
            # Again: already the same file, nothing to do (and no error).
            common.copy_tree(src, dst, quiet_log(), threading.Event(), "t", hardlink=True, overwrite=True)
            self.assertEqual((dst / "a.bin").read_bytes(), b"new!")


def _known(files: dict) -> dict:
    return {rel.lower(): disc_files.Known(rel, len(data), hashlib.md5(data).hexdigest())
            for rel, data in files.items()}


class DiscChangeTests(unittest.TestCase):
    """Pipeline.cod3_assets after the output folder was built from another disc."""

    OLD = {"default.xex": b"OLD-XEX-01", "sp/x.cod": b"old-x", "sp/old_only.cod": b"only on the old disc",
           "sp/changed.cod": b"old disc, changed here"}
    NEW = {"default.xex": b"NEW-XEX-02", "sp/x.cod": b"new-x", "sp/new_only.cod": b"only on the new disc"}

    def _discs(self):
        sha = {name: hashlib.sha1(files["default.xex"]).hexdigest()
               for name, files in (("old", self.OLD), ("new", self.NEW))}
        discs = {sha["old"]: disc_files.Disc("old", "Old disc", sha["old"]),
                 sha["new"]: disc_files.Disc("new", "New disc", sha["new"])}
        lists = {"old": _known(self.OLD), "new": _known(self.NEW)}
        return (mock.patch.object(disc_files, "disc_by_xex", side_effect=lambda s: discs.get((s or "").lower())),
                mock.patch.object(disc_files, "known_files", side_effect=lambda d: lists[d.key]))

    def _assets_from_old_disc(self, out: Path) -> Path:
        assets = out / "assets"
        for rel, data in self.OLD.items():
            (assets / rel).parent.mkdir(parents=True, exist_ok=True)
            (assets / rel).write_bytes(data)
        (assets / "sp" / "changed.cod").write_bytes(b"edited by the player!!")   # not the old disc's bytes now
        return assets

    def _pipeline(self, tmp: Path, source: Path, sink) -> Pipeline:
        opts = BuildOptions(cod3_source=str(source), output_dir=str(tmp / "out"), work_dir=str(tmp / "work"),
                            build_recomp=False)
        return Pipeline(opts, quiet_log(sink), threading.Event())

    def _check_new_disc_in(self, assets: Path, log: Collect) -> None:
        self.assertEqual((assets / "default.xex").read_bytes(), self.NEW["default.xex"])
        self.assertEqual((assets / "sp" / "x.cod").read_bytes(), self.NEW["sp/x.cod"])
        self.assertEqual((assets / "sp" / "new_only.cod").read_bytes(), self.NEW["sp/new_only.cod"])
        self.assertFalse((assets / "sp" / "old_only.cod").exists())        # the old disc's own, untouched: gone
        self.assertTrue((assets / "sp" / "changed.cod").exists())          # changed here: kept, and said
        self.assertTrue(log.has("info", "another disc's"))
        self.assertTrue(log.has("warn", "sp/changed.cod"))

    def test_folder_source_of_another_disc(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp = Path(tmp)
            assets = self._assets_from_old_disc(tmp / "out")
            src = tmp / "new-disc"
            for rel, data in self.NEW.items():
                (src / rel).parent.mkdir(parents=True, exist_ok=True)
                (src / rel).write_bytes(data)
            log = Collect()
            by_xex, lists = self._discs()
            with by_xex, lists:
                self._pipeline(tmp, src, log).cod3_assets()
            self._check_new_disc_in(assets, log)
            self.assertEqual((src / "sp" / "x.cod").read_bytes(), self.NEW["sp/x.cod"])   # source untouched

    def test_image_source_of_another_disc(self):
        # make_xiso writes a root folder only, so the lists' sp/ files are flat (sp_*) in this test.
        self.OLD = {rel.replace("sp/", "sp_"): data for rel, data in DiscChangeTests.OLD.items()}
        self.NEW = {rel.replace("sp/", "sp_"): data for rel, data in DiscChangeTests.NEW.items()}
        with tempfile.TemporaryDirectory() as tmp:
            tmp = Path(tmp)
            assets = tmp / "out" / "assets"
            assets.mkdir(parents=True)
            for rel, data in self.OLD.items():
                (assets / rel).write_bytes(data)
            (assets / "sp_changed.cod").write_bytes(b"edited by the player!!")
            iso = tmp / "new.iso"
            make_xiso(iso, self.NEW)
            log = Collect()
            by_xex, lists = self._discs()
            with by_xex, lists:
                self._pipeline(tmp, iso, log).cod3_assets()
            self.assertEqual((assets / "default.xex").read_bytes(), self.NEW["default.xex"])
            self.assertEqual((assets / "sp_x.cod").read_bytes(), self.NEW["sp_x.cod"])
            self.assertEqual((assets / "sp_new_only.cod").read_bytes(), self.NEW["sp_new_only.cod"])
            self.assertFalse((assets / "sp_old_only.cod").exists())
            self.assertTrue((assets / "sp_changed.cod").exists())
            self.assertTrue(log.has("warn", "sp_changed.cod"))

    def test_same_disc_again_keeps_files_of_the_same_size(self):
        """The censored campaign swaps files of the same size inside assets/: taking the same disc out again
        must not undo that."""
        with tempfile.TemporaryDirectory() as tmp:
            tmp = Path(tmp)
            src = tmp / "disc"
            for rel, data in self.NEW.items():
                (src / rel).parent.mkdir(parents=True, exist_ok=True)
                (src / rel).write_bytes(data)
            assets = tmp / "out" / "assets"
            shutil.copytree(src, assets)
            (assets / "sp" / "x.cod").unlink()
            (assets / "sp" / "x.cod").write_bytes(b"swap!")   # same size, other bytes (a swapped texture file)
            log = Collect()
            by_xex, lists = self._discs()
            with by_xex, lists:
                self._pipeline(tmp, src, log).cod3_assets()
            self.assertEqual((assets / "sp" / "x.cod").read_bytes(), b"swap!")
            self.assertFalse(log.has("info", "another disc's"))

    def test_old_file_in_use_is_kept_and_said(self):
        """On Windows a file the game has open can't be removed: the build goes on and names it."""
        with tempfile.TemporaryDirectory() as tmp:
            tmp = Path(tmp)
            assets = self._assets_from_old_disc(tmp / "out")
            src = tmp / "new-disc"
            for rel, data in self.NEW.items():
                (src / rel).parent.mkdir(parents=True, exist_ok=True)
                (src / rel).write_bytes(data)
            log = Collect()
            by_xex, lists = self._discs()
            real_unlink = Path.unlink

            def unlink(path, *args, **kwargs):
                if path.name == "old_only.cod":
                    raise PermissionError(13, "in use", str(path))
                return real_unlink(path, *args, **kwargs)

            with by_xex, lists, mock.patch.object(Path, "unlink", unlink):
                self._pipeline(tmp, src, log).cod3_assets()
            self.assertEqual((assets / "default.xex").read_bytes(), self.NEW["default.xex"])
            self.assertTrue((assets / "sp" / "old_only.cod").exists())
            self.assertTrue(log.has("warn", "sp/old_only.cod"))

    def test_the_earlier_discs_voices_stay(self):
        """Its voice banks and films' sound tracks are the alternate voices (c3w/voices.py): the Voices setting can
        still choose them after the change of disc."""
        self.OLD = dict(DiscChangeTests.OLD, **{"sp/lvl/lvl.wbk": b"english speech", "movies/intro-en.wma": b"en"})
        with tempfile.TemporaryDirectory() as tmp:
            tmp = Path(tmp)
            assets = self._assets_from_old_disc(tmp / "out")
            src = tmp / "new-disc"
            for rel, data in self.NEW.items():
                (src / rel).parent.mkdir(parents=True, exist_ok=True)
                (src / rel).write_bytes(data)
            log = Collect()
            by_xex, lists = self._discs()
            with by_xex, lists:
                self._pipeline(tmp, src, log).cod3_assets()
            self.assertFalse((assets / "sp" / "old_only.cod").exists())
            self.assertEqual((assets / "sp" / "lvl" / "lvl.wbk").read_bytes(), b"english speech")
            self.assertEqual((assets / "movies" / "intro-en.wma").read_bytes(), b"en")
            self.assertTrue(log.has("info", "voices stay (2 file(s))"))

    def test_unknown_disc_rewrites_but_removes_nothing(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp = Path(tmp)
            assets = self._assets_from_old_disc(tmp / "out")
            src = tmp / "other"
            for rel, data in self.NEW.items():
                (src / rel).parent.mkdir(parents=True, exist_ok=True)
                (src / rel).write_bytes(data)
            log = Collect()
            with mock.patch.object(disc_files, "disc_by_xex", return_value=None):
                self._pipeline(tmp, src, log).cod3_assets()
            self.assertEqual((assets / "sp" / "x.cod").read_bytes(), self.NEW["sp/x.cod"])
            self.assertTrue((assets / "sp" / "old_only.cod").exists())   # no list says whose it is: kept


class FakeResponse(io.BytesIO):
    def __init__(self, data: bytes, length: int, fail: Exception = None):
        super().__init__(data)
        self.headers = {"Content-Length": str(length)}
        self._fail = fail

    def read(self, n=-1):
        chunk = super().read(n)
        if not chunk and self._fail:
            raise self._fail
        return chunk

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()


class DownloadTests(unittest.TestCase):
    def setUp(self):
        self._ask = common.APPROVAL.ask
        common.APPROVAL.ask = lambda items: True

    def tearDown(self):
        common.APPROVAL.ask = self._ask
        common.APPROVAL.reset()

    def _download(self, response, dest: Path, sha256=None):
        with mock.patch.object(common.HttpsOnlyRedirects, "open", return_value=response):
            return common.download("https://example.invalid/tool.zip", dest, quiet_log(), threading.Event(),
                                   sha256=sha256)

    def test_cut_off_download_is_an_error(self):
        with tempfile.TemporaryDirectory() as tmp:
            dest = Path(tmp) / "tool.zip"
            with self.assertRaises(common.SetupError) as cm:
                self._download(FakeResponse(b"x" * 40, 100), dest)
            self.assertIn("cut off", str(cm.exception))
            self.assertFalse(dest.exists())
            self.assertFalse(dest.with_name(dest.name + ".part").exists())

    def test_incomplete_read_is_a_plain_error(self):
        with tempfile.TemporaryDirectory() as tmp:
            dest = Path(tmp) / "tool.zip"
            with self.assertRaises(common.SetupError):
                self._download(FakeResponse(b"x" * 10, 0, fail=http.client.IncompleteRead(b"")), dest)
            self.assertFalse(dest.with_name(dest.name + ".part").exists())

    def test_whole_download_is_kept(self):
        with tempfile.TemporaryDirectory() as tmp:
            dest = Path(tmp) / "tool.zip"
            data = b"y" * 100
            got = self._download(FakeResponse(data, 100), dest, sha256=hashlib.sha256(data).hexdigest())
            self.assertEqual(got.read_bytes(), data)


@unittest.skipIf(common.IS_WINDOWS, "setup.sh is for Linux (and Git Bash)")
class SetupShTests(unittest.TestCase):
    def test_starts_setup_bat_through_call(self):
        text = (TOOL / "setup.sh").read_text(encoding="utf-8")
        self.assertIn('cmd.exe //c call "$(winpath "$HERE/setup.bat")"', text)
        self.assertIn('cmd.exe /c call "$(winpath "$HERE/setup.bat")"', text)
        self.assertNotIn('cmd.exe //c "$(winpath', text)

    def test_syntax(self):
        sh = shutil.which("sh")
        if not sh:
            self.skipTest("no sh")
        self.assertEqual(subprocess.run([sh, "-n", str(TOOL / "setup.sh")]).returncode, 0)

    def test_takes_a_python_with_tkinter_over_one_without(self):
        sh = shutil.which("sh")
        system_python = Path("/usr/bin/python3")
        if not sh or not system_python.is_file() or subprocess.run(
                [str(system_python), "-c", "import sys, tkinter; sys.exit(sys.version_info < (3, 9))"],
                capture_output=True).returncode != 0:
            self.skipTest("needs sh and a /usr/bin/python3 3.9+ with Tkinter")
        with tempfile.TemporaryDirectory() as tmp:
            tool, fake = Path(tmp) / "tool", Path(tmp) / "bin"
            tool.mkdir()
            fake.mkdir()
            shutil.copyfile(TOOL / "setup.sh", tool / "setup.sh")
            (tool / "cod3_waw_setup.py").write_text("import sys\nprint('STARTED', sys.executable)\n",
                                                    encoding="utf-8")
            # A python3 first on PATH without Tkinter (as pyenv's often is); everything else it runs as the real one.
            no_tk = fake / "python3"
            no_tk.write_text(f'#!/bin/sh\ncase "$*" in *tkinter*) exit 1;; esac\nexec "{sys.executable}" "$@"\n',
                             encoding="utf-8")
            no_tk.chmod(0o755)
            env = dict(os.environ, PATH=f"{fake}{os.pathsep}/usr/bin{os.pathsep}/bin")
            run = subprocess.run([sh, str(tool / "setup.sh")], env=env, capture_output=True, text=True,
                                 stdin=subprocess.DEVNULL, timeout=60)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
            self.assertIn("STARTED", run.stdout)
            self.assertNotIn(str(no_tk), run.stdout)



class ReviewFixesTests(unittest.TestCase):
    """[acct2-decomp] 2026-11-21 (owner 11:18: "Please review everything in setup tool")."""

    def test_wsl_takes_extended_length_paths(self):
        from c3w import wsl
        self.assertEqual(wsl.to_wsl_path(Path("C:\\Games\\out")), "/mnt/c/Games/out")
        self.assertEqual(wsl.to_wsl_path(Path("\\\\?\\C:\\Games\\out")), "/mnt/c/Games/out")
        self.assertEqual(wsl.to_wsl_path(Path("\\\\.\\C:\\x")), "/mnt/c/x")
        for bad in ("\\\\?\\UNC\\server\\share\\x", "\\\\server\\share\\x", "relative\\x"):
            with self.assertRaises(common.SetupError, msg=bad):
                wsl.to_wsl_path(Path(bad))

    def test_a_keys_file_with_a_bad_source_is_a_reason_not_a_traceback(self):
        from c3w import update
        for source in ([1], "x", {"repo": 7}):
            data = ('{"format": 1, "source": %s, "signing": []}' % __import__("json").dumps(source)).encode()
            with self.assertRaises(update.UpdateError, msg=repr(source)):
                update.parse_keys(data)

    def test_tasklist_output_any_code_page(self):
        from c3w import game_settings
        seen = {}

        def run(cmd, **kw):
            seen.update(kw)
            return mock.Mock(stdout='"cod3.exe","1","Console","1","9 K"\n')
        with mock.patch.object(game_settings.subprocess, "run", run):
            self.assertEqual(game_settings._windows_tasks(), ["cod3.exe"])
        self.assertEqual(seen.get("errors"), "replace")

        def bad(cmd, **kw):
            raise UnicodeDecodeError("cp1252", b"\x81", 0, 1, "undefined")
        with mock.patch.object(game_settings.subprocess, "run", bad):
            self.assertEqual(game_settings._windows_tasks(), [])

    def test_ldconfig_output_any_encoding(self):
        from c3w import binaries
        seen = {}

        def run(cmd, **kw):
            seen.update(kw)
            return mock.Mock(stdout="2 libs found in cache\n\tlibz.so.1 (libc6,x86-64) => /lib/libz.so.1\n")
        with mock.patch.object(binaries.subprocess, "run", run):
            self.assertIn("libz.so.1", binaries.linux_system_libraries())
        self.assertEqual(seen.get("errors"), "replace")

    def test_a_json_file_that_isnt_an_object_reads_as_empty(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "settings.json"
            for text in ("null", '"x"', "[1, 2]", "5", "{", ""):
                path.write_text(text, encoding="utf-8")
                self.assertEqual(common.read_json(path), {}, text)
            path.write_text('{"a": 1}', encoding="utf-8")
            self.assertEqual(common.read_json(path), {"a": 1})
            self.assertEqual(common.read_json(Path(tmp) / "none.json"), {})
            # What the window does first with it (gui.App.__init__).
            path.write_text("null", encoding="utf-8")
            self.assertEqual(common.drop_foreign_paths(common.read_json(path), ["output_dir"]), ({}, []))

    def test_the_md5_checks_bar_reaches_the_end_with_extra_files(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp = Path(tmp)
            files = {"default.xex": b"XEX2 made up", "sp/a.cod": b"a" * 100}
            lists = tmp / "lists"
            lists.mkdir()
            (lists / "one.tsv").write_text("md5\tsize\tpath\n" + "".join(
                f"{hashlib.md5(b).hexdigest()}\t{len(b)}\t{p}\n" for p, b in files.items()), encoding="utf-8")
            game = tmp / "game"
            for rel, b in {**files, "extra/notes.txt": b"x" * 5000}.items():
                (game / rel).parent.mkdir(parents=True, exist_ok=True)
                (game / rel).write_bytes(b)
            disc = disc_files.Disc("one", "Disc one", hashlib.sha1(files["default.xex"]).hexdigest())
            seen = []
            with mock.patch.object(disc_files, "DATA_DIR", lists), mock.patch.object(disc_files, "DISCS", (disc,)), \
                    mock.patch.dict(disc_files._lists, clear=True):
                report = disc_files.check(game, progress=lambda done, total, rel: seen.append((done, total)))
            self.assertEqual(report.count("ok"), 2)
            self.assertEqual(report.count("extra"), 1)
            self.assertEqual(seen[-1], (112, 112))   # 100% at the end (the extra file kept it at 2%)

    def test_a_damaged_folder_size_isnt_read_whole_and_a_bad_image_is_closed(self):
        class Recorder:
            def __init__(self, f):
                self.f, self.reads = f, []

            def read(self, n=-1):
                self.reads.append(n)
                return self.f.read(n)

            def seek(self, *a):
                return self.f.seek(*a)

            def close(self):
                self.f.close()

        opened = []

        def recording_open(path, mode="r", *a, **k):
            opened.append(Recorder(open(path, mode, *a, **k)))
            return opened[-1]

        with tempfile.TemporaryDirectory() as tmp:
            iso = Path(tmp) / "disc.iso"
            make_xiso(iso, {"default.xex": b"XEX2"})
            data = bytearray(iso.read_bytes())
            struct.pack_into("<I", data, 32 * xiso.SECTOR + 24, 0xFFFFFFF0)   # the root folder's size: damaged
            iso.write_bytes(bytes(data))
            (Path(tmp) / "other.iso").write_bytes(b"\0" * 100000)          # not an Xbox image
            with mock.patch.object(xiso, "open", recording_open, create=True):
                with xiso.XisoImage(iso) as img:
                    self.assertEqual([e.path for e in img.files], ["default.xex"])
                self.assertLessEqual(max(opened[-1].reads), xiso.MAX_DIR_BYTES)   # 4 GB was asked for
                with self.assertRaises(common.SetupError):
                    xiso.XisoImage(Path(tmp) / "other.iso")
                self.assertTrue(opened[-1].f.closed)                               # it was left open


if __name__ == "__main__":
    unittest.main()
