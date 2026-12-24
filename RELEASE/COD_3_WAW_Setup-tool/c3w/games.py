"""The game tabs across the top of the setup tool's window: Call of Duty 3,
Big Red One, Finest Hour, World at War, Call of Duty 2, Call of Duty 4, Black Ops and United Offensive. Each tab has its own
sidebar of pages, its own look (theme.py has the colors) and its own main
action in the bottom bar.

This module is plain data and logic (no Tk), so the tests run without
Tkinter: the game table, which pages each tab shows, the tab state that
settings.json keeps (the last tab, and each tab's last page, theme and
accent color), and how far each port is.
"""
from __future__ import annotations

from dataclasses import dataclass, field
from typing import Dict, Iterable, List, Optional, Sequence, Tuple

COD3, BRO, WAW, COD2, CODUO = "cod3", "bro", "waw", "cod2", "coduo"
COD4 = "cod4"   # [waw-decomp]
BO1 = "bo1"     # [portable-1221] 2026-12-22 Black Ops
FH = "fh"       # [acct2-decomp] 2026-11-21 Call of Duty: Finest Hour (c3w/fh.py, c3w/gui_fh.py)
# [waw-decomp] The tabs whose game is recompiled from its Xbox 360 disc on Call of Duty 3's SDK (c3w/x360_ports.py):
# their Set up and Play pages and Build / Play buttons are gui_ports.py's.
X360_PORTS = (WAW, COD2, COD4, BO1)
DEFAULT_GAME = COD3


@dataclass(frozen=True)
class Game:
    id: str                  # the value saved in settings.json ("ui_game")
    name: str                # "Call of Duty 2"
    tab: str                 # the tab's label
    short: str               # the tab's label in a narrow window
    wordmark: Tuple[str, str]  # the header's title: a small top line and the big line
    tagline: str             # one short line under the title
    palette: str             # the tab's own colors (theme.GAME_PALETTES, or the "cod3" theme)
    pages: Tuple[str, ...]   # the sidebar's pages, in order (Ctrl+1 ...)
    actions: Tuple[str, ...]  # the bottom bar's buttons, main one first


# The page keys and their labels. "log" is in every tab's sidebar (one page,
# shared: everything the tool and the programs it starts write goes there).
PAGE_LABELS: Dict[str, str] = {
    # [rexglue-native-settings] 2026-11-11 (owner 08:28: "a texture and censoring tab"): "Textures & censoring"
    "setup": "Set up", "play": "Play", "textures": "Textures & censoring", "camos_gloves": "Camos & gloves",
    "tools": "Tools", "log": "Log",
    "about": "About",
    "bro_setup": "Set up", "bro_play": "Play",   # [acct2-bro]
    "fh_setup": "Set up", "fh_play": "Play",   # [acct2-decomp] 2026-11-21
    "waw_setup": "Set up", "waw_play": "Play", "cod2_setup": "Set up", "cod2_play": "Play",   # [waw-decomp]
    "cod4_setup": "Set up", "cod4_play": "Play", "bo1_setup": "Set up", "bo1_play": "Play",
    "waw_content": "Content", "maps": "Mods & maps",
    "coduo_copy": "New copy", "coduo_server": "LAN server",
}
# [setup-layout] 2026-11-24 (owner 08:00: "Please add chat dedicated to organizing the setup tool. Please review every
# tab and sub tab."): every tab's sidebar has one order: Set up (United Offensive: its New copy and LAN server), Play,
# the game's own pages (Call of Duty 3's Textures & censoring and Camos & gloves, World at War's Content and Mods &
# maps), Tools, Log, About. The Port status pages (six tabs had one, Call of Duty 3 none) became the first section of
# each About page (PORT_STATUS below); a status page saved by an older tool opens that About page (OLD_PAGES).
OLD_PAGES: Dict[str, str] = {f"{gid}_status": f"{gid}_about" for gid in (BRO, FH, WAW, COD2, COD4, CODUO)}
# [acct2-ocr] 2026-11-22 (owner 00:26: "the other game's tabs need to be more akin to cod3's"): every tab has its own
# Tools and About pages, as Call of Duty 3's has (gui_tabkit.py); its sidebar ends as Call of Duty 3's does.
KIT_TABS = (BRO, FH, WAW, COD2, COD4, BO1, CODUO)
PAGE_LABELS.update({f"{gid}_{page}": label for gid in KIT_TABS for page, label in (("tools", "Tools"),
                                                                                    ("about", "About"))})
SHARED_PAGES = ("log",)

GAMES: Tuple[Game, ...] = (
    Game(COD3, "Call of Duty 3", "Call of Duty 3", "CoD3", ("CALL OF DUTY", "3"),
         "Recompiled for PC from your own disc", "cod3",
         ("setup", "play", "textures", "camos_gloves", "tools", "log", "about"), ("build", "play")),
    # [acct2-bro] Call of Duty 2: Big Red One (the original Xbox game), built like Call of Duty 3 (c3w/bro.py).
    Game(BRO, "Call of Duty 2: Big Red One", "Big Red One", "BRO", ("CALL OF DUTY 2", "BIG RED ONE"),
         "The Xbox original, recompiled for PC from your own disc", "bro",
         ("bro_setup", "bro_play", "bro_tools", "log", "bro_about"), ("build", "play")),
    # [acct2-decomp] 2026-11-21 (owner 11:18: "add finest hour to the tabs"): Call of Duty: Finest Hour, the original Xbox
    # game, built like Big Red One (c3w/fh.py; the port in fh/ is acct2-fh's).
    Game(FH, "Call of Duty: Finest Hour", "Finest Hour", "FH", ("CALL OF DUTY", "FINEST HOUR"),
         "The Xbox original, recompiled for PC from your own disc", "fh",
         ("fh_setup", "fh_play", "fh_tools", "log", "fh_about"), ("build", "play")),
    # [waw-decomp] 2026-11-09: World at War and Call of Duty 2 recompiled from the Xbox 360 disc on Call of Duty 3's
    # SDK (owner 11-07 11:49: "the setup tool says rust, but it should be the same as cod3's SDK"); Call of Duty 4
    # new. World at War keeps its Content page (the rip for Call of Duty 3).
    # [f2-menus] 2026-11-10 (owner 18:13: "CoD2's New copy and LAN server pages shouldn't be there"): Call of Duty 2's
    # tab is the Xbox 360 port only. The two pages were tools for the PC game; United Offensive's tab still has them.
    Game(WAW, "World at War", "World at War", "WaW", ("CALL OF DUTY", "WORLD AT WAR"),
         "Recompiled for PC from your own Xbox 360 disc", "waw",
         ("waw_setup", "waw_play", "waw_content", "maps", "waw_tools", "log", "waw_about"),
         ("build", "play", "rip")),
    Game(COD2, "Call of Duty 2", "Call of Duty 2", "CoD2", ("CALL OF DUTY", "2"),
         "Recompiled for PC from your own Xbox 360 disc", "cod2",
         ("cod2_setup", "cod2_play", "cod2_tools", "log", "cod2_about"), ("build", "play")),
    Game(COD4, "Call of Duty 4: Modern Warfare", "Call of Duty 4", "CoD4", ("CALL OF DUTY 4", "MODERN WARFARE"),
         "Recompiled for PC from your own Xbox 360 disc", "cod4",
         ("cod4_setup", "cod4_play", "cod4_tools", "log", "cod4_about"), ("build", "play")),
    # [portable-1221] 2026-12-22 (owner: "yes it [...] can. We have tests for black ops.")
    Game(BO1, "Call of Duty: Black Ops", "Black Ops", "BO", ("CALL OF DUTY", "BLACK OPS"),
         "Recompiled for PC from your own Xbox 360 disc", "bo1",
         ("bo1_setup", "bo1_play", "bo1_tools", "log", "bo1_about"), ("build", "play")),
    Game(CODUO, "Call of Duty: United Offensive", "United Offensive", "UO", ("CALL OF DUTY", "UNITED OFFENSIVE"),
         "Tools for your PC game: a data-only copy and a LAN server", "coduo",   # [f2-menus] no "Rust engine"
         ("coduo_copy", "coduo_server", "coduo_tools", "log", "coduo_about"), ("copy", "server")),
)
GAME_ORDER: List[str] = [g.id for g in GAMES]
BY_ID: Dict[str, Game] = {g.id: g for g in GAMES}


def game(game_id: str) -> Game:
    """The game with this id; the default game for an unknown one."""
    return BY_ID.get(game_id) or BY_ID[DEFAULT_GAME]


def available_pages(enabled: Iterable[str] = ()) -> Dict[str, List[str]]:
    """Each tab's pages as the window shows them: optional pages (only "maps"
    for now, World at War's mods; waw.MODS_ENABLED) only when `enabled`
    names them."""
    on = set(enabled)
    return {g.id: [p for p in g.pages if p != "maps" or "maps" in on] for g in GAMES}


def owner_of(page: str, pages: Dict[str, List[str]], prefer: str = "") -> Optional[str]:
    """The tab that shows `page`: `prefer` when it has it (a shared page such
    as the log stays on the tab in view), else the first tab that does."""
    if prefer in pages and page in pages[prefer]:
        return prefer
    return next((g for g in GAME_ORDER if page in pages.get(g, ())), None)


@dataclass
class TabState:
    """Which tab is in view, and each tab's last page, theme and accent:
    what settings.json keeps ("ui_game", "ui_pages", "ui_themes",
    "ui_accents"). Every value read from a file is checked; anything unknown
    falls back to the default."""
    pages_available: Dict[str, List[str]]
    game: str = DEFAULT_GAME
    pages: Dict[str, str] = field(default_factory=dict)
    themes: Dict[str, str] = field(default_factory=dict)
    accents: Dict[str, str] = field(default_factory=dict)

    @classmethod
    def from_settings(cls, s: dict, pages_available: Dict[str, List[str]], theme_ids: Sequence[str] = (),
                      launcher: bool = False) -> "TabState":
        """The state saved in settings `s`. `theme_ids`: the palettes the
        theme module knows (a saved one it doesn't is dropped). Settings
        from before the tabs ("ui_page", "ui_theme", "ui_accent") become the
        Call of Duty 3 tab's. `launcher`: opened from a built game's folder,
        on Call of Duty 3's Play page."""
        st = cls(pages_available)
        pages = s.get("ui_pages") if isinstance(s.get("ui_pages"), dict) else {}
        old_page = s.get("ui_page")
        if isinstance(old_page, str) and COD3 not in pages:
            owner = owner_of(old_page, pages_available)   # "maps" moved to World at War
            if owner:
                pages = dict(pages, **{owner: old_page})
        for g, p in pages.items():
            if isinstance(p, str):
                p = OLD_PAGES.get(p, p)   # [setup-layout] 2026-11-24 a Port status page: About now has it
            if g in pages_available and isinstance(p, str) and p in pages_available[g]:
                st.pages[g] = p
        themes = s.get("ui_themes") if isinstance(s.get("ui_themes"), dict) else {}
        if isinstance(s.get("ui_theme"), str) and COD3 not in themes:
            themes = dict(themes, **{COD3: s["ui_theme"]})
        known = set(theme_ids)
        for g, t in themes.items():
            if g in BY_ID and isinstance(t, str) and (not known or t in known) and t != BY_ID[g].palette:
                st.themes[g] = t   # (a tab's own colors are its default: not kept)
        accents = s.get("ui_accents") if isinstance(s.get("ui_accents"), dict) else {}
        if isinstance(s.get("ui_accent"), str) and COD3 not in accents:
            accents = dict(accents, **{COD3: s["ui_accent"]})
        for g, a in accents.items():
            if g in BY_ID and isinstance(a, str) and a.strip() and _is_color(a):
                st.accents[g] = a.strip().lower()
        saved_game = s.get("ui_game")
        st.game = saved_game if isinstance(saved_game, str) and saved_game in pages_available else DEFAULT_GAME
        if launcher:
            st.game = COD3
            st.pages[COD3] = "play"
        return st

    def to_settings(self) -> dict:
        """What settings.json keeps. The Call of Duty 3 tab's page, theme and
        accent also go under the old names, for an older tool reading the
        same file."""
        return {"ui_game": self.game, "ui_pages": dict(self.pages), "ui_themes": dict(self.themes),
                "ui_accents": dict(self.accents), "ui_page": self.page_for(COD3),
                "ui_theme": self.theme_for(COD3), "ui_accent": self.accents.get(COD3, "")}

    def page_for(self, game_id: str) -> str:
        """The page a tab opens on: the last one shown, else its first."""
        pages = self.pages_available.get(game_id) or self.pages_available[DEFAULT_GAME]
        page = self.pages.get(game_id)
        return page if page in pages else pages[0]

    def theme_for(self, game_id: str) -> str:
        """The tab's colors: the theme picked for it, else its own palette."""
        return self.themes.get(game_id) or game(game_id).palette

    def accent_for(self, game_id: str) -> str:
        return self.accents.get(game_id, "")

    def show(self, game_id: str, page: Optional[str] = None) -> Tuple[str, str]:
        """Switches to a tab (and one of its pages); returns (tab, page) as
        they end up (an unknown tab or page leaves the last one)."""
        if game_id in self.pages_available:
            self.game = game_id
        if page is not None and page in self.pages_available[self.game]:
            self.pages[self.game] = page
        return self.game, self.page_for(self.game)

    def step(self, delta: int) -> str:
        """The tab `delta` places to the right (negative: left), wrapping."""
        order = [g for g in GAME_ORDER if g in self.pages_available]
        i = order.index(self.game) if self.game in order else 0
        return order[(i + delta) % len(order)]


def _is_color(text: str) -> bool:
    t = text.strip()
    return t == "" or (len(t) == 7 and t[0] == "#" and all(c in "0123456789abcdefABCDEF" for c in t[1:]))


# ---------------------------------------------------------------------------
# The header's height (gui_art draws it): it follows the window's, 15% of
# it within these bounds (96 DPI pixels). Under HERO_HIDE_BELOW the header
# makes way for the page; the tabs still say which game it is.
# ---------------------------------------------------------------------------
HERO_MIN_H, HERO_MAX_H, HERO_SHARE = 100, 140, 0.15
HERO_H = 120
HERO_HIDE_BELOW = 720


def hero_height(window_h: int, scale: float = 1.0) -> int:
    """The header's height for a window this tall (0: hidden), in steps of
    4 pixels so a resize doesn't redraw it at every pixel."""
    if window_h < HERO_HIDE_BELOW * scale:
        return 0
    h = max(HERO_MIN_H * scale, min(HERO_MAX_H * scale, window_h * HERO_SHARE))
    return int(h // 4 * 4)


# ---------------------------------------------------------------------------
# How far each port is (the Port status section at the top of each About page). One place to update.
# ---------------------------------------------------------------------------
READY, TESTING, NEXT, LATER = "ready", "testing", "next", "later"
STATE_LABELS = {READY: "Ready", TESTING: "Testing", NEXT: "Next", LATER: "Later"}


@dataclass(frozen=True)
class Milestone:
    what: str
    state: str     # READY, TESTING, NEXT or LATER
    note: str      # one short line


_PC_PORT = (
    Milestone("New copy", READY, "Copies only the game's data archives."),
    Milestone("Network code", READY, "Checked against the game: 177 functions match."),
    Milestone("LAN server", TESTING, "Lists and joins; players spectate. Needs a test with your game."),
    Milestone("Gameplay", NEXT, "Spawning, movement, weapons, game types."),
    Milestone("Own client", LATER, "Joining servers with a program of our own."),   # [f2-menus] was "Rust client"
)
# How native each game is, part by part, with the evidence: docs/NATIVE_STATUS.md. Change both in the same job.
PORT_STATUS: Dict[str, Tuple[Milestone, ...]] = {
    BRO: (   # [acct2-bro] dev/agents/acct2-bro/NOTES.md has the runs behind these
        Milestone("Recompile", READY, "Your default.xbe to C with xboxrecomp; every call lifted."),
        Milestone("Picture", TESTING, "Drawn natively with Vulkan: menus, levels, lights, fog, effects."),
        Milestone("Sound and music", TESTING, "The game's own sound and music, out through SDL3."),   # [setup-layout] bro/CMakeLists.txt
        Milestone("Controls", TESTING, "A gamepad, or keyboard and mouse with mouse look."),
        Milestone("Levels", TESTING, "Most levels checked for a few minutes each, no crash."),
        # [setup-layout] 2026-11-24 wording from the Big Red One thread (bro.supported(): 64-bit Windows builds)
        Milestone("Windows", TESTING, "Builds for 64-bit Windows; tested under Wine so far, not yet on a Windows PC."),
        Milestone("Multiplayer", TESTING, "Matches on a home network; no Xbox Live."),
    ),
    FH: (   # [acct2-decomp] 2026-11-21 from fh/README.md and fh/config/discs.tsv (the port is acct2-fh's)
        Milestone("Recompile", READY, "Your default.xbe to C with xboxrecomp: the Europe disc."),
        Milestone("Picture", TESTING, "Drawn natively with Vulkan: menus, levels, models, films."),
        Milestone("Controls", TESTING, "A gamepad, or the keyboard as an Xbox pad."),
        Milestone("Levels", TESTING, "Levels load; a level change restarts the game, as on the console."),
        Milestone("Settings", TESTING, "The F2 window and a console, saved in fh.toml."),
        Milestone("Sound and music", TESTING, "The game's own sound and music, mixed on the PC."),
        Milestone("Windows", TESTING, "Builds for 64-bit Windows; tested under Wine so far."),
        Milestone("USA disc", NEXT, "Its level loader is at another address: not built yet."),
        Milestone("Multiplayer", LATER, "Not started."),
    ),
    # [waw-decomp] 2026-11-09, from the second account's notes (dev/agents/acct2-waw, acct2-cod2, acct2-cod4)
    WAW: (
        Milestone("Recompile", READY, "Your Xbox 360 default.xex on Call of Duty 3's SDK, Linux and Windows."),
        # [setup-layout] 2026-11-24 the ready rows first, as on the other tabs (it was last, after "Later")
        Milestone("Content ripper", READY, "Fastfiles to open formats, for Call of Duty 3 (Content page)."),
        Milestone("Campaign", TESTING, "All 15 levels load and play; level-start saves; Nacht der Untoten loads."),
        Milestone("Frame rate", TESTING, "A frame limit up to 1000; films keep their speed; jump height next."),
        Milestone("Native renderer", NEXT, "Draws levels, but unfinished: switched off for now."),
        Milestone("Multiplayer", LATER, "Not started."),
    ),
    COD2: (
        Milestone("Recompile", READY, "Your Xbox 360 programs on Call of Duty 3's SDK, Linux and Windows."),
        Milestone("Campaign", TESTING, "All 27 levels load and play; a 60 fps limit with fixed movement steps."),
        Milestone("Multiplayer", TESTING, "System link between two copies through the menus."),
        Milestone("Native renderer", NEXT, "Draws levels, but unfinished: switched off for now."),
    ),
    COD4: (
        Milestone("Recompile", READY, "Your Xbox 360 programs on Call of Duty 3's SDK, Linux and Windows."),
        Milestone("Campaign", TESTING, "All 21 levels load and write their level-start saves."),
        Milestone("Multiplayer", TESTING, "A two-player system-link match through the game's menus."),
        Milestone("Controls", TESTING, "Keys, mouse look and a pad; field of view."),
        Milestone("Native renderer", NEXT, "Draws levels, but unfinished: switched off for now."),
    ),
    BO1: (   # [portable-1221] 2026-12-22 from recomp_bo1/ and CLOCK_EFFECTS_AUDIT.md (K1 to K4; not in a release)
        Milestone("Recompile", READY, "Your Xbox 360 default.xex on Call of Duty 3's SDK, Linux and Windows."),
        Milestone("Campaign and Zombies", TESTING, "Levels load and play."),
        Milestone("Controls", TESTING, "Keys, mouse look and a pad."),
        Milestone("Frame rate", NEXT, "No frame limit of its own yet; its physics follow the frame rate."),
        Milestone("Native renderer", NEXT, "Drawn by the SDK's graphics emulation for now."),
        Milestone("Multiplayer", LATER, "Not started."),
    ),
    CODUO: _PC_PORT,
}
