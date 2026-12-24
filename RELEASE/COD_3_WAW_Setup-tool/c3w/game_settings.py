"""The game's own settings file, <output>/cod3.toml, for the Play page.

The game reads cod3.toml when it starts and writes it from its F2 settings
window (and when it quits): one `name = value` line per setting changed from
its default, strings escaped like SDK patch 0026 does. Nested tables work too
([cod3] then `max_fps = 60` is cod3_max_fps), as the SDK reads them.

SETTINGS lists the common ones with the names, choices, ranges and defaults
of the game's source (ui/hud_overlay.cpp, game/render_resolution.cpp,
game/shadows.cpp, game/button_prompts.cpp, cod3_app.cpp and the SDK's own
settings). load() reads them; save() changes only the given ones and keeps
every other byte of the file as it was (comments, order, other settings).
save() refuses while the game runs, since the game would write over it.
The field of view isn't here: the game keeps it in userdata/cod3_config.cfg
(cg_fov), not in cod3.toml.
"""
from __future__ import annotations

import csv
import io
import os
import re
import subprocess
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any, Callable, Dict, Iterable, List, Optional, Set, Tuple

from . import common

FILE_NAME = "cod3.toml"
HEADER = "# Auto-generated cvar configuration\n"   # what the SDK starts the file with
MAX_FILE = 1024 * 1024   # bytes; the game's own file is a few KB


# Custom render sizes the game takes (kMin/MaxCustomWidth/Height in
# game/render_resolution.h; the console's r_mode uses the same limits).
MIN_CUSTOM_SIZE = (640, 360)
MAX_CUSTOM_SIZE = (15360, 4320)
# Picture shapes the game takes for cod3_aspect_ratio (game/ultrawide.h):
# from the console's own 4:3 to three 16:9 screens side by side.
MIN_ASPECT = 4 / 3
MAX_ASPECT = 48 / 9


def _is_resolution(value: Any) -> bool:
    """A size the game takes for cod3_render_resolution besides the listed
    ones: "WxH" within the custom limits, or the other names "4k" and "8k"
    (ParseResolutionChoice)."""
    if value in ("4k", "8k"):
        return True
    m = re.fullmatch(r"(\d{1,5})x(\d{1,5})", value) if isinstance(value, str) else None
    return bool(m) and MIN_CUSTOM_SIZE[0] <= int(m.group(1)) <= MAX_CUSTOM_SIZE[0] and \
        MIN_CUSTOM_SIZE[1] <= int(m.group(2)) <= MAX_CUSTOM_SIZE[1]


def _is_aspect(value: Any) -> bool:
    """A picture shape of the player's own for cod3_aspect_ratio: "W:H"
    (24:10, 2.39:1) or a number (2.39), from 4:3 to 48:9 (ParseAspect)."""
    m = re.fullmatch(r"(\d{1,5}(?:\.\d{1,4})?)(?::(\d{1,5}(?:\.\d{1,4})?))?", value) \
        if isinstance(value, str) and len(value) <= 16 else None
    if not m:
        return False
    w, h = float(m.group(1)), float(m.group(2) or 1)
    return w > 0 and h > 0 and MIN_ASPECT - 0.001 <= w / h <= MAX_ASPECT + 0.001


# [thread2 hudarea] 2026-12-01 cod3_hud_area and _p2 .. _p4 (recomp/src/game/hud_area.h): where the HUD sits in each
# player's view: "16:9" (the game's own), "full" (full width) or a safe area of 50 to 95 percent ("90%" or "90").
HUD_AREA_PERCENT = (50, 95)


def _is_hud_area(value: Any) -> bool:
    """A HUD area the game takes (hud_area.h ParseChoice): 16:9, full, or a percent from 50 to 95."""
    if value in ("16:9", "full"):
        return True
    m = re.fullmatch(r"(\d{2,3})%?", value) if isinstance(value, str) else None
    return bool(m) and HUD_AREA_PERCENT[0] <= int(m.group(1)) <= HUD_AREA_PERCENT[1]


# [claude-setup] 2026-11-03 Player names may carry World at War's color codes (owner: "names and other user supplied
# text things can inherit those various color codes. ^0-9", "rainbow code is "^:" with the colon") and are made safe
# (owner: "these user supplied entries need to be safe guarded too"). The same rule as the game's
# recomp/src/game/color_codes.h SanitizeName and the SDK's player-name patch: printable ASCII; no '"' or '\' (they
# split the game's info strings), '%' (a format code) or ';' (it ends a console command); '^' only as a code
# (^0-^9, ^:); at most max_bytes bytes, codes included; something visible left.
NAME_CODE_CHARS = "0123456789:"


def strip_color_codes(text: str) -> str:
    """The text as printed: without its ^0-^9 and ^: codes."""
    out, i = [], 0
    while i < len(text):
        if text[i] == "^" and i + 1 < len(text) and text[i + 1] in NAME_CODE_CHARS:
            i += 2
            continue
        out.append(text[i])
        i += 1
    return "".join(out)


def clean_player_name(value: str, max_bytes: int) -> str:
    """The name the game will use for `value` (empty: the game's own name). See the rule above."""
    kept, i = [], 0
    while i < len(value) and len(kept) < 256:
        c = value[i]
        if not 32 <= ord(c) <= 126 or c in '"\\%;':
            i += 1
            continue
        if c == "^":
            if i + 1 < len(value) and value[i + 1] in NAME_CODE_CHARS:
                kept += ["^", value[i + 1]]
                i += 2
            else:
                i += 1
            continue
        kept.append(c)
        i += 1
    name = "".join(kept).lstrip(" ")
    if len(name) > max_bytes:
        name = name[:max_bytes]
        if name.endswith("^"):  # a code cut in half
            name = name[:-1]
    while True:
        if name.endswith(" "):
            name = name[:-1]
        elif len(name) >= 2 and name[-2] == "^":  # a code with nothing printed after it
            name = name[:-2]
        else:
            break
    return name if strip_color_codes(name).strip(" ") else ""


def _is_player_name(value: Any) -> bool:
    """[claude-9b] A player name for user_name (SDK patch 0070): 1-15 printable ASCII
    characters (the gamertag's room). [claude-setup] 2026-11-03: the game's name rule above (codes count)."""
    if not isinstance(value, str):
        return False
    name = clean_player_name(value, 15)
    return bool(name) and name == value.strip()


def _is_other_player_name(value: Any) -> bool:
    """[claude-9b] A split-screen player's name for user_name_2..4 (SDK patch 0074): 1-14 printable
    ASCII characters (the game's session table keeps 15 bytes a name). [claude-setup] 2026-11-03: the game's
    name rule above, so color codes too (codes count)."""
    if not isinstance(value, str):
        return False
    name = clean_player_name(value, 14)
    return bool(name) and name == value.strip()


@dataclass(frozen=True)
class Setting:
    key: str                 # the name in cod3.toml (or a name of our own when `cvars` is set)
    label: str               # short label for the GUI
    help: str                # one or two plain sentences
    kind: str                # "choice", "bool" or "int"
    choices: Tuple[Tuple[Any, str], ...] = ()   # (value, label); for "int", suggested values
    min: int = 0             # for "int"
    max: int = 0
    default: Any = None
    platforms: Tuple[str, ...] = ("linux", "windows")
    # Where the value is kept when it isn't `key`: every name listed is
    # written, the first one is read. `invert`: a bool kept inverted.
    cvars: Tuple[str, ...] = ()
    invert: bool = False
    scale: int = 1           # "int" kept divided by this (volume 0-100 % as 0.0-1.0)
    also: Optional[Callable[[Any], bool]] = field(default=None, compare=False)   # other values a "choice" takes
    # [f2-menus] 2026-11-10 An "int" the game keeps as a decimal number (a DOUBLE cvar such as cod4_fov): written
    # as 90.000000, the way the game writes it.
    decimal: bool = False

    @property
    def names(self) -> Tuple[str, ...]:
        return self.cvars or (self.key,)

    def valid(self, value: Any) -> bool:
        """Whether value (as the GUI holds it) is allowed."""
        if self.kind == "bool":
            return isinstance(value, bool)
        if self.kind == "int":
            return isinstance(value, int) and not isinstance(value, bool) and self.min <= value <= self.max
        if self.kind == "choice":
            if any(type(value) is type(v) and value == v for v, _ in self.choices):
                return True
            return bool(self.also and self.also(value))
        return False


_FPS = (0, 30, 60, 85, 120, 144, 165, 200, 240, 300, 360, 500, 1000)

SETTINGS: List[Setting] = [
    # The same choices, in the same order, as kResolutionChoices in the
    # game's game/render_resolution.h (F2 and the game's Options > Video).
    Setting("cod3_render_resolution", "Render resolution",
            "How many pixels the picture has. Natively the game draws every pixel itself (no MSAA, no "
            "scaling) up to about 1920x1080; above that the graphics card draws each of the game's pixels "
            "as several. A size bigger than the screen or window is drawn at its size.",
            "choice", (("auto", "Match the screen (native)"), ("720p", "720p (1280x720)"),
                       ("1080p", "1080p (1920x1080)"), ("1440p", "1440p (2560x1440)"),
                       ("2160p", "2160p / 4K (3840x2160)"), ("4320p", "4320p / 8K (7680x4320)"),
                       ("original", "Xbox 360 original (1040x624, stretched)")),
            default="auto", also=_is_resolution),
    Setting("cod3_render_method", "How it is drawn",
            "Native: the game draws the whole picture itself, without MSAA. Scaled is the older way: at "
            "most 1280x720 with the game's own 2x MSAA, multiplied by the graphics card.",
            "choice", (("native", "Native: the game draws every pixel itself"),
                       ("scaled", "Scaled: smaller with the game's 2x MSAA, multiplied by the GPU")),
            default="native"),
    Setting("cod3_render_percent", "Resolution scale (%)",
            "The size the 3D world is drawn at. Below 100 draws fewer pixels and scales them up, for speed. "
            "Above 100 (up to 200) draws more and scales them down, for smoother edges (200 is 4x the pixels). "
            "The HUD, menus and text always stay at full size.",  # [claude-9b] 2026-10-27 owner 06:41: 200% as an option
            "int", min=25, max=200, default=100),
    Setting("cod3_live_resolution", "Change the resolution without restarting",
            "On: a new render resolution applies while the game runs. Off: it applies at the next start.",
            "bool", default=True),
    Setting("cod3_max_fps", "Frame rate limit",
            "The most frames per second the game may draw (0 = no limit). It's a cap, not a target. "
            "F2, the game's Options and com_maxfps in its console change this same setting.",
            "int", tuple((v, "No limit" if v == 0 else str(v)) for v in _FPS), min=0, max=1000, default=60),
    Setting("fullscreen", "Display mode",
            "Play in a window, or fill the whole monitor without changing its resolution (borderless).",
            "choice", ((False, "Windowed"), (True, "Fullscreen (borderless)")), default=True),
    # [claude-9b] start_in_background (SDK patch 0063) isn't listed: a launch option for testing only
    # (owner 2026-10-20), --start_in_background=true in Extra arguments (game/relaunch.h).
    Setting("vsync", "V-Sync (no tearing)",
            "Shows each new picture only when the monitor starts a new refresh, so there is no tearing. "
            "It doesn't cap the frame rate.",
            "bool", default=False, invert=True,
            # [rexglue-native thread2] 2026-12-01 native-only: the Vulkan flag only (the Direct3D 12 one is dropped
            # by save(), RETIRED_RENDERER_SETTINGS)
            cvars=("vulkan_allow_present_mode_immediate",)),
    # The same choices, in the same order, as F2 > Video > Aspect ratio
    # (ui/hud_overlay.cpp); "resolution" is kMatchResolution (game/ultrawide.h).
    Setting("cod3_aspect_ratio", "Aspect ratio",
            "The shape of the picture; the view up and down stays the game's. Wider than 16:9 shows more at "
            "the sides (the HUD and menus stay 16:9), narrower shows less. \"Match the render resolution\" "
            "takes the shape of a custom render size such as 2560x1080. F2 also takes a shape of your own "
            "(for example 24:10).",
            "choice", (("auto", "Automatic (the window's shape)"), ("resolution", "Match the render resolution"),
                       ("4:3", "4:3 (the classic TV shape)"), ("16:10", "16:10"),
                       ("16:9", "16:9 (the game's own)"), ("21:9", "21:9 (ultrawide)"),
                       ("32:9", "32:9 (super ultrawide)")), default="auto",
            also=_is_aspect),
    # [thread2 hudarea] 2026-12-01 (owner: "the player should be able to choose") the same choices and names as F2 >
    # Video > HUD area (ui/hud_overlay.cpp, game/hud_area.cpp ChoiceName); a safe area of your own typed as "80%".
    Setting("cod3_hud_area", "HUD area",
            "Where the HUD sits in your view. 16:9 centered: the game's own look (on a wider picture the sides stay "
            "free). Full width: each HUD item at its own edge or corner, as far in as the game puts it at 16:9. A "
            "safe area (type 50% to 95%): each item at the edges of that much of the view. Items keep their size "
            "and shape; menus stay 16:9 in the middle. In split screen this is player 1's and the others' unless "
            "they have their own.",
            "choice", (("16:9", "16:9 centered (the game's own)"), ("full", "Full width"),
                       ("90%", "Safe area 90%")), default="16:9", also=_is_hud_area),
    Setting("cod3_hud_area_p2", "Player 2 HUD area",
            "Split-screen player 2's own HUD area in multiplayer (as HUD area), or player 1's.",
            "choice", (("", "Player 1's"), ("16:9", "16:9 centered (the game's own)"), ("full", "Full width"),
                       ("90%", "Safe area 90%")), default="", also=_is_hud_area),
    Setting("cod3_hud_area_p3", "Player 3 HUD area",
            "Split-screen player 3's own HUD area in multiplayer (as HUD area), or player 1's.",
            "choice", (("", "Player 1's"), ("16:9", "16:9 centered (the game's own)"), ("full", "Full width"),
                       ("90%", "Safe area 90%")), default="", also=_is_hud_area),
    Setting("cod3_hud_area_p4", "Player 4 HUD area",
            "Split-screen player 4's own HUD area in multiplayer (as HUD area), or player 1's.",
            "choice", (("", "Player 1's"), ("16:9", "16:9 centered (the game's own)"), ("full", "Full width"),
                       ("90%", "Safe area 90%")), default="", also=_is_hud_area),
    # [acct2-main] 2026-11-28 (owner 12:22 "Make sure the f2 menu reflects setup-tool changes"): the five labels
    # below are F2's own now, so a setting has one name in both (F2 > VIDEO; F2 also has an MSAA row).
    # [rexglue-native thread2] 2026-12-07 lowspec (coordinator item 1): "Post-process AA" (swap_post_effect, FXAA) retired: FXAA runs in the
    # emulated GPU's swap, which the native picture never passes through; save() drops its line
    # (RETIRED_RENDERER_SETTINGS). The native renderer's anti-aliasing is MSAA, below.
    Setting("anisotropic_override", "Anisotropic filtering",
            "Keeps floors and walls sharp when you look along them at a distance.",
            "choice", ((-1, "Game default"), (0, "Off"), (1, "1x"), (2, "2x"), (3, "4x"), (4, "8x"), (5, "16x")),
            default=3),
    # [rexglue-native thread2] 2026-12-07 lowspec: F2 > VIDEO > Quality's MSAA (game/ngl_side.cpp cod3_native_msaa), the
    # native renderer's own, so the low-end preset can turn it off here too. Both names are written: the older
    # supersampling setting cod3_native_antialiasing asks for MSAA as well and the game takes the larger
    # (ngl_side.cpp MsaaAsked), and with the same number both ask for the same samples (1 none, 2 2x, 4 4x, 8 8x).
    Setting("cod3_native_msaa", "MSAA (native renderer)",
            "Real multisampling for the 3D scene: smooth edges on guns, soldiers and the world, and soft edges on "
            "leaves and fences. 4x is a good balance; 8x costs more on slower graphics cards. Off draws one sample "
            "a pixel. Never the game's own 2x MSAA. Applies after a restart.",
            "choice", ((1, "Off"), (2, "2x"), (4, "4x"), (8, "8x")), default=4,
            cvars=("cod3_native_msaa", "cod3_native_antialiasing")),
    # [rexglue-native thread2] 2026-12-01 F5 (owner 08:20 "Add a longer grass option"): F2 > VIDEO > Quality's
    # Grass distance (recomp/src/game/console_budgets.cpp); it replaces cod3_grass_patches (see load()).
    Setting("cod3_grass_distance", "Grass distance",
            "Console: the grass the Xbox 360 draws, the 88 patches nearest you, out to 2000 units; its far edge "
            "moves as you turn where grass is dense. Long: every patch in view is drawn, out to the level's own "
            "grass distance and never less far than Console, so the grass reaches farther and its edge holds still "
            "as you turn; it costs frame time on maps with a lot of grass. The same in every player's view. "
            "Applies from the next level or map.",
            "choice", (("console", "Console"), ("long", "Long")), default="console"),
    Setting("cod3_shadow_quality", "Shadow quality",   # [acct2-main] 2026-11-28 F2's
            "Shadows of soldiers, vehicles and other moving things. Off removes them and keeps the "
            "sunlight.",
            "choice", (("original", "Original"), ("off", "Off")), default="original"),
    # [post-effects] The game's own depth of field and motion blur
    # (recomp/src/game/post_effects.h); campaign and multiplayer.
    Setting("cod3_depth_of_field", "Depth of field",
            "The blurred background the game draws while you aim, where a mission or map uses it. "
            "Off keeps the whole picture sharp.", "bool", default=True),
    Setting("cod3_motion_blur", "Motion blur",
            "The screen trails the game shows at some moments, the echo of a hit, a fall or an explosion "
            "included. Off never draws them.", "bool", default=True),
    Setting("cod3_hd_textures", "HD textures (waifu2x)",
            "Use the HD texture pack this tool made, when it is there.", "bool", default=True),
    Setting("cod3_user_textures", "Your own textures (insignia censor)",   # [acct2-main] 2026-11-28 F2's
            "Use the texture pack built from the insignia censor (Textures page) and your own pictures, when it is "
            "there.", "bool", default=True),
    # [rexglue-native thread2] 2026-12-01 native-only (owner 2026-12-01: "emulation is no-longer a goal, we need native
    # only"): the Windows "Graphics API" row (Direct3D 12 drew through the emulated GPU) is gone; the game draws with
    # its native Vulkan renderer on both systems. A saved choice is dropped (RETIRED_RENDERER_SETTINGS, save()).
    Setting("cod3_skip_movies", "Skip cutscenes automatically",   # [acct2-main] 2026-11-28 F2's
            "Skips the logos, the briefing films and the level intros as soon as the game allows it.",
            "bool", default=False),
    # [claude-9b-think] 2026-10-27 UNTESTED (owner 13:19-13:21) the campaign's scripted scenes' black bars, the skip
    # prompt's place and the hold to skip (recomp/src/game/ultrawide.cpp, cutscene_skip.cpp; F2 > Game).
    Setting("cod3_letterbox", "Black bars in in-game cutscenes",   # [acct2-main] 2026-11-28 F2's
            "The black bars at the top and bottom of the screen during the campaign's scripted in-game scenes. "
            "Off: the scene fills the screen.", "bool", default=True),
    Setting("cod3_skip_prompt_position", "Skip prompt position",
            "Where \"SPACE Skip\" shows while a briefing can be skipped. The corner keeps it out of the "
            "subtitles' way.",
            "choice", (("corner", "Bottom-right corner"), ("bottom_center", "Bottom center")), default="corner"),
    Setting("cod3_skip_hold_ms", "Hold to skip (ms)",
            "How long the skip key or the controller's A is held to skip a briefing; letting go early cancels. "
            "0: a press skips at once.",
            "int", ((0, "0 (a press skips)"), (500, "500"), (1000, "1000"), (2000, "2000")), min=0, max=5000,
            default=1000),
    Setting("cod3_volume", "Master volume",
            "Everything the game plays, in percent. Music, effects and voices have their own sliders in "
            "the game's Options.", "int", min=0, max=100, default=100, scale=100),
    # [voice] game/voice_language.h; the other languages come from another disc (c3w/voices.py)
    Setting("cod3_voice_language", "Voices",
            "The language the soldiers speak in the campaign, its films and multiplayer. German, French, "
            "Spanish and Italian need that disc's voices: Add voices from another disc (multiplayer has "
            "German and French only). "
            # [setup-layout] 2026-11-24 (coord2/kb1/KLOADBANK-EU-MP.md): eu_mp's bank loader (0x824AE320) never reads
            # the game's language and always loads slot 2, so Voices can't choose there.
            "Multiplayer built from the French/Spanish/Italian disc always plays that disc's own multiplayer "
            "voices: Voices doesn't change them. "
            # [acct2-ocr] 2026-11-07 (owner 10:32 "the audio switching still seems broken"): when a change is heard
            "Changed during a mission, the soldiers follow within seconds; a level whose sound memory can't "
            "hold the new voice beside its own sounds (German, most often) changes when a mission is next started "
            "or loaded. Films follow from the next film, multiplayer from the next map. "
            # [acct2-ocr] 2026-11-07 the text has its own setting now (it said "The text stays as it is.")
            "The text and subtitles have their own setting: Text, below. "
            # [setup-layout] 2026-11-24 Console language folded into Voices (console_language_for)
            "The films and, on the French/Spanish/Italian disc, the game's own text follow it too. On that disc "
            "pick French, Spanish or Italian here: the game's own voices are silent there until one is picked.",
            "choice", (("disc", "The game's own"), ("en", "English"), ("de", "German"), ("fr", "French"),
                       ("es", "Spanish"), ("it", "Italian")), default="disc"),
    # The SDK's own setting (XGetLanguage): Xbox 360 language numbers. [setup-layout] 2026-11-24 (owner 11:12 "having
    # three different selections is supr confusing", 11:12:58 "Allow for two selections. One for voices and the
    # other for text."): no row of its own in the setup tool any more; saving Voices sets it (console_language_for,
    # below), so the films and the Fr/Es/It disc follow Voices. F2 > LANGUAGE still has it.
    Setting("user_language", "Console language",
            "The language the game is told the console uses. The setup tool sets it from Voices: it picks the "
            "films' sound and, on the French/Spanish/Italian disc, the soldiers' language and the text.",
            "choice", ((1, "English"), (3, "German"), (4, "French"), (5, "Spanish"), (6, "Italian")),
            default=1),
    # [acct2-ocr] 2026-11-07 (owner 09:49: "the setup tool audio and subtle options need to reflect our changes"): the
    # text's language and what it covers, as F2 > LANGUAGE > Text has them (recomp/src/game/text_language.cpp,
    # game/font_fill.cpp). cod3mp takes them from cod3.toml too, so they're for both programs.
    Setting("cod3_text_language", "Text",
            "The language of the game's text: menus, button prompts, objectives, subtitles, loading screens and "
            "credits, in both the campaign and multiplayer. The game's own is the disc's text. It can be changed "
            "while playing too (F2 > LANGUAGE > Text, which also picks the kinds of text that follow it); the texts "
            "on screen change as the game asks for them again.",  # [acct2-decomp] 2026-11-21 was F2 > Sound > Text
            "choice", (("disc", "The game's own"), ("en-US", "English (United States)"),
                       ("en-GB", "English (United Kingdom)"), ("fr-FR", "Français (France)"),
                       ("fr-CA", "Français (Canada)"), ("fr-BE", "Français (Belgique)"), ("de-DE", "Deutsch"),
                       ("it-IT", "Italiano"), ("es-ES", "Español (España)"), ("es-419", "Español (Latinoamérica)"),
                       ("pt-BR", "Português (Brasil)"), ("pt-PT", "Português (Portugal)"), ("ru-RU", "Russian"),
                       ("zh-Hans", "Chinese (Simplified)"), ("zh-Hant-TW", "Chinese (Traditional, Taiwan)"),
                       ("zh-Hant-HK", "Chinese (Traditional, Hong Kong)"), ("ja-JP", "Japanese"),
                       ("ko-KR", "Korean")), default="disc"),
    # [acct2-ocr] F2 > LANGUAGE > Text by kind: each kind in the language above, or off for the game's own text.
    Setting("cod3_text_subtitles", "Subtitles in that language",
            "The subtitles and the soldiers' lines on screen in the Text language. Off: the game's own text.",
            "bool", default=True),
    Setting("cod3_text_menus", "Menus in that language",
            "The menus and the interface in the Text language. Off: the game's own text.", "bool", default=True),
    Setting("cod3_text_prompts", "Prompts in that language",
            "The button prompts and hints in the Text language. Off: the game's own text.", "bool", default=True),
    Setting("cod3_text_objectives", "Objectives in that language",
            "The mission objectives in the Text language. Off: the game's own text.", "bool", default=True),
    Setting("cod3_text_loading", "Loading screens in that language",
            "The loading screens and tips in the Text language. Off: the game's own text.", "bool", default=True),
    Setting("cod3_text_credits", "Credits in that language",
            "The credits in the Text language. Off: the game's own text.", "bool", default=True),
    Setting("cod3_text_film_cards", "Film title cards in that language",
            "The English title cards burned into the mission films, shown in the Text language over the film.",
            "bool", default=True),
    Setting("cod3_font_fill", "Letters the game's fonts lack",
            "Adds the letters and signs French, German, Spanish and Portuguese need that the game's own fonts "
            "lack (« » „ “ ‘ ’ – ª º Ã Õ), drawn from the fonts' own letters. Off: plain stand-ins (\" for «). "
            "The game reads it when it starts.",
            "bool", default=True),
    # [claude-9b] The SDK's own setting (SDK patch 0070): the gamertag the game is given.
    Setting("user_name", "Player name",
            "Your name in the game, up to 15 characters: the name others see in multiplayer. Pick the "
            "profile's own or type a name. ^0-^9 color the letters after them as in World at War (^1 red, ^2 green, "
            "^3 yellow, ^4 blue, ^5 cyan, ^6 orange, ^7 white, ^8 and ^9 the team colors) and ^: makes them a "
            "rainbow; codes count in the 15. The game reads it when it starts.",
            "choice", (("", "The profile's own (User)"),), default="", also=_is_player_name),
    # [claude-9b] SDK patch 0074: split-screen players 2-4 in multiplayer.
    Setting("user_name_2", "Player 2 name",
            "Split-screen player 2's name in multiplayer, up to 14 characters; ^0-^9 and ^: colors as for "
            "Player name (codes count). The game reads it when it starts.",
            "choice", (("", "The game's own (Player 2)"),), default="", also=_is_other_player_name),
    Setting("user_name_3", "Player 3 name",
            "Split-screen player 3's name in multiplayer, up to 14 characters; ^0-^9 and ^: colors as for "
            "Player name (codes count). The game reads it when it starts.",
            "choice", (("", "The game's own (Player 3)"),), default="", also=_is_other_player_name),
    Setting("user_name_4", "Player 4 name",
            "Split-screen player 4's name in multiplayer, up to 14 characters; ^0-^9 and ^: colors as for "
            "Player name (codes count). The game reads it when it starts.",
            "choice", (("", "The game's own (Player 4)"),), default="", also=_is_other_player_name),
    # [claude-setup] 2026-11-03 (owner: split-screen glyphs independent of each other): "auto", the game's default
    # (each player sees the buttons of the controller in their own hands), was missing, so the tool showed
    # Xbox 360 and could only write one style for everyone; "nintendo" too.
    Setting("cod3_glyph_style", "Controller button style",
            "How the game's prompts show controller buttons: each player's own controller (split screen too), "
            "or one style for everyone.",
            "choice", (("auto", "Each player's own controller"), ("xbox", "Xbox 360 (the game's own)"),
                       ("playstation", "PlayStation 4 / 5"),
                       ("playstation2", "PlayStation 2"),  # [claude-9b-think] 2026-10-27 (owner 12:33)
                       ("nintendo", "Nintendo Switch"), ("gamecube", "GameCube")), default="auto"),
    # [claude-9b-think] 2026-10-27 (owner 12:35) our controller button pictures in the buttons' own colors.
    # [claude-setup] 2026-11-03 (owner: by default the buttons as the original, a toggle for customized colors,
    # "also add rainbow option"): was the cod3_glyph_colors checkbox (off: the gold key-cap style).
    Setting("cod3_glyph_color_mode", "Button colors",
            "The colors of the prompts' button pictures: like the controller's own (the key caps in the game's "
            "gold), your own colors (set in the game's F2 > Interface > Prompts), slowly round the rainbow, stepping "
            "through World at War's ^ colors like its rainbow names, or the gold key-cap style for controller "
            "buttons too.",
            "choice", (("original", "Original (like the controller's own)"), ("custom", "Custom (set in F2)"),
                       ("rainbow", "Rainbow (smooth)"),
                       ("rainbow_codes", "Rainbow (^ colors)"),  # [claude-setup] 2026-11-03 "Both as choices"
                       ("gold", "Gold, like the key caps")), default="original"),
    # The buttons that are held or pressed, both programs, in the same words as the game's Options and F2.
    # [sens-1222] 2026-12-22 (owner: "That option needs a complete audit ... including the wording change"): each row
    # names its button (it was "Use: hold or press" alone, taken for sprint's).
    Setting("cod3_sprint_toggle", "Sprint button",
            "Hold: you sprint while the button is held. Tap or hold: a short tap also keeps you sprinting until you "
            "stop, aim, fire, crouch or tap again. Split-screen players 2 to 4 choose their own in the game.",
            "choice", ((False, "Hold"), (True, "Tap or hold")), default=False),
    Setting("cod3_use_hold_ms", "Use on controller",
            "How long the controller's Use button is held to pick up a weapon or ammo, man a gun or get into a "
            "vehicle. The same button reloads, so a shorter press reloads; as a press it takes what is in reach and "
            "reloads only when nothing is. The hints say \"Press\" or \"Press and hold\" to match. Planting a "
            "charge or opening a gate keeps its own time. Split-screen players 2 to 4 choose their own in the game.",
            "int", ((0, "Press"), (100, "Hold 100 ms"), (-1, "Hold 250 ms (the game's)"), (500, "Hold 500 ms")),
            min=-1, max=1000, default=-1),
    Setting("cod3_use_hold_kbm_ms", "Use on keyboard",
            "The same for the keyboard's Use key. A press, because reloading has a key of its own.",
            "int", ((-2, "Not picked (a press, or the time picked for the controller)"), (0, "Press"), (100, "Hold 100 ms"),
                    (250, "Hold 250 ms"), (500, "Hold 500 ms")),
            min=-2, max=1000, default=-2),
]
BY_KEY: Dict[str, Setting] = {s.key: s for s in SETTINGS}


# [rexglue-native thread2] 2026-12-07 lowspec (owner: "Also our low PC spec is EXTREMELY out of date. Nothing should be
# using the game's MSaa for 2x's."): the game's F2 > VIDEO "Low-end PC settings" (recomp/src/ui/hud_overlay.cpp
# ApplyLowEndPreset), for the rows this tool has; the game's button also sets what only F2 has (Output scaling,
# the game's own MSAA off, split-screen grass, the CPU waits, native code, test checks). The same values in both
# (tests/test_game_settings.py LowEndPresetTests). Every one is for the whole screen, on Windows and Linux alike.
LOW_END_PRESET: Dict[str, Any] = {
    "cod3_render_resolution": "720p",   # the native picture is drawn at this size (1080p: 2.25x the pixels)
    "cod3_native_msaa": 1,              # MSAA off: one sample a pixel (4x: four times the 3D scene's traffic)
    "anisotropic_override": 2,          # 2x: half the texture reads of the default 4x; natively "Game default" is none
    "cod3_hd_textures": False,          # the HD pack takes about 4x the texture memory
    "cod3_shadow_quality": "off",       # no dynamic shadow maps, the game's or the native renderer's
    "cod3_grass_distance": "console",   # the console's 88 grass patches
    "cod3_depth_of_field": False,       # the game's full-screen blur passes
    "cod3_motion_blur": False,
}
# Anisotropic filtering values the native renderer draws with one sample (Game default, Off, 1x): already cheaper.
_ONE_SAMPLE_ANISOTROPY = (-1, 0, 1)


def _render_height(value: Any) -> Optional[int]:
    """The height of a cod3_render_resolution value, or None (Match the screen, Xbox 360 original, unknown)."""
    named = {"720p": 720, "1080p": 1080, "1440p": 1440, "2160p": 2160, "4320p": 4320, "4k": 2160, "8k": 4320}
    if value in named:
        return named[value]
    m = re.fullmatch(r"(\d{1,5})x(\d{1,5})", value) if isinstance(value, str) else None
    return int(m.group(2)) if m else None


def low_end_changes(current: dict) -> dict:
    """The settings LOW_END_PRESET changes in `current` (the form's values), as the game's button does: a choice
    already cheaper is kept (Xbox 360 original or a size up to 720 lines; Anisotropic filtering that draws one sample)."""
    changes = {}
    for key, value in LOW_END_PRESET.items():
        before = current.get(key, BY_KEY[key].default)
        if before == value and type(before) is type(value):
            continue
        if key == "cod3_render_resolution":
            height = _render_height(before)
            if before == "original" or (height is not None and height <= 720):
                continue
        if key == "anisotropic_override" and before in _ONE_SAMPLE_ANISOTROPY and not isinstance(before, bool):
            continue
        changes[key] = value
    return changes


# [f2-menus] 2026-11-10 The functions below also take another game's settings (c3w/x360_ports.py: World at War,
# Call of Duty 2 and Call of Duty 4 keep theirs in <program>.toml the same way): `settings` a list of Setting,
# `file_name` the file in out_dir, `exes` / `names` the game's program names. Left out, everything is Call of Duty
# 3's, as before.
# [setup-layout] 2026-11-24 (owner 11:31 "it should be portable."; chose "Both"): Call of Duty 3 keeps its settings,
# saves and log in its own folder, always (recomp/src/user_root.h Pick); a folder it can't write ends the game with a
# message. The 2026-11-16 version moved them to a folder of the player's own instead; fallback_roots names those
# folders, only to say where such files are. The setup tool checks the folder before Build and Play
# (portable_problem), so the player hears it before anything starts.
def _writable(folder: Path) -> bool:
    """As user_root.h Writable: a probe file written and removed. Unlike the game it makes no folder: a folder that
    isn't there yet is probed at its nearest folder that is."""
    folder = Path(folder)
    while not folder.is_dir() and folder.parent != folder:
        folder = folder.parent
    probe = folder / f".write-test-{os.getpid()}"
    try:
        probe.write_bytes(b"x")
        probe.unlink()
        return True
    except OSError:
        return False


def fallback_roots() -> List[Path]:
    """The folders the 2026-11-16 game moved the player's files to (user_root.h FallbackCandidates), best first."""
    out: List[Path] = []
    if common.IS_WINDOWS:
        for name in ("LOCALAPPDATA", "TEMP"):
            if os.environ.get(name):
                out.append(Path(os.environ[name]) / "CoD3-recomp")
        return out
    for name, sub in (("XDG_DATA_HOME", ("cod3-recomp",)), ("HOME", (".local", "share", "cod3-recomp")),
                      ("XDG_RUNTIME_DIR", ("cod3-recomp",))):
        value = os.environ.get(name, "")
        if value.startswith("/"):   # XDG: absolute paths only, as the game
            out.append(Path(value).joinpath(*sub))
    if hasattr(os, "getuid"):
        out.append(Path("/tmp") / f"cod3-recomp-{os.getuid()}")
    return out


def earlier_files() -> Optional[Path]:
    """The folder holding settings and saves an earlier version moved out of the game folder, if there is one."""
    return next((c for c in fallback_roots() if (c / "userdata").exists() or (c / FILE_NAME).exists()), None)


def portable_problem(out_dir: Path) -> Optional[str]:
    """Why Call of Duty 3 can't keep its files in `out_dir` (it can't be written), or None when it can."""
    if _writable(Path(out_dir) / "userdata" / "logs"):
        return None
    why = (f"Call of Duty 3 keeps its settings, saves and log in its own folder, and {out_dir} can't be written "
           "(read-only, or a folder such as Program Files or one Windows Security protects). Pick an output folder "
           "of your own, for example in your home folder.")
    earlier = earlier_files()
    if earlier is not None:
        why += (f" Settings and saves from an earlier version are in {earlier}: copy its userdata folder and .toml "
                "files into the new game folder.")
    return why


def settings_file(out_dir: Path, file_name: str = FILE_NAME) -> Path:
    return Path(out_dir) / file_name


def for_platform(platform: str) -> List[Setting]:
    """The settings that apply to "linux" or "windows"."""
    return [s for s in SETTINGS if platform in s.platforms]


# ---------------------------------------------------------------------------
# Reading TOML (the part of it a settings file uses)
# ---------------------------------------------------------------------------
_PART = r'(?:[A-Za-z0-9_-]+|"(?:[^"\\\n]|\\.)*"|\'[^\'\n]*\')'
_KEY_LINE = re.compile(r"^([ \t]*)(" + _PART + r"(?:[ \t]*\.[ \t]*" + _PART + r")*)([ \t]*=[ \t]*)")
_TABLE = re.compile(r"^[ \t]*\[([^\[\]]*)\][ \t]*(?:#.*)?$")
_ARRAY_TABLE = re.compile(r"^[ \t]*\[\[")
_REST = re.compile(r"[ \t]*(?:#.*)?$")
_ESCAPES = {"b": "\b", "t": "\t", "n": "\n", "f": "\f", "r": "\r", '"': '"', "\\": "\\"}


def _key_name(text: str) -> str:
    """A dotted key or table name joined with "_", as the SDK flattens them."""
    parts = re.findall(_PART, text)
    out = []
    for p in parts:
        if p.startswith('"'):
            p = _unescape(p[1:-1])
        elif p.startswith("'"):
            p = p[1:-1]
        out.append(p)
    return "_".join(out)


def _unescape(s: str) -> str:
    out, i = [], 0
    while i < len(s):
        c = s[i]
        if c != "\\" or i + 1 >= len(s):
            out.append(c)
            i += 1
            continue
        e = s[i + 1]
        if e in _ESCAPES:
            out.append(_ESCAPES[e])
            i += 2
        elif e in "uU":
            n = 4 if e == "u" else 8
            try:
                out.append(chr(int(s[i + 2:i + 2 + n], 16)))
            except (ValueError, OverflowError):
                raise ValueError("bad escape") from None
            i += 2 + n
        else:
            raise ValueError("bad escape")
    return "".join(out)


def _parse_value(text: str) -> Tuple[Any, int]:
    """A one-line TOML value at the start of text: (value, characters used).
    ValueError for anything else (arrays, tables, multi-line strings)."""
    if text.startswith(('"""', "'''")):
        raise ValueError("multi-line string")
    if text.startswith('"'):
        m = re.match(r'"((?:[^"\\\n]|\\.)*)"', text)
        if not m:
            raise ValueError("unterminated string")
        return _unescape(m.group(1)), m.end()
    if text.startswith("'"):
        m = re.match(r"'([^'\n]*)'", text)
        if not m:
            raise ValueError("unterminated string")
        return m.group(1), m.end()
    m = re.match(r"(true|false)(?![A-Za-z0-9_])", text)
    if m:
        return m.group(1) == "true", m.end()
    m = re.match(r"[+-]?(?:inf|nan)(?![A-Za-z0-9_])", text)
    if m:
        return float(m.group(0)), m.end()
    m = re.match(r"0x[0-9A-Fa-f_]+|0o[0-7_]+|0b[01_]+", text)
    if m:
        return int(m.group(0).replace("_", ""), 0), m.end()
    m = re.match(r"[+-]?\d[\d_]*(\.\d[\d_]*)?([eE][+-]?\d[\d_]*)?", text)
    if m:
        number = m.group(0).replace("_", "")
        return (float(number) if (m.group(1) or m.group(2)) else int(number)), m.end()
    raise ValueError("not a value")


@dataclass
class _Line:
    name: Optional[str] = None     # the flattened setting name of a `key = value` line
    value: Any = None
    start: int = 0                 # where the value starts and ends in the line
    end: int = 0
    header: bool = False           # a [table] line


def _scan(lines: List[str]) -> List[_Line]:
    """What each line is. Lines that aren't simple `key = value` lines are
    left alone (and their settings unread)."""
    out: List[_Line] = []
    prefix: Optional[str] = ""
    skip_until: Optional[str] = None
    for raw in lines:
        line = raw.rstrip("\r\n")
        info = _Line()
        out.append(info)
        if skip_until:   # inside a multi-line string or array
            if skip_until in line:
                skip_until = None
            continue
        if _ARRAY_TABLE.match(line):
            info.header, prefix = True, None   # [[array of tables]]: not settings
            continue
        m = _TABLE.match(line)
        if m:
            info.header, prefix = True, _key_name(m.group(1).strip())
            continue
        m = _KEY_LINE.match(line)
        if not m or prefix is None:
            continue
        rest = line[m.end():]
        if rest.startswith(('"""', "'''")):
            if rest.count(rest[:3]) < 2:
                skip_until = rest[:3]
            continue
        if rest.startswith(("[", "{")):
            if rest.count(rest[0]) > rest.count("]" if rest[0] == "[" else "}"):
                skip_until = "]" if rest[0] == "[" else "}"
            continue
        try:
            value, used = _parse_value(rest)
        except ValueError:
            continue
        if not _REST.match(rest[used:]):
            continue
        name = _key_name(m.group(2))
        info.name = f"{prefix}_{name}" if prefix else name
        info.value, info.start, info.end = value, m.end(), m.end() + used
    return out


def _read_text(path: Path) -> str:
    """The file's text; bytes that aren't UTF-8 are kept as they are."""
    try:
        if path.stat().st_size > MAX_FILE:
            raise common.SetupError(f"{path.name} is too big to be the game's settings file.")
        return path.read_bytes().decode("utf-8", "surrogateescape")
    except FileNotFoundError:
        return ""
    except OSError as e:
        raise common.SetupError(f"Couldn't read {path.name}: {e.strerror or e}") from None


def read_values(out_dir: Path, file_name: str = FILE_NAME) -> Dict[str, Any]:
    """Every simple `name = value` setting in cod3.toml, by flattened name
    (the last one wins, as when the game reads it)."""
    lines = _read_text(settings_file(out_dir, file_name)).splitlines(keepends=True)
    return {info.name: info.value for info in _scan(lines) if info.name}


# ---------------------------------------------------------------------------
# Settings <-> TOML values
# ---------------------------------------------------------------------------
def _from_toml(s: Setting, raw: Any) -> Any:
    """A file value as the GUI holds it, or None when it doesn't fit s."""
    if s.kind == "bool" or (s.kind == "choice" and isinstance(s.default, bool)):
        if isinstance(raw, str) and raw in ("true", "false"):
            raw = raw == "true"
        if not isinstance(raw, bool):
            return None
        return (not raw) if s.invert else raw
    if s.kind == "int" or (s.kind == "choice" and isinstance(s.default, int)):
        if isinstance(raw, str) and re.fullmatch(r"[+-]?\d+(\.\d+)?", raw.strip()):
            raw = float(raw)
        if isinstance(raw, bool) or not isinstance(raw, (int, float)) or raw != raw:
            return None
        value = raw * s.scale
        if abs(value - round(value)) > 1e-6 and s.scale == 1:
            return None
        return int(round(value))
    return raw if isinstance(raw, str) else None


def _to_toml(s: Setting, value: Any) -> str:
    """The value as TOML text for the file."""
    if isinstance(value, bool):
        return "true" if (value != s.invert) else "false"
    if isinstance(value, int):
        if s.scale != 1 or s.decimal:
            return f"{value / s.scale:.6f}"   # as the game writes a decimal setting
        return str(value)
    return toml_string(str(value))


def toml_string(value: str) -> str:
    """A TOML basic string, escaped like SDK patch 0026 (TomlString):
    quotes, backslashes and control characters, so a value can't break the
    file or add lines to it."""
    out = ['"']
    for c in value:
        if c == '"':
            out.append('\\"')
        elif c == "\\":
            out.append("\\\\")
        elif ord(c) < 0x20 or ord(c) == 0x7F:
            out.append(f"\\u{ord(c):04X}")
        else:
            out.append(c)
    out.append('"')
    return "".join(out)


def load(out_dir: Path, settings: Optional[Iterable[Setting]] = None, file_name: str = FILE_NAME) -> dict:
    """Every Setting's value from cod3.toml, as the GUI shows it (defaults
    for settings that aren't in the file or don't fit)."""
    found = read_values(out_dir, file_name)
    result = {}
    for s in (SETTINGS if settings is None else settings):
        value = None
        raw = next((found[n] for n in s.names if n in found), None)
        if raw is not None:
            value = _from_toml(s, raw)
        result[s.key] = value if value is not None and s.valid(value) else s.default
    # [rexglue-native thread2] 2026-12-01 F5: a file the game hasn't carried over yet shows what it will make of it
    # (console_budgets.cpp MigrateGrassSetting): a saved cod3_grass_patches above 88 is "long", unless
    # cod3_grass_distance is saved too.
    old_grass = found.get("cod3_grass_patches")
    if "cod3_grass_distance" in result and "cod3_grass_distance" not in found and old_grass is not None:
        patches = _from_toml(_RETIRED_GRASS, old_grass)
        if patches is not None:
            result["cod3_grass_distance"] = "long" if patches > 88 else "console"
    return result


# [rexglue-native thread2] 2026-12-01 native-only: settings that chose the emulated GPU, retired in the game
# (recomp/src/ui/hud_overlay.cpp cod3_graphics_api, game/ngl_side.cpp cod3_native_vulkan). The game drops a saved value
# at its start; save() drops the line too, whatever its value, so a file the tool writes never asks for emulation.
# The Direct3D 12 backend's V-Sync flag goes the same way: vsync writes only the Vulkan one now (the window is always
# Vulkan's, the host backend's presenter), so a d3d12_allow_variable_refresh_rate_and_tearing line is dropped too.
# [rexglue-native thread2] 2026-12-07 lowspec: and swap_post_effect, the emulated swap's FXAA (nothing reads it natively).
RETIRED_RENDERER_SETTINGS = ("cod3_graphics_api", "cod3_native_vulkan",
                             "d3d12_allow_variable_refresh_rate_and_tearing", "swap_post_effect")


def retired_renderer_lines(out_dir: Path, file_name: str = FILE_NAME) -> Dict[str, Any]:
    """The retired renderer settings cod3.toml still has (name: value), which save() drops."""
    found = read_values(out_dir, file_name)
    return {name: found[name] for name in RETIRED_RENDERER_SETTINGS if name in found}


# The game's grass count before 2026-12-01, read only to carry it over (load()).
_RETIRED_GRASS = Setting("cod3_grass_patches", "", "", "int", min=88, max=1024, default=88)


def check(values: dict, settings: Optional[Iterable[Setting]] = None) -> None:
    """SetupError for an unknown setting or a value it doesn't allow."""
    by_key = BY_KEY if settings is None else {s.key: s for s in settings}
    for key, value in values.items():
        s = by_key.get(key)
        if s is None:
            raise common.SetupError(f"Unknown game setting: {str(key)[:40]}")
        if not s.valid(value):
            if s.kind == "int":
                raise common.SetupError(f"{s.label}: pick a whole number from {s.min} to {s.max}.")
            raise common.SetupError(f"{s.label}: that value isn't one the game takes.")


# [setup-layout] 2026-11-24 (owner: "Allow for two selections. One for voices and the other for text."): the
# console language (user_language, what XGetLanguage answers) has no row in the setup tool; it follows Voices.
# The numbers are the game's own (recomp/src/game/voice_paths.h ConsoleLanguageFor): 1 English, 3 German,
# 4 French, 5 Spanish, 6 Italian. "The game's own" leaves the console language as the file has it, so a
# value set in F2 stays.
CONSOLE_LANGUAGE_FOR_VOICE = {"en": 1, "de": 3, "fr": 4, "es": 5, "it": 6}


def console_language_for(voice) -> Optional[int]:
    """The console language that goes with a Voices choice, or None to leave it."""
    return CONSOLE_LANGUAGE_FOR_VOICE.get(voice) if isinstance(voice, str) else None


def with_console_language(values: dict) -> dict:
    """`values` plus the console language its Voices choice gives (unless it sets one itself)."""
    number = console_language_for(values.get("cod3_voice_language"))
    if number is None or "user_language" in values:
        return values
    return {**values, "user_language": number}


def save(out_dir: Path, values: dict, settings: Optional[Iterable[Setting]] = None, file_name: str = FILE_NAME,
         exes: Optional[Iterable[str]] = None) -> None:
    """Change only the given settings in cod3.toml and keep everything else
    in the file byte for byte. Refuses while the game runs (it writes the
    file itself)."""
    settings = None if settings is None else list(settings)
    by_key = BY_KEY if settings is None else {s.key: s for s in settings}
    if settings is None:
        values = with_console_language(values)
    check(values, settings)
    if not values and not retired_renderer_lines(out_dir, file_name):
        return
    if game_running(out_dir, names=exes):
        raise common.SetupError("Close the game first: it saves its own settings when it quits.")
    path = settings_file(out_dir, file_name)
    if not Path(out_dir).is_dir():
        raise common.SetupError("The output folder isn't there. Build the game first.")
    text = _read_text(path)
    lines = text.splitlines(keepends=True)
    newline = "\r\n" if "\r\n" in text else "\n"
    wanted: Dict[str, Tuple[Setting, Any]] = {}
    for key, value in values.items():
        for name in by_key[key].names:
            wanted[name] = (by_key[key], value)
    done: Set[str] = set()
    first_header = None
    retired: List[int] = []   # native-only: lines of RETIRED_RENDERER_SETTINGS, dropped below
    for i, info in enumerate(_scan(lines)):
        if info.name in RETIRED_RENDERER_SETTINGS:
            retired.append(i)
            continue
        if info.header and first_header is None:
            first_header = i
        if info.name in wanted:
            s, value = wanted[info.name]
            done.add(info.name)
            if _from_toml(s, info.value) == value and type(_from_toml(s, info.value)) is type(value):
                continue   # already so: the line stays as it is
            line = lines[i]
            lines[i] = line[:info.start] + _to_toml(s, value) + line[info.end:]
    for i in reversed(retired):
        if first_header is not None and i < first_header:
            first_header -= 1
        del lines[i]
    # A setting the file doesn't have is its default already; only others are added.
    added = [f"{name} = {_to_toml(s, value)}{newline}" for name, (s, value) in wanted.items()
             if name not in done and not (value == s.default and type(value) is type(s.default))]
    if added:
        if not lines:
            lines = [HEADER.replace("\n", newline)]
        # New settings go with the other top-level ones, before any [table].
        at = first_header if first_header is not None else len(lines)
        while first_header is not None and at > 0 and not lines[at - 1].strip():
            at -= 1   # above the blank lines before the table
        if at > 0 and not lines[at - 1].endswith(("\n", "\r")):
            lines[at - 1] += newline
        lines[at:at] = added
    data = "".join(lines).encode("utf-8", "surrogateescape")
    tmp = path.with_name(path.name + ".tmp")
    try:
        tmp.write_bytes(data)
        os.replace(tmp, path)
    except OSError as e:
        try:
            tmp.unlink()
        except OSError:
            pass
        raise common.SetupError(f"Couldn't write {path.name}: {e.strerror or e}") from None


# ---------------------------------------------------------------------------
# Is the game running?
# ---------------------------------------------------------------------------
# [acct2-main] 2026-11-28 (owner 12:00 "check for flaws with building and censoring"): the multiplayer program too. It
# reads the same texture packs and folder, but wasn't seen, so with it open the texture pack could be built under it,
# and on Windows the build stopped at a file it holds instead of saying to close it.
DEFAULT_EXES = ("cod3", "cod3.exe", "cod3mp", "cod3mp.exe", "CoD3-x86_64.AppImage")


def exe_names(out_dir: Optional[Path] = None) -> Set[str]:
    """The game's executable names (lowercase): the usual ones and those the
    build's record (cod3_waw.json) names."""
    names = {n.lower() for n in DEFAULT_EXES}
    if out_dir:
        manifest = common.read_json(Path(out_dir) / "cod3_waw.json")
        if isinstance(manifest, dict):
            for key in ("cod3_exe", "cod3_exe_linux", "cod3_exe_windows"):
                value = manifest.get(key)
                if isinstance(value, str) and value.strip():
                    names.add(re.split(r"[\\/]", value.strip())[-1].lower())
    return names


_LOADERS = ("wine", "proton")


def _base(arg: str) -> str:
    return re.split(r"[\\/]", arg)[-1].lower()


def _matches(candidates: Iterable[str], names: Set[str]) -> bool:
    for c in candidates:
        c = _base(c) if c else ""
        # /proc/<pid>/comm keeps 15 characters.
        if c and (c in names or (len(c) == 15 and any(n.startswith(c) for n in names))):
            return True
    return False


def _ended(pid_dir: Path) -> bool:
    """True for a process that has ended but not been collected by its parent
    yet (state Z, "zombie"; X, dead): its name stays in /proc until then, so it
    would look like a game that is still running."""
    try:
        stat = (pid_dir / "stat").read_text(encoding="utf-8", errors="replace")
    except OSError:
        return False
    # "<pid> (<comm>) <state> ...": the name may hold spaces or parentheses.
    rest = stat[stat.rfind(")") + 1:].split()
    return bool(rest) and rest[0] in ("Z", "X")


def processes_in(proc: Path) -> Iterable[List[str]]:
    """For each process in a /proc-style folder: its comm, executable link
    and first two command-line arguments (what's readable). Processes that
    have ended (zombies) are left out."""
    try:
        pids = [p for p in proc.iterdir() if p.name.isdigit()]
    except OSError:
        return
    me = str(os.getpid())
    for p in pids:
        if p.name == me or _ended(p):
            continue
        found: List[str] = []
        try:
            found.append((p / "comm").read_text(encoding="utf-8", errors="replace").strip())
        except OSError:
            pass
        try:
            found.append(os.readlink(p / "exe"))
        except OSError:
            pass
        try:
            args = [a.decode("utf-8", "replace") for a in (p / "cmdline").read_bytes().split(b"\0")[:2]]
        except OSError:
            args = []
        found += args[:1]
        # "wine cod3.exe": the program is the second argument.
        if len(args) > 1 and _base(args[0]).startswith(_LOADERS):
            found.append(args[1])
        yield found


def _windows_tasks() -> List[str]:
    """Image names of the running programs (tasklist; Wine has one too)."""
    flags = getattr(subprocess, "CREATE_NO_WINDOW", 0)
    try:
        # [acct2-decomp] 2026-11-21: errors="replace": tasklist writes in the console's code page, and a running
        # program whose name that page can't spell stopped this with a UnicodeDecodeError (the game's are ASCII).
        out = subprocess.run(["tasklist", "/FO", "CSV", "/NH"], capture_output=True, text=True, errors="replace",
                             timeout=15, creationflags=flags).stdout
    except (OSError, ValueError, subprocess.SubprocessError):
        return []
    names = []
    for row in csv.reader(io.StringIO(out)):
        if row:
            names.append(row[0])
    return names


def game_running(out_dir: Optional[Path] = None, proc: Optional[Path] = None,
                 names: Optional[Iterable[str]] = None) -> bool:
    """True when the game seems to be running (best effort): a process with
    one of the game's executable names (exe_names). Linux reads /proc; Windows
    asks tasklist, and under Wine also looks at the Linux side's /proc."""
    names = exe_names(out_dir) if names is None else {n.lower() for n in names}   # [f2-menus] another game's
    roots = [proc] if proc else []
    if not proc:
        if common.IS_WINDOWS:
            if _matches(_windows_tasks(), names):
                return True
            if common.UNDER_WINE:
                roots.append(Path("Z:/proc"))
        else:
            roots.append(Path("/proc"))
    for root in roots:
        if root.is_dir() and any(_matches(found, names) for found in processes_in(root)):
            return True
    return False
