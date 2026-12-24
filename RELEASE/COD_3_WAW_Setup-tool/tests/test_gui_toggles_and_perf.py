"""Static and unit checks for setup-tool toggles, build option wiring, lazy camo startup, and ScrollFrame caching.

All tests run cleanly without a display server; Tk-dependent tests skip only when Tk cannot be opened.
"""
from __future__ import annotations

import ast
import sys
import tempfile
import threading
import unittest
from pathlib import Path
from unittest import mock

TOOL = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(TOOL))

from c3w import bro, build_needs, fh, upscale, x360_ports  # noqa: E402
from c3w.common import Log  # noqa: E402
from c3w.pipeline import BuildOptions, Pipeline  # noqa: E402


def _read_c3w(name: str) -> str:
    return (TOOL / "c3w" / name).read_text(encoding="utf-8")


def _method_source(filename: str, method_name: str) -> str:
    src = _read_c3w(filename)
    tree = ast.parse(src, filename=filename)
    for node in ast.walk(tree):
        if isinstance(node, ast.FunctionDef) and node.name == method_name:
            return ast.get_source_segment(src, node) or ""
    raise AssertionError(f"{method_name} not found in {filename}")


class ActiveToggleCoverageTests(unittest.TestCase):
    """Every active toggle variable must be exposed in TabKit/gui/gui_pages (no dropped overrides)."""

    def test_bro_tabkit_exposes_all_build_and_play_toggles(self) -> None:
        bro_setup = _method_source("gui_tabkit.py", "_page_bro_setup")
        for var in ("v_bro_source", "v_appimage", "v_windows", "v_install", "v_bro_hd_build",
                    "v_cleanup", "v_clear_lift_cache"):
            self.assertIn(f"self.{var}", bro_setup, f"BRO Set up missing {var}")

        bro_play = _method_source("gui_tabkit.py", "_page_bro_play")
        for var in ("v_bro_size", "v_bro_fullscreen", "v_bro_vsync", "v_bro_mute",
                    "v_bro_language", "v_bro_mouse_look", "v_bro_mouse_speed", "v_bro_level",
                    "v_bro_hd", "v_bro_save_textures", "v_bro_hd_status"):
            self.assertIn(f"self.{var}", bro_play, f"BRO Play missing {var}")
        self.assertIn("self.cb_bro_language =", bro_play)
        self.assertIn("self._bro_play_shown()", bro_play)

    def test_fh_tabkit_exposes_all_build_and_play_toggles(self) -> None:
        fh_setup = _method_source("gui_tabkit.py", "_page_fh_setup")
        for var in ("v_fh_source", "v_appimage", "v_windows", "v_install", "v_fh_hd_build",
                    "v_cleanup", "v_clear_lift_cache"):
            self.assertIn(f"self.{var}", fh_setup, f"FH Set up missing {var}")

        fh_play = _method_source("gui_tabkit.py", "_page_fh_play")
        for var in ("v_fh_size", "v_fh_fullscreen", "v_fh_vsync", "v_fh_language",
                    "v_fh_skip_films", "v_fh_hd", "v_fh_hd_status"):
            self.assertIn(f"self.{var}", fh_play, f"FH Play missing {var}")

    def test_port_tabkit_exposes_all_toggles_and_gates_dependents(self) -> None:
        port_setup = _method_source("gui_tabkit.py", "_page_port_setup")
        for var in ("self.v_linux", "self.v_appimage", "self.v_windows", "self.v_install",
                    "self.v_cleanup", "self.v_keep_sdk"):
            self.assertIn(var, port_setup, f"Port Set up missing {var}")
        self.assertIn("appimage_state", port_setup)
        self.assertIn("keep_state", port_setup)
        self.assertIn("_kit_trace_with_cleanup", port_setup)

        port_play = _method_source("gui_tabkit.py", "_page_port_play")
        for key in ('"program"', '"fullscreen"', '"fov"', '"max_fps"', '"mute"', '"skip_films"',
                    '"hd_textures"', '"capture_textures"', '"hd_build"', '"hd_status"'):
            self.assertIn(key, port_play, f"Port Play missing {key}")

    def test_cod3_pages_gate_dependents_and_invalidate_theme_look(self) -> None:
        on_theme = _method_source("gui.py", "_on_theme")
        self.assertIn("invalidate_look()", on_theme)

        update_versions = _method_source("gui.py", "_update_versions")
        self.assertIn("cb_bin_folder", update_versions)
        self.assertIn("self.v_linux.get()", update_versions)

        page_camos = _method_source("gui_pages.py", "_page_camos_gloves")
        self.assertIn("lazy=True", page_camos)

        update_states = _method_source("gui_pages.py", "_update_page_states")
        self.assertIn("update_buttons()", update_states)
        self.assertNotIn("_camos_gloves.refresh()", update_states)

        output_changed = _method_source("gui_pages.py", "_output_changed")
        self.assertIn("_camos_gloves.refresh()", output_changed)

    def test_scroll_frame_coalesces_layouts_and_reuses_look(self) -> None:
        sf = _read_c3w("scroll_frame.py")
        self.assertIn('self.bind("<Map>"', sf)
        self.assertIn("self._schedule_layout()", sf)
        self.assertIn("def invalidate_look(", sf)
        self.assertNotIn("self._fit.measure_again()", _method_source("scroll_frame.py", "_layout_in"))
        self.assertNotIn("self._fit.measure_again()", _method_source("scroll_frame.py", "_settled"))

    def test_picture_list_loads_png_directly_without_base64(self) -> None:
        src = _read_c3w("gui_camos_gloves.py")
        self.assertNotIn("base64", src)
        self.assertIn("file=str(path)", src)
        self.assertIn("self._filtered_entries", src)

    def test_clear_lift_cache_initialized_up_front(self) -> None:
        init_bro = _method_source("gui_games.py", "_init_bro_settings")
        self.assertIn("v_clear_lift_cache", init_bro)


class BuildOptionsCombinationTests(unittest.TestCase):
    """BuildOptions, PlayOptions, Pipeline, and build_needs accept every toggle combination."""

    def test_cod3_build_options_and_build_needs(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp) / "out"
            work = Path(tmp) / "work"
            for linux, windows, appimage, cleanup, keep_sdk, tracy, do_upscale, again in (
                (True, False, True, True, False, False, False, False),
                (True, True, False, True, True, True, True, True),
                (False, True, True, False, False, False, False, False),
            ):
                opts = BuildOptions(
                    cod3_source=str(tmp), output_dir=str(out), work_dir=str(work),
                    build_linux=linux, build_windows=windows, appimage=appimage,
                    cleanup=cleanup, keep_sdk=keep_sdk, tracy=tracy,
                    upscale_textures=do_upscale, upscale_from_scratch=again,
                    build_recomp=True, install_deps=False,
                )
                pipe = Pipeline(opts, Log(sinks=[]), threading.Event())
                self.assertEqual(pipe.o.appimage, appimage)
                self.assertEqual(pipe.o.keep_sdk, keep_sdk)
                self.assertEqual(pipe.o.tracy, tracy)
                self.assertEqual(pipe.o.upscale_from_scratch, again)
                needs = build_needs.check(opts)
                self.assertIsInstance(needs.line(), str)

    def test_bro_and_fh_build_and_play_options_roundtrip(self) -> None:
        bro_opts = bro.BuildOptions(
            source="disc.iso", output_dir="out", work_dir="work", jobs=4,
            install_deps=False, cleanup=True, tool_version="test",
            clear_lift_cache=True, windows=True, appimage=False, hd_build=True,
            upscale_settings=upscale.Settings(),
        )
        self.assertTrue(bro_opts.clear_lift_cache)
        self.assertTrue(bro_opts.windows)
        self.assertFalse(bro_opts.appimage)
        self.assertTrue(bro_opts.hd_build)

        bro_play = bro.PlayOptions(
            level=bro.LEVELS[0][0], size="1280x720", fullscreen=True, vsync=False,
            mouse_look=True, mouse_speed=bro.DEFAULT_MOUSE_SPEED, mute=True,
            hd_textures=True, save_textures=True, language=bro.LANGUAGES[-1][0],
        )
        self.assertEqual(bro_play.problems(), [])
        self.assertEqual(bro.PlayOptions.from_settings(bro_play.to_settings()), bro_play)

        fh_opts = fh.BuildOptions(
            source="disc.iso", output_dir="out", work_dir="work", jobs=4,
            install_deps=False, cleanup=False, tool_version="test",
            clear_lift_cache=True, windows=True, appimage=True, hd_build=True,
            upscale_settings=upscale.Settings(),
        )
        self.assertTrue(fh_opts.clear_lift_cache)
        self.assertTrue(fh_opts.appimage)
        self.assertTrue(fh_opts.hd_build)

        fh_play = fh.PlayOptions(
            fullscreen=True, vsync=False, size="1280x720",
            language=fh.LANGUAGES[0][0], skip_films=True, hd_textures=True,
        )
        self.assertEqual(fh_play.problems(), [])
        self.assertEqual(fh.PlayOptions.from_settings(fh_play.to_settings()), fh_play)

    def test_x360_port_pipeline_preserves_toggles(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp) / "out"
            work = Path(tmp) / "work"
            for pid, port in x360_ports.PORTS.items():
                opts = BuildOptions(
                    cod3_source="", output_dir=str(out), work_dir=str(work),
                    build_linux=True, build_windows=True, appimage=False,
                    cleanup=True, keep_sdk=True, install_deps=False,
                    upscale_textures=True,
                )
                pipe = x360_ports.PortPipeline(port, "", opts, Log(sinks=[]), threading.Event())
                self.assertEqual(pipe.port.id, pid)
                self.assertFalse(pipe.o.appimage)
                self.assertTrue(pipe.o.keep_sdk)
                self.assertTrue(pipe.o.build_linux)
                self.assertTrue(pipe.o.build_windows)


class CamoGuiTkTests(unittest.TestCase):
    """Behavior checks for lazy loading, PoolRows filtering/folding, and CollectionPart filtered removal."""

    def setUp(self) -> None:
        try:
            import tkinter as tk
            self.root = tk.Tk()
        except Exception as exc:
            self.skipTest(f"Tk display unavailable: {exc}")
        self.root.withdraw()
        self.addCleanup(self.root.destroy)

    def test_lazy_camos_page_skips_startup_disk_reads(self) -> None:
        from tkinter import ttk
        from c3w import camos_gloves
        from c3w.gui_camos_gloves import CamosGlovesPage

        tk_root = self.root

        class FakeApp:
            root = tk_root
            worker = None
            def _doc_path(self, _rel):
                return None
            def _out_path(self):
                return None
            def _tools_dir(self):
                return Path("nonexistent-tools")
            def _job_running(self):
                return False

        parent = ttk.Frame(self.root)
        with mock.patch.object(camos_gloves.Sources, "free_bytes", side_effect=AssertionError("eager disk_usage")):
            page = CamosGlovesPage(FakeApp(), parent, lazy=True)
            page.update_buttons()

    def test_collection_part_remove_maps_filtered_index(self) -> None:
        from tkinter import ttk
        from c3w.converters.asset_library import LibraryEntry
        from c3w.gui_camos_gloves import CollectionPart

        class FakeKind:
            TITLE = "Camos"
            ABOUT = "About"
            NAME = "camos"
            def __init__(self, _out):
                pass
            def list_state(self):
                return ("v1",)
            def entries(self):
                return [
                    LibraryEntry("id_alpha", "Alpha", "a"),
                    LibraryEntry("id_gold", "Gold", "b"),
                ]
            def count(self, n):
                return f"{n} camo(s)"
            def why_not(self):
                return ""

        started = []
        tk_root = self.root

        class FakeApp:
            root = tk_root
            def _out_path(self):
                return Path("fake-out")
            def _job_running(self):
                return False
            def _start_task(self, title, _fn, **_kw):
                started.append(title)

        parent = ttk.Frame(self.root)
        part = CollectionPart(FakeApp(), parent, FakeKind, 0)
        part._words.set("gold")
        part._run_filter()
        self.assertEqual([e.asset_id for e in part._filtered_entries], ["id_gold"])
        part._list._box.selection_set(0)
        with mock.patch("c3w.gui_camos_gloves.widgets.ask_yes_no", return_value=True) as ask_spy:
            part._remove()
        self.assertIn("Gold", ask_spy.call_args.args[2])
        self.assertEqual(started, ["Removing camos"])


if __name__ == "__main__":
    unittest.main()
