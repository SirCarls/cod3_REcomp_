"""[setup-layout] 2026-12-07 Tests for the setup tool fixes from the second outside review (Anti-Gravity, round 2).

1. The output folder's own launcher gets lists/ (the user pack's insignia list, the built-in censor's regions).
2. A user pack built while the censor's pictures couldn't be brought up to date isn't stamped as built.
3. Profiles keep World at War's, Call of Duty 2's and Call of Duty 4's HD texture choices.
4. The Textures page shows the defaults, not the last folder's designs, for a folder with the censor off.
5. A port's HD texture count is read again when the game exits.
6. Port HD textures stop with Cancelled, not a SetupError, on Cancel.
7. A background job that is canceled shows no error.
8. A map pack zip that would unpack to far more than it holds is refused.
9. The port pages no longer say the games draw through the SDK's GPU emulation.

    python -m unittest discover -s COD_3_WAW_Setup-tool/tests
"""
import inspect
import os
import queue
import sys
import tempfile
import threading
import unittest
import zipfile
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from c3w import censor_builtin, map_packs, port_hd, profiles, user_textures  # noqa: E402
from c3w.common import Cancelled, Log, SetupError  # noqa: E402
from c3w.pipeline import BuildOptions, Pipeline  # noqa: E402

TOOL_ROOT = Path(__file__).resolve().parent.parent
KEYS_HEADER = "# key\twidth\theight\txenos_format\tname\tfile\tkind\n"


class FakeRip:
    """Runner.run(rip cod3-user-pack ...): one index line and one DDS per PNG, as the ripper writes them."""

    def __init__(self):
        self.calls = []

    def run(self, cmd, quiet=False, check=True, line_filter=None, **kw):
        cmd = [str(c) for c in cmd]
        self.calls.append(cmd)
        pictures, pack = Path(cmd[3]), Path(cmd[4])
        pack.mkdir(parents=True, exist_ok=True)
        pngs = sorted(pictures.glob("*.png"))
        for p in pngs:
            (pack / f"{p.stem}.dds").write_bytes(b"DDS " + bytes(124))
        lines = [f"{i:016x}\t16\t16\t18\t{p.stem}.dds" for i, p in enumerate(pngs, 1)]
        (pack / "index.tsv").write_bytes(("# key\twidth\theight\txenos_format\tfile\n" + "\n".join(lines) + "\n")
                                         .encode("utf-8"))
        return 0


def output_with_rip(root: Path) -> Path:
    data = root / "out" / "data" / "cod3"
    textures = data / "textures"
    textures.mkdir(parents=True)
    (textures / "hd_keys.tsv").write_bytes((KEYS_HEADER + "0000000000000001\t64\t64\t18\tbrick\tbrick\tdiffuse\n")
                                           .encode("utf-8"))
    (textures / "brick.png").write_bytes(b"png")
    return data


class LauncherCopyTests(unittest.TestCase):
    def test_the_launcher_gets_lists(self):
        if not (TOOL_ROOT / "lists").is_dir():
            self.skipTest("no lists/ next to the tool here")
        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp) / "out"
            (out / "data" / "cod3").mkdir(parents=True)
            p = Pipeline(BuildOptions(output_dir=str(out), work_dir=str(Path(tmp) / "work")), Log(sinks=[]),
                         threading.Event())
            p.finish()
            launcher = out / "launcher"
            for name in (user_textures.LIST_NAME, censor_builtin.REGIONS_NAME):
                self.assertTrue((launcher / "lists" / name).is_file(), name)
            # What the launcher's copy of the tool reads is the shipped list, byte for byte.
            self.assertEqual(user_textures.list_path(launcher).read_bytes(),
                             user_textures.list_path(TOOL_ROOT).read_bytes())


class PackStampTests(unittest.TestCase):
    def build(self, tmp: Path, refresh=None, bad_choice=False) -> Path:
        data = output_with_rip(tmp)
        folder = user_textures.prepare_folder(data, TOOL_ROOT)
        (folder / "brick.png").write_bytes(b"mine")
        if bad_choice:
            censor_builtin.settings_path(data).write_text("{not json", encoding="utf-8")
        patch = mock.patch.object(censor_builtin, "refresh", side_effect=refresh) if refresh else mock.patch.object(
            censor_builtin, "refresh", return_value=None)
        events = []
        with patch:
            keys = user_textures.build(tmp / "rip", data, TOOL_ROOT, 1, FakeRip(),
                                       Log(sinks=[lambda kind, text, frac: events.append((kind, text))]))
        self.assertEqual(keys, 1)   # the pack is still built from what is there
        self.events = events
        return data

    def test_a_good_build_is_stamped(self):
        with tempfile.TemporaryDirectory() as tmp:
            data = self.build(Path(tmp))
            self.assertTrue((data / user_textures.BUILT_STAMP).exists())
            self.assertIsNone(user_textures.pack_out_of_date(data))

    def test_a_failed_censor_refresh_leaves_it_unstamped(self):
        with tempfile.TemporaryDirectory() as tmp:
            data = self.build(Path(tmp), refresh=SetupError("disk full"))
            self.assertFalse((data / user_textures.BUILT_STAMP).exists())
            self.assertTrue(user_textures.pack_out_of_date(data))   # so the next Play builds it again
            self.assertTrue(any("builds it again" in t for k, t in self.events if k == "warn"))

    def test_a_damaged_censor_choice_leaves_it_unstamped(self):
        with tempfile.TemporaryDirectory() as tmp:
            data = self.build(Path(tmp), bad_choice=True)
            self.assertFalse((data / user_textures.BUILT_STAMP).exists())


class ProfileTests(unittest.TestCase):
    def test_port_hd_choices_are_kept(self):
        from c3w import x360_ports
        for pid in profiles.PORT_IDS:
            port = x360_ports.PORTS[pid]
            written = x360_ports.PlayOptions().to_settings(port)
            missing = [k for k in written if k not in profiles.SETTING_TYPES]
            self.assertEqual(missing, [], pid)
            for name in ("hd_textures", "capture_textures", "hd_build"):
                key = f"port_{pid}_{name}"
                self.assertEqual(profiles.clean_settings({key: True}), {key: True})


class CensorBoxTests(unittest.TestCase):
    """Pages._censor_builtin_load with plain stand-ins for the Tk variables."""

    class Var:
        def __init__(self, value=None):
            self.value = value

        def get(self):
            return self.value

        def set(self, value):
            self.value = value

    def page(self, out: Path):
        from c3w import gui_pages
        page = mock.Mock(spec=[])
        page.v_cb_on, page.v_cb_flags, page.v_cb_insignia, page.v_cb_state = (self.Var() for _ in range(4))
        page._cb_dirty = True
        page._out_path = lambda: out
        page._censor_builtin_show = lambda: None
        page.load = lambda: gui_pages.Pages._censor_builtin_load(page)
        return page

    def test_a_folder_with_the_censor_off_shows_the_defaults(self):
        try:
            import tkinter  # noqa: F401 - gui_pages needs it
        except ImportError:
            self.skipTest("no tkinter here")
        with tempfile.TemporaryDirectory() as tmp:
            first, second = Path(tmp) / "a", Path(tmp) / "b"
            censor_builtin.save_settings(first / "data" / "cod3",
                                         censor_builtin.Settings(flags="trans", insignia="custom",
                                                                 insignia_color="#123456"))
            page = self.page(first)
            page.load()
            self.assertEqual(page._cb_shown, {"flags": "trans", "insignia": "custom"})
            page._out_path = lambda: second   # another output folder, its censor off
            page.load()
            self.assertFalse(page.v_cb_on.get())
            self.assertEqual(page._cb_shown, {"flags": "rainbow", "insignia": "blend"})
            self.assertEqual(page._cb_colors, {"flags": "#808080", "insignia": "#808080"})
            self.assertEqual(page.v_cb_flags.get(), censor_builtin.LABELS["rainbow"])


class GuiTextTests(unittest.TestCase):
    def source(self, name: str) -> str:
        return (TOOL_ROOT / "c3w" / name).read_text(encoding="utf-8")

    def test_the_hd_count_is_read_again_when_a_port_exits(self):
        text = self.source("gui_ports.py")
        play = text[text.index("def _play_port"):]
        ended = play[play.index("def ended"):play.index("try:")]
        self.assertIn("self._port_hd_status(pid)", ended)

    def test_no_gpu_emulation_text_on_the_port_pages(self):
        for name in ("gui_ports.py", "gui_tabkit.py"):
            self.assertNotIn("GPU emulation", self.source(name), name)


class CancelTests(unittest.TestCase):
    def test_port_hd_cancel_is_cancelled(self):
        text = inspect.getsource(port_hd)
        self.assertNotIn('SetupError("canceled")', text)
        self.assertTrue(issubclass(Cancelled, Exception) and not issubclass(Cancelled, SetupError))

    def test_a_canceled_background_job_shows_no_error(self):
        try:
            from c3w import gui
        except ImportError:
            self.skipTest("no tkinter here")
        app = mock.Mock(spec=[])
        app.q = queue.Queue()
        app.log = mock.Mock()
        app.v_status = mock.Mock()
        done = threading.Event()

        def job():
            try:
                raise Cancelled()
            finally:
                done.set()
        gui.App._bg(app, job)
        self.assertTrue(done.wait(5))
        msg = app.q.get(timeout=5)
        self.assertEqual(msg[0], "set")
        self.assertEqual(msg[2], "Canceled.")
        self.assertTrue(app.q.empty())   # and no ("error", ...)


class MapPackZipTests(unittest.TestCase):
    def test_a_zip_bomb_is_refused(self):
        with tempfile.TemporaryDirectory() as tmp:
            archive = Path(tmp) / "pack.zip"
            with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED) as z:
                z.writestr("zeros.bin", bytes(8 << 20))   # 8 MB of zeros pack to a few KB
            with self.assertRaises(SetupError) as e:
                map_packs._extract_zip(archive, Path(tmp) / "out")
            self.assertIn("suspiciously", str(e.exception))
            self.assertFalse((Path(tmp) / "out" / "zeros.bin").exists())

    def test_too_much_in_all_is_refused(self):
        with tempfile.TemporaryDirectory() as tmp:
            archive = Path(tmp) / "pack.zip"
            with zipfile.ZipFile(archive, "w", zipfile.ZIP_STORED) as z:
                z.writestr("a.bin", os.urandom(4096))
            with mock.patch.object(map_packs, "MAX_ZIP_TOTAL", 1024):
                with self.assertRaises(SetupError):
                    map_packs._extract_zip(archive, Path(tmp) / "out")

    def test_an_ordinary_zip_unpacks(self):
        with tempfile.TemporaryDirectory() as tmp:
            archive = Path(tmp) / "pack.zip"
            with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED) as z:
                z.writestr("maps/mp_test.ff", os.urandom(2 << 20))   # fastfiles hardly compress
                z.writestr("readme.txt", " " * 100000)               # small and tight: allowed
            map_packs._extract_zip(archive, Path(tmp) / "out")
            self.assertEqual((Path(tmp) / "out" / "maps" / "mp_test.ff").stat().st_size, 2 << 20)


if __name__ == "__main__":
    unittest.main()
