"""Tests for the game's settings file (c3w/game_settings.py): reading
cod3.toml as the SDK does, changing only the given settings while every
other byte stays, checking values, escaping like SDK patch 0026, and not
writing while the game runs. Also checks that the setup tool's non-GUI
modules don't need Tk.

    python -m unittest discover -s COD_3_WAW_Setup-tool/tests
"""
import json
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

TOOL = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(TOOL))

from c3w import game_settings as gs  # noqa: E402
from c3w.common import SetupError  # noqa: E402

SAMPLE = (
    "# Auto-generated cvar configuration\n"
    "mnk_mode = true\n"
    'keybind_x = "R,F"   # reload\n'
    "cod3_max_fps = 85\n"
    'cod3_render_resolution = "1080p"\n'
    "fullscreen = false\n"
    "cod3_volume = 0.250000\n"
    "anisotropic_override = -1\n"
    'log_file = "C:\\\\Games\\\\COD3\\\\userdata\\\\logs\\\\cod3.log"\n'
    "\n"
    "[cod3]\n"
    "skip_movies = true\n"
)


class GameSettingsCase(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        self.out = Path(self._tmp.name)
        self.file = self.out / "cod3.toml"
        patcher = mock.patch.object(gs, "game_running", return_value=False)
        self.running = patcher.start()
        self.addCleanup(patcher.stop)

    def tearDown(self):
        self._tmp.cleanup()


class RetiredRendererTests(GameSettingsCase):
    """[rexglue-native thread2] 2026-12-01 native-only (owner 2026-12-01: "emulation is no-longer a goal, we need native
    only"): the Windows "Direct3D 12" choice is gone, and a cod3.toml that chose the emulated GPU (cod3_graphics_api,
    cod3_native_vulkan = false) is carried over to the native renderer: save() drops those lines."""

    def test_no_graphics_api_row(self):
        self.assertNotIn("cod3_graphics_api", gs.BY_KEY)
        for platform in ("linux", "windows"):
            self.assertNotIn("cod3_graphics_api", [s.key for s in gs.for_platform(platform)])
        with self.assertRaises(SetupError):
            gs.check({"cod3_graphics_api": "d3d12"})

    def test_saving_drops_a_saved_direct3d_choice(self):
        self.file.write_text(SAMPLE.replace("fullscreen = false\n",
                                            'fullscreen = false\ncod3_graphics_api = "d3d12"\n'))
        self.assertEqual(gs.retired_renderer_lines(self.out), {"cod3_graphics_api": "d3d12"})
        gs.save(self.out, {"cod3_max_fps": 144})
        text = self.file.read_text()
        self.assertNotIn("cod3_graphics_api", text)
        self.assertIn("cod3_max_fps = 144\n", text)
        # every other byte as it was
        self.assertEqual(text, SAMPLE.replace("cod3_max_fps = 85", "cod3_max_fps = 144"))
        self.assertEqual(gs.retired_renderer_lines(self.out), {})

    def test_saving_drops_native_off_and_a_table_form(self):
        # a top-level line and a [cod3] table line (graphics_api there is cod3_graphics_api, as the SDK reads it)
        self.file.write_text(SAMPLE.replace("[cod3]\n", 'cod3_native_vulkan = false\n\n[cod3]\ngraphics_api = "vulkan"\n'))
        self.assertEqual(gs.retired_renderer_lines(self.out),
                         {"cod3_native_vulkan": False, "cod3_graphics_api": "vulkan"})
        gs.save(self.out, {"cod3_volume": 50})
        text = self.file.read_text()
        self.assertNotIn("native_vulkan", text)
        self.assertNotIn("graphics_api", text)
        self.assertIn("[cod3]\nskip_movies = true\n", text)
        self.assertIn("cod3_volume = 0.500000\n", text)

    def test_nothing_to_change_but_a_retired_line_still_writes(self):
        self.file.write_text(SAMPLE.replace("mnk_mode = true\n", 'mnk_mode = true\ncod3_graphics_api = "d3d12"\n'))
        gs.save(self.out, {})
        self.assertEqual(self.file.read_text(), SAMPLE)

    def test_a_file_without_retired_lines_is_left_alone(self):
        self.file.write_text(SAMPLE)
        before = self.file.stat().st_mtime_ns
        gs.save(self.out, {})
        self.assertEqual(self.file.read_text(), SAMPLE)
        self.assertEqual(self.file.stat().st_mtime_ns, before)

    def test_loading_ignores_retired_lines(self):
        self.file.write_text(SAMPLE + 'cod3_graphics_api = "d3d12"\n')
        values = gs.load(self.out)
        self.assertNotIn("cod3_graphics_api", values)
        self.assertEqual(values["cod3_max_fps"], 85)

    def test_saving_drops_the_fxaa_line(self):
        # [rexglue-native thread2] 2026-12-07 lowspec: FXAA ran in the emulated swap only
        self.assertNotIn("swap_post_effect", gs.BY_KEY)
        self.file.write_text(SAMPLE.replace("fullscreen = false\n", 'fullscreen = false\nswap_post_effect = "fxaa"\n'))
        gs.save(self.out, {})
        self.assertEqual(self.file.read_text(), SAMPLE)

    def test_saving_drops_the_direct3d_vsync_flag(self):
        self.file.write_text(SAMPLE.replace("fullscreen = false\n",
                                            "fullscreen = false\nd3d12_allow_variable_refresh_rate_and_tearing = true\n"))
        gs.save(self.out, {"vsync": True})
        text = self.file.read_text()
        self.assertNotIn("d3d12_allow_variable_refresh_rate_and_tearing", text)
        self.assertIn("vulkan_allow_present_mode_immediate = false\n", text)
        self.assertIs(gs.load(self.out)["vsync"], True)


class TableTests(unittest.TestCase):
    def test_settings_are_well_formed(self):
        keys = [s.key for s in gs.SETTINGS]
        self.assertEqual(len(keys), len(set(keys)))
        for s in gs.SETTINGS:
            self.assertIn(s.kind, ("choice", "bool", "int"), s.key)
            self.assertTrue(s.valid(s.default), s.key)
            self.assertTrue(s.label and s.help, s.key)
            self.assertTrue(set(s.platforms) <= {"linux", "windows"}, s.key)
            if s.kind == "choice":
                self.assertIn(s.default, [v for v, _ in s.choices], s.key)
        # [rexglue-native thread2] 2026-12-01 native-only: no setting chooses the emulated GPU on either system
        for retired in gs.RETIRED_RENDERER_SETTINGS:
            self.assertNotIn(retired, gs.BY_KEY)
        for s in gs.SETTINGS:
            for value, label in (s.choices or ()):
                self.assertNotIn("d3d12", str(value).lower(), s.key)
                self.assertNotIn("direct3d", str(label).lower(), s.key)
        for key in ("cod3_render_resolution", "cod3_render_method", "cod3_render_percent", "cod3_live_resolution",
                    "cod3_aspect_ratio", "cod3_max_fps", "fullscreen", "vsync", "cod3_native_msaa",
                    "cod3_hd_textures", "cod3_shadow_quality", "cod3_skip_movies",
                    "cod3_volume", "cod3_glyph_style", "cod3_depth_of_field", "cod3_motion_blur"):
            self.assertIn(key, gs.BY_KEY)

    def test_defaults_match_the_game(self):
        d = {s.key: s.default for s in gs.SETTINGS}
        self.assertEqual(d["cod3_render_resolution"], "auto")
        self.assertEqual(d["cod3_render_method"], "native")   # the game draws every pixel itself
        self.assertEqual(d["cod3_render_percent"], 100)
        self.assertEqual(d["cod3_max_fps"], 60)
        self.assertIs(d["fullscreen"], True)
        self.assertIs(d["vsync"], False)            # the SDK allows tearing by default
        self.assertEqual(d["cod3_native_msaa"], 4)   # [rexglue-native thread2] lowspec: game/ngl_side.cpp's default
        self.assertEqual(d["cod3_shadow_quality"], "original")
        self.assertIs(d["cod3_depth_of_field"], True)   # [post-effects] the game's own look
        self.assertIs(d["cod3_motion_blur"], True)
        self.assertEqual(d["cod3_volume"], 100)
        self.assertEqual(d["cod3_glyph_style"], "auto")   # [claude-setup] each player's own controller
        self.assertEqual(d["cod3_glyph_color_mode"], "original")

    def test_check_values(self):
        gs.check({"cod3_max_fps": 144, "cod3_render_resolution": "2560x1080", "fullscreen": False,
                  "anisotropic_override": 5, "cod3_volume": 0})
        bad = [{"cod3_max_fps": 1001}, {"cod3_max_fps": -1}, {"cod3_max_fps": True}, {"cod3_max_fps": "60"},
               {"cod3_render_resolution": "100x100"}, {"cod3_render_resolution": "1080p; rm"},
               {"fullscreen": 1}, {"anisotropic_override": True}, {"anisotropic_override": 9},
               {"swap_post_effect": "msaa"}, {"vsync": "yes"}, {"cod3_volume": 101}, {"nope": 1}]
        for values in bad:
            with self.assertRaises(SetupError, msg=repr(values)):
                gs.check(values)

    def test_render_resolution_values(self):
        for size in ("4320p", "8k", "4k", "640x360", "1600x900", "15360x4320", "original"):
            gs.check({"cod3_render_resolution": size})
        gs.check({"cod3_render_method": "scaled", "cod3_render_percent": 25})
        gs.check({"cod3_render_percent": 100})
        bad = [{"cod3_render_resolution": "320x240"}, {"cod3_render_resolution": "639x360"},
               {"cod3_render_resolution": "15361x4320"}, {"cod3_render_resolution": "1920x4321"},
               {"cod3_render_resolution": "1920X1080"}, {"cod3_render_method": "fast"},
               # [rexglue-native-settings] 2026-11-11 201, was 101: the tool and the game take 25-200 since 2026-10-27
               {"cod3_render_method": ""}, {"cod3_render_percent": 24}, {"cod3_render_percent": 201},
               {"cod3_render_percent": True}, {"cod3_render_percent": "50"}]
        for values in bad:
            with self.assertRaises(SetupError, msg=repr(values)):
                gs.check(values)

    def test_custom_aspect_ratios(self):
        # From the console's 4:3 to 48:9 (game/ultrawide.h kMinAspect/kMaxAspect),
        # and "resolution": the render resolution's shape (kMatchResolution).
        for shape in ("24:10", "2.39:1", "2.39", "16:9", "48:9", "21:9", "32:9", "auto", "resolution",
                      "4:3", "16:10", "1.6", "3:2"):
            gs.check({"cod3_aspect_ratio": shape})
        for shape in ("5:4", "1:1", "49:9", "0:9", "21:0", "abc", "21:9x", "", "1" * 17, "Resolution"):
            with self.assertRaises(SetupError, msg=shape):
                gs.check({"cod3_aspect_ratio": shape})

    def test_hud_area_values(self):
        # [thread2 hudarea] 2026-12-01 16:9, full or a safe area of 50-95 percent (game/hud_area.h kMinPercent /
        # kMaxPercent); players 2-4 also "" (player 1's)
        for value in ("16:9", "full", "50%", "95%", "80", "90%"):
            gs.check({"cod3_hud_area": value})
            gs.check({"cod3_hud_area_p2": value})
        gs.check({"cod3_hud_area_p4": ""})
        for value in ("49%", "96%", "100%", "Full", "16x9", "", "80 %", "abc", "%"):
            with self.assertRaises(SetupError, msg=value):
                gs.check({"cod3_hud_area": value})
        self.assertEqual(gs.BY_KEY["cod3_hud_area"].default, "16:9")

    def test_hud_area_matches_the_game_source(self):
        """[thread2 hudarea] the default and the percent limits are the game's own (game/hud_area.{h,cpp})."""
        src = TOOL / "recomp" / "src" / "game"
        if not (src / "hud_area.cpp").is_file():
            self.skipTest("the tool's copy of the game source has no hud_area.cpp yet")
        cpp = (src / "hud_area.cpp").read_text(encoding="utf-8")
        h = (src / "hud_area.h").read_text(encoding="utf-8")
        m = re.search(r'REXCVAR_DEFINE_STRING\(cod3_hud_area, "([^"]*)"', cpp)
        self.assertEqual(m.group(1), gs.BY_KEY["cod3_hud_area"].default)
        low = int(re.search(r"kMinPercent = (\d+);", h).group(1))
        high = int(re.search(r"kMaxPercent = (\d+);", h).group(1))
        self.assertEqual((low, high), gs.HUD_AREA_PERCENT)

    def test_aspect_choices_match_f2(self):
        # The setup tool lists the same shapes, in the same order, as F2 >
        # Video > Aspect ratio (ui/hud_overlay.cpp) when the game's sources are here.
        st = next(s for s in gs.SETTINGS if s.key == "cod3_aspect_ratio")
        values = [v for v, _ in st.choices]
        self.assertEqual(values, ["auto", "resolution", "4:3", "16:10", "16:9", "21:9", "32:9"])
        f2 = Path(__file__).resolve().parents[1] / "recomp" / "src" / "ui" / "hud_overlay.cpp"
        if not f2.is_file():
            self.skipTest("the game's sources aren't next to the tests")
        text = f2.read_text(encoding="utf-8")
        m = re.search(r'const char\* v\[\] = \{"auto", cod3::kMatchResolution, ([^}]*)\}', text)
        self.assertIsNotNone(m)
        self.assertEqual(["auto", "resolution"] + re.findall(r'"([^"]+)"', m.group(1)), values)

    def test_choices_match_the_game_source(self):
        """The resolution list and limits are the game's own (game/render_resolution.h),
        when the tool's copy of the game source has them."""
        header = TOOL / "recomp" / "src" / "game" / "render_resolution.h"
        text = header.read_text(encoding="utf-8") if header.is_file() else ""
        table = re.search(r"kResolutionChoices\[\]\s*=\s*\{(.*?)\};", text, re.S)
        if not table:
            self.skipTest("the tool's copy of the game source has no kResolutionChoices yet")
        rows = re.findall(r'\{"([^"]*)",\s*"([^"]*)",\s*"[^"]*"\}', table.group(1))
        self.assertEqual(rows, [(v, label) for v, label in gs.BY_KEY["cod3_render_resolution"].choices])
        limits = dict(re.findall(r"constexpr uint32_t (k(?:Min|Max)Custom(?:Width|Height)) = (\d+);", text))
        self.assertEqual((int(limits["kMinCustomWidth"]), int(limits["kMinCustomHeight"])), gs.MIN_CUSTOM_SIZE)
        self.assertEqual((int(limits["kMaxCustomWidth"]), int(limits["kMaxCustomHeight"])), gs.MAX_CUSTOM_SIZE)
        source = header.with_suffix(".cpp").read_text(encoding="utf-8")
        method = re.search(r'REXCVAR_DEFINE_STRING\(cod3_render_method, "(\w+)".*?\.allowed\(\{(.*?)\}\)', source, re.S)
        self.assertEqual(method.group(1), gs.BY_KEY["cod3_render_method"].default)
        self.assertEqual(re.findall(r'"(\w+)"', method.group(2)),
                         [v for v, _ in gs.BY_KEY["cod3_render_method"].choices])
        percent = re.search(r"REXCVAR_DEFINE_INT32\(cod3_render_percent, (\d+),.*?\.range\((\d+), (\d+)\)",
                            source, re.S)
        st = gs.BY_KEY["cod3_render_percent"]
        self.assertEqual(tuple(int(x) for x in percent.groups()), (st.default, st.min, st.max))

    def test_post_effect_defaults_match_the_game_source(self):
        """[post-effects] Depth of field and motion blur: the same defaults as the
        game's own settings (game/post_effects.cpp), when the tool's copy has them."""
        source = TOOL / "recomp" / "src" / "game" / "post_effects.cpp"
        if not source.is_file():
            self.skipTest("the tool's copy of the game source has no post_effects.cpp yet")
        text = source.read_text(encoding="utf-8")
        for key in ("cod3_depth_of_field", "cod3_motion_blur"):
            m = re.search(rf"REXCVAR_DEFINE_BOOL\({key}, (true|false),", text)
            self.assertIsNotNone(m, key)
            self.assertIs(gs.BY_KEY[key].default, m.group(1) == "true", key)

    def test_text_settings_match_the_game_source(self):
        """[acct2-ocr] 2026-11-07 The Text language list, the text kinds and the added letters: the same values,
        order and defaults as the game's own settings (game/text_language.cpp, game/font_fill.cpp)."""
        src = TOOL / "recomp" / "src" / "game"
        if not (src / "text_language.cpp").is_file():
            self.skipTest("the tool's copy of the game source has no text_language.cpp yet")
        text = (src / "text_language.cpp").read_text(encoding="utf-8")
        lang = re.search(r'REXCVAR_DEFINE_STRING\(cod3_text_language, "([\w-]+)".*?\.allowed\(\{(.*?)\}\)', text, re.S)
        self.assertEqual(lang.group(1), gs.BY_KEY["cod3_text_language"].default)
        self.assertEqual(re.findall(r'"([\w-]+)"', lang.group(2)),
                         [v for v, _ in gs.BY_KEY["cod3_text_language"].choices])
        fill = (src / "font_fill.cpp").read_text(encoding="utf-8")
        for key in ("cod3_text_menus", "cod3_text_prompts", "cod3_text_objectives", "cod3_text_subtitles",
                    "cod3_text_loading", "cod3_text_credits", "cod3_text_film_cards", "cod3_font_fill"):
            m = re.search(rf"REXCVAR_DEFINE_BOOL\({key}, (true|false),", text + fill)
            self.assertIsNotNone(m, key)
            self.assertIs(gs.BY_KEY[key].default, m.group(1) == "true", key)

    def test_toml_string_escapes_like_patch_0026(self):
        self.assertEqual(gs.toml_string('a"b\\c\nd\x7f'), '"a\\"b\\\\c\\u000Ad\\u007F"')
        value, used = gs._parse_value(gs.toml_string('C:\\x "y"\n'))
        self.assertEqual(value, 'C:\\x "y"\n')


class LoadTests(GameSettingsCase):
    def test_no_file_gives_defaults(self):
        self.assertEqual(gs.load(self.out), {s.key: s.default for s in gs.SETTINGS})

    def test_values_from_the_file(self):
        self.file.write_text(SAMPLE, encoding="utf-8")
        v = gs.load(self.out)
        self.assertEqual(v["cod3_max_fps"], 85)
        self.assertEqual(v["cod3_render_resolution"], "1080p")
        self.assertIs(v["fullscreen"], False)
        self.assertEqual(v["cod3_volume"], 25)
        self.assertEqual(v["anisotropic_override"], -1)
        self.assertIs(v["cod3_skip_movies"], True)         # [cod3] skip_movies, as the SDK flattens it
        raw = gs.read_values(self.out)
        self.assertEqual(raw["keybind_x"], "R,F")
        self.assertEqual(raw["log_file"], "C:\\Games\\COD3\\userdata\\logs\\cod3.log")

    def test_values_that_dont_fit_give_defaults(self):
        self.file.write_text('cod3_max_fps = "fast"\nfullscreen = 3\ncod3_shadow_quality = "ultra"\n'
                             'cod3_volume = "loud"\nvulkan_allow_present_mode_immediate = false\n'
                             'swap_post_effect = """\nfxaa"""\ncod3_glyph_style = [1,\n2]\n', encoding="utf-8")
        v = gs.load(self.out)
        self.assertEqual(v["cod3_max_fps"], 60)
        self.assertIs(v["fullscreen"], True)
        self.assertEqual(v["cod3_shadow_quality"], "original")
        self.assertEqual(v["cod3_volume"], 100)
        self.assertIs(v["vsync"], True)
        self.assertNotIn("swap_post_effect", v)   # [rexglue-native thread2] lowspec: retired
        self.assertEqual(v["cod3_glyph_style"], "auto")


class SaveTests(GameSettingsCase):
    def test_only_the_given_settings_change(self):
        self.file.write_text(SAMPLE, encoding="utf-8")
        gs.save(self.out, {"cod3_max_fps": 144, "cod3_render_resolution": "2560x1080"})
        expected = SAMPLE.replace("cod3_max_fps = 85", "cod3_max_fps = 144") \
            .replace('"1080p"', '"2560x1080"')
        self.assertEqual(self.file.read_text(encoding="utf-8"), expected)

    def test_saving_what_is_there_changes_nothing(self):
        self.file.write_bytes(SAMPLE.replace("\n", "\r\n").encode("utf-8") + b"# \xff not utf-8\r\n")
        before = self.file.read_bytes()
        gs.save(self.out, gs.load(self.out))
        self.assertEqual(self.file.read_bytes(), before)

    def test_new_settings_go_before_the_first_table(self):
        self.file.write_text(SAMPLE, encoding="utf-8")
        gs.save(self.out, {"cod3_shadow_quality": "off", "cod3_skip_movies": False})
        text = self.file.read_text(encoding="utf-8")
        expected = SAMPLE.replace('cod3.log"\n\n[cod3]', 'cod3.log"\ncod3_shadow_quality = "off"\n\n[cod3]') \
            .replace("skip_movies = true", "skip_movies = false")   # changed where it was
        self.assertEqual(text, expected)
        self.assertEqual(gs.load(self.out)["cod3_shadow_quality"], "off")

    def test_crlf_files_stay_crlf(self):
        self.file.write_bytes(b"fullscreen = true\r\n")
        gs.save(self.out, {"cod3_max_fps": 30})
        self.assertEqual(self.file.read_bytes(), b"fullscreen = true\r\ncod3_max_fps = 30\r\n")

    def test_a_file_without_a_last_newline(self):
        self.file.write_bytes(b"fullscreen = true")
        gs.save(self.out, {"cod3_max_fps": 30})
        self.assertEqual(self.file.read_bytes(), b"fullscreen = true\ncod3_max_fps = 30\n")

    def test_new_file_and_defaults_not_added(self):
        gs.save(self.out, {"cod3_max_fps": 60, "fullscreen": True, "cod3_volume": 50})
        self.assertEqual(self.file.read_text(encoding="utf-8"), gs.HEADER + "cod3_volume = 0.500000\n")

    def test_vsync_writes_the_vulkan_flag_inverted(self):
        # [rexglue-native thread2] 2026-12-01 native-only: the Vulkan flag only (the window is always Vulkan's)
        gs.save(self.out, {"vsync": True})
        text = self.file.read_text(encoding="utf-8")
        self.assertIn("vulkan_allow_present_mode_immediate = false\n", text)
        self.assertNotIn("d3d12_allow_variable_refresh_rate_and_tearing", text)
        self.assertIs(gs.load(self.out)["vsync"], True)
        gs.save(self.out, {"vsync": False})
        self.assertIn("vulkan_allow_present_mode_immediate = true\n", self.file.read_text(encoding="utf-8"))

    def test_comments_after_values_stay(self):
        self.file.write_text('cod3_glyph_style = "xbox"  # my pick\n', encoding="utf-8")
        gs.save(self.out, {"cod3_glyph_style": "playstation"})
        self.assertEqual(self.file.read_text(encoding="utf-8"), 'cod3_glyph_style = "playstation"  # my pick\n')

    def test_bad_values_write_nothing(self):
        self.file.write_text(SAMPLE, encoding="utf-8")
        with self.assertRaises(SetupError):
            gs.save(self.out, {"cod3_max_fps": 144, "swap_post_effect": "bogus"})
        self.assertEqual(self.file.read_text(encoding="utf-8"), SAMPLE)

    def test_refuses_while_the_game_runs(self):
        self.file.write_text(SAMPLE, encoding="utf-8")
        self.running.return_value = True
        with self.assertRaises(SetupError):
            gs.save(self.out, {"cod3_max_fps": 144})
        self.assertEqual(self.file.read_text(encoding="utf-8"), SAMPLE)

    def test_no_output_folder(self):
        with self.assertRaises(SetupError):
            gs.save(self.out / "missing", {"cod3_max_fps": 144})


class RunningTests(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        self.proc = Path(self._tmp.name) / "proc"
        self.proc.mkdir()
        self.pid = 1000

    def tearDown(self):
        self._tmp.cleanup()

    def process(self, comm: str, *args: str) -> None:
        self.pid += 1
        d = self.proc / str(self.pid)
        d.mkdir()
        (d / "comm").write_text(comm + "\n")
        (d / "cmdline").write_bytes(b"\0".join(a.encode() for a in args) + b"\0")
        (self.proc / "self").mkdir(exist_ok=True)   # not a process

    def test_nothing_running(self):
        self.process("bash", "/bin/bash")
        self.process("python3", "python3", "launcher/cod3_waw_setup.py", "--launcher")
        self.process("vim", "vim", "cod3")                 # editing a file called cod3
        self.assertFalse(gs.game_running(proc=self.proc))

    def test_linux_game(self):
        self.process("cod3", "/games/COD3/bin/cod3")
        self.assertTrue(gs.game_running(proc=self.proc))

    def test_multiplayer_program(self):   # [acct2-main] 2026-11-28 it reads the same packs and folder
        self.process("cod3mp", "/games/COD3/bin/cod3mp")
        self.assertTrue(gs.game_running(proc=self.proc))

    def test_appimage_name_cut_to_15_characters(self):
        self.process("CoD3-x86_64.App", "/games/COD3/CoD3-x86_64.AppImage")
        self.assertTrue(gs.game_running(proc=self.proc))

    def test_windows_game_under_wine(self):
        self.process("wine64-preload", "wine64", "Z:\\games\\COD3\\bin-windows\\cod3.exe")
        self.assertTrue(gs.game_running(proc=self.proc))

    def test_names_from_the_record(self):
        out = Path(self._tmp.name) / "out"
        out.mkdir()
        (out / "cod3_waw.json").write_text(json.dumps({"cod3_exe_linux": "bin/MyGame"}))
        self.process("MyGame", "./bin/MyGame")
        self.assertFalse(gs.game_running(proc=self.proc))
        self.assertTrue(gs.game_running(out, proc=self.proc))

    def test_windows_asks_tasklist(self):
        csv_out = '"System","4","Services","0","1,234 K"\r\n"cod3.exe","7","Console","1","900,000 K"\r\n'
        with mock.patch.object(gs.common, "IS_WINDOWS", True), mock.patch.object(gs.common, "UNDER_WINE", False), \
                mock.patch.object(gs.subprocess, "run") as run:
            run.return_value = mock.Mock(stdout=csv_out)
            self.assertTrue(gs.game_running())
            args = run.call_args[0][0]
            self.assertEqual(args[0], "tasklist")
            self.assertNotIn("shell", run.call_args[1])
            run.return_value = mock.Mock(stdout='"explorer.exe","1","Console","1","1 K"\r\n')
            self.assertFalse(gs.game_running())
            run.side_effect = OSError("no tasklist")
            self.assertFalse(gs.game_running())


class NoTkTests(unittest.TestCase):
    def test_backend_modules_dont_import_tkinter(self):
        code = ("import sys; sys.modules['tkinter'] = None\n"
                "import c3w.profiles, c3w.repair, c3w.game_settings, c3w.logtools, c3w.pipeline\n"
                "print('ok')")
        r = subprocess.run([sys.executable, "-c", code], cwd=str(TOOL), capture_output=True, text=True, timeout=60)
        self.assertEqual(r.stdout.strip(), "ok", r.stderr)


class PlayerNameRuleTests(unittest.TestCase):
    """[claude-setup] 2026-11-03 Player names: World at War's color codes allowed, everything else made safe (owner:
    "these user supplied entries need to be safe guarded too"); the game's color_codes.h SanitizeName keeps the same
    rule."""

    def test_clean_player_name(self):
        c = gs.clean_player_name
        self.assertEqual(c("^1Red^2Grn^4Blu", 15), "^1Red^2Grn^4Blu")
        self.assertEqual(c("^:Rainbow", 15), "^:Rainbow")
        self.assertEqual(c('a%sb;c"d\\e', 15), "asbcde")          # format code, command end, info string signs
        self.assertEqual(c("x^y^^1z", 15), "xy^1z")                 # '^' only as a code
        self.assertEqual(c("^1^2", 15), "")                         # nothing visible: the game's own name
        self.assertEqual(c("   ", 15), "")
        self.assertEqual(c("Bob^1", 15), "Bob")                     # a code with nothing after it
        self.assertEqual(c("abcdefghijklmn^1", 15), "abcdefghijklmn")  # never half a code
        self.assertEqual(c("\x01Bob\x7f\u00e9\n", 15), "Bob")       # printable ASCII only
        self.assertEqual(c("  ^1 Bob  ", 15), "^1 Bob")
        self.assertEqual(len(c("^1" * 20 + "x", 15)), 0)            # 15 bytes of codes, nothing printed
        self.assertEqual(gs.strip_color_codes("^1R^:G^^x"), "RG^^x")

    def test_name_settings(self):
        self.assertTrue(gs._is_player_name("^1Red^2Grn^4Blu"))
        self.assertTrue(gs._is_player_name("Bob"))
        self.assertFalse(gs._is_player_name("50%"))
        self.assertFalse(gs._is_player_name("a;quit"))
        self.assertFalse(gs._is_player_name("^1"))
        self.assertFalse(gs._is_player_name("x" * 16))
        self.assertTrue(gs._is_other_player_name("^5Two"))
        self.assertFalse(gs._is_other_player_name("x" * 15))
        self.assertFalse(gs._is_other_player_name('say "hi"'))


class LowEndPresetTests(unittest.TestCase):
    """[rexglue-native thread2] 2026-12-07 lowspec: the setup tool's Low-end PC and the game's F2 Low-end PC settings
    (ui/hud_overlay.cpp ApplyLowEndPreset) set the same values, for the native renderer only."""

    # What only the emulated GPU read (owner 2026-12-07: "Nothing should be using the game's MSaa for 2x's").
    EMULATED_ONLY = ("native_2x_msaa", "swap_post_effect", "clear_memory_page_state", "vulkan_", "d3d12_",
                     "async_shader_compilation", "store_shaders", "readback_resolve", "texture_replacement_async",
                     "render_target_path", "cod3_render_method", "cod3_render_percent")

    def test_preset_values_are_valid(self):
        gs.check(gs.LOW_END_PRESET)
        self.assertEqual(gs.LOW_END_PRESET["cod3_native_msaa"], 1)

    def test_cheaper_choices_stay(self):
        defaults = {s.key: s.default for s in gs.SETTINGS}
        changes = gs.low_end_changes(defaults)
        self.assertEqual(changes, {k: v for k, v in gs.LOW_END_PRESET.items() if defaults[k] != v})
        for kept in ("original", "1280x720", "960x540", "720p"):
            self.assertNotIn("cod3_render_resolution", gs.low_end_changes({**defaults, "cod3_render_resolution": kept}))
        for changed in ("auto", "1080p", "4k", "1920x1080", "2560x1080"):
            self.assertEqual(gs.low_end_changes({**defaults, "cod3_render_resolution": changed})
                             ["cod3_render_resolution"], "720p", changed)
        for kept in (-1, 0, 1, 2):
            self.assertNotIn("anisotropic_override", gs.low_end_changes({**defaults, "anisotropic_override": kept}))
        self.assertEqual(gs.low_end_changes({**defaults, "anisotropic_override": 5})["anisotropic_override"], 2)
        self.assertEqual(gs.low_end_changes(gs.LOW_END_PRESET), {})

    def test_msaa_writes_both_names(self):
        with tempfile.TemporaryDirectory() as tmp, mock.patch.object(gs, "game_running", return_value=False):
            out = Path(tmp)
            (out / "cod3.toml").write_text("cod3_native_antialiasing = 9\n", encoding="utf-8")
            gs.save(out, {"cod3_native_msaa": 1})
            text = (out / "cod3.toml").read_text(encoding="utf-8")
            self.assertIn("cod3_native_antialiasing = 1\n", text)
            self.assertIn("cod3_native_msaa = 1\n", text)
            self.assertEqual(gs.load(out)["cod3_native_msaa"], 1)

    def test_the_game_sets_the_same_values(self):
        f2 = TOOL / "recomp" / "src" / "ui" / "hud_overlay.cpp"
        text = f2.read_text(encoding="utf-8") if f2.is_file() else ""
        table = re.search(r"static bool ApplyLowEndPreset\(\) \{.*?kChanges\[\] = \{(.*?)\n  \};", text, re.S)
        if not table:
            self.skipTest("the tool's copy of the game source has no native low-end preset")
        game = dict(re.findall(r'\{"([a-z0-9_]+)", "([^"]*)"\}', table.group(1)))
        for name in game:
            self.assertFalse(any(name.startswith(e) for e in self.EMULATED_ONLY), name)
        by_name = {n: s for s in gs.SETTINGS for n in s.names}
        tool_side = set()
        for name, value in game.items():
            s = by_name.get(name)
            if s is None:
                continue  # F2 only
            tool_side.add(s.key)
            self.assertIn(s.key, gs.LOW_END_PRESET, name)
            self.assertEqual(str(gs.LOW_END_PRESET[s.key]).lower(), value, name)
        self.assertEqual(tool_side, set(gs.LOW_END_PRESET))


class F2WindowSources:
    """The files Call of Duty 3's F2 window draws from: its own, and every one it includes (or that those include) that
    draws too. A row that moves to a file of its own is found there without a change here."""

    WINDOW = Path("ui") / "hud_overlay.cpp"
    INCLUDED = re.compile(r'^\s*#\s*include\s+"([^"]+)\.h"', re.M)
    NAMED_SETTING = re.compile(r'inline constexpr const char\* (k\w+) = "([a-z0-9_]+)";')
    NAMESPACE = re.compile(r"^namespace (?:\w+::)*(\w+) \{", re.M)

    def __init__(self, source: Path) -> None:
        self.source = source
        self.headers = set()
        self.files = self._drawing_files()

    def text(self) -> str:
        """All of them as one text. F2 passes some names as constants (post_effects::kDepthOfField): each counts as
        its string, read from the header that defines it."""
        text = "\n".join(self._read(file) for file in self.files)
        for header in sorted(self.headers):
            code = self._read(header)
            space = self.NAMESPACE.search(code)
            for name, value in self.NAMED_SETTING.findall(code) if space else ():
                text = re.sub(rf"\b(?:\w+::)*{space.group(1)}::{name}\b", f'"{value}"', text)
        return text

    def _drawing_files(self) -> list:
        found, waiting = [], [self.source / self.WINDOW]
        while waiting:
            file = waiting.pop()
            if file in found or not file.is_file() or "ImGui::" not in self._read(file):
                continue
            found.append(file)
            for name in self.INCLUDED.findall(self._read(file)):
                for folder in (self.source, file.parent):
                    waiting.append(folder / f"{name}.cpp")
                    if (folder / f"{name}.h").is_file():
                        self.headers.add(folder / f"{name}.h")
        return sorted(found)

    @staticmethod
    def _read(file: Path) -> str:
        return file.read_text(encoding="utf-8", errors="replace")


class F2ReflectsTheSetupTool(unittest.TestCase):
    """[acct2-main] 2026-11-28 (owner 12:22 "Make sure the f2 menu reflects setup-tool changes"): every setting the
    setup tool edits is in Call of Duty 3's F2 window, and a row F2 draws with one Cvar call has the setup tool's name
    for it. "Letters the game's fonts lack" was left to F2 by the setup tool (gui_pages.GS_F2_ONLY) with no F2 row, and
    five rows had other names in the two."""

    def setUp(self):
        source = TOOL / "recomp" / "src"
        if not (source / F2WindowSources.WINDOW).is_file():
            self.skipTest("the tool's copy of the game source has no F2 window")
        self.text = F2WindowSources(source).text()

    def test_post_effect_rows_through_their_constants(self):
        # [rexglue-native thread2] 2026-12-07 lowspec: the rows themselves, not only the low-end preset's table
        rows = dict((key, label) for label, key in re.findall(r'Cvar(?:Checkbox|Combo)\(\s*"([^"]+)",\s*"([a-z0-9_]+)"',
                                                              self.text))
        for key in ("cod3_depth_of_field", "cod3_motion_blur"):
            self.assertIn(key, rows, key)

    def test_every_setting_has_an_f2_row(self):
        for s in gs.SETTINGS:
            for name in (s.cvars or (s.key,)):
                self.assertIn(f'"{name}"', self.text, f"{s.key} ({name}): not in F2")

    def test_the_same_name_in_both(self):
        rows = {}
        for label, key in re.findall(r'Cvar(?:Checkbox|Combo|Slider\w*)\(\s*"([^"]+)",\s*"([a-z0-9_]+)"', self.text):
            rows.setdefault(key, set()).add(label)
        checked = 0
        for s in gs.SETTINGS:
            if s.key in rows:
                self.assertEqual(rows[s.key], {s.label}, s.key)
                checked += 1
        self.assertGreater(checked, 10)


if __name__ == "__main__":
    unittest.main()
