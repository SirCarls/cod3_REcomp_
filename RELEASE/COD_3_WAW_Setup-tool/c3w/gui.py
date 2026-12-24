"""Tkinter front end: game tabs across the top (Call of Duty 3, World at
War, Call of Duty 2, United Offensive), each with its own header, its own
sidebar of pages and its own main buttons in the bar at the bottom, which
also has Cancel, progress and status on every page.

All long-running work happens on worker threads; they talk to the UI only
through a queue that the Tk main loop drains.

Where things are: this file has the window, the bottom bar, building,
settings and Call of Duty 3's Set up page; gui_games.py the tabs, the
headers and the World at War, Call of Duty 2 and United Offensive pages;
gui_pages.py Play, Textures, Mods & maps, Tools and About; gui_log.py the
Log page. Which tab has which pages: games.py. Colors and styles: theme.py;
the headers' drawings: gui_art.py. Shared building blocks (scrolling,
tooltips, dialogs): widgets.py.
"""
from __future__ import annotations

import dataclasses
import hashlib
import os
import queue
import subprocess
import threading
import time
import tkinter as tk
import tkinter.font as tkfont
import webbrowser
from pathlib import Path
from tkinter import colorchooser, filedialog, ttk
from typing import Callable, Dict, List, Optional

from . import common, fonts, games, inputs, map_packs, pc_games, theme, upscale, waw, widgets
from .common import IS_LINUX, IS_WINDOWS, Log, SetupError
from .gui_games import HERO_H, Games
from .gui_fh import FhPages   # [acct2-decomp] 2026-11-21 the Finest Hour tab
from .gui_ports import Ports  # [waw-decomp] World at War, Call of Duty 2 and Call of Duty 4 on CoD3's SDK
from .gui_log import LogPage
from .gui_pages import Pages, clean_path_text  # [acct2-decomp] clean_path_text
from .gui_updates import Updates  # [updater] the setup tool's own update checks
from .gui_my_games import MyGames
from .menu_lettering import MenuLetterings
from .gui_tabkit import TabKit  # [acct2-ocr] 2026-11-22 the other tabs in Call of Duty 3's layout
from . import disc_programs
from . import disc_needs  # [acct2-decomp] what each disc gives
from . import build_needs  # [acct2-decomp] what the build needs on this PC, kept up to date on Set up
from .pipeline import KNOWN_XEX, TOOL_VERSION, BuildOptions, Pipeline
from .project_paths import ProjectPaths
from .small_window import PageList, SmallestWindow
from .window_size import Screens, WindowSize
from .widgets import ScrollFrame, px, section, hint, tip  # noqa: F401 - ScrollFrame/px kept importable from gui
from .window_picture import WindowPicture, name_this_program  # [portable-1221] the window's icon, from the disc
from .xiso import XisoImage

SETTINGS_FILE = common.config_dir() / "settings.json"
PAD = {"padx": 6, "pady": 3}
DISC_TYPES = [("Discs, packed or not", "*.iso *.ISO *.7z *.rar *.zip")]


PATCH_TYPES = [("Patch downloads", "*.zip *.ZIP *.exe *.EXE")]
# Where earlier versions put the work folder by default; such a saved setting
# is moved to the new default (the project's own work/ folder).
_USER = os.environ.get("USER") or os.environ.get("LOGNAME") or "user"
OLD_WORK_DEFAULTS = {common.cache_dir() / "work", Path("/var/tmp") / f"{common.APP_ID}-{_USER}"}
# The window's own settings, saved with the others but not part of a profile
# (games.TabState writes the tab keys).
UI_KEYS = (WindowSize.SETTING, WindowSize.SCALE_SETTING, "ui_zoomed")
SIDEBAR_W, SIDEBAR_COMPACT_W = 200, 132
LABEL_W, LABEL_COMPACT_W = 190, 150   # the forms' label column
COMPACT_BELOW = 900   # window width (at 96 DPI) under which the sidebar and the label column get narrow
# [acct2-ocr] 2026-11-22 (860 before: the widest pages, Set up's and Big Red One's and Finest Hour's Play, need
# 650 to 670 px beside the full sidebar, so 860 to 880 px windows scrolled sideways.) A page name too long for
# the narrow sidebar has a short form there:
COMPACT_PAGE_LABELS = {"Textures & censoring": "Textures", "Camos & gloves": "Camos"}


def desktop_scale(root: tk.Tk) -> float:
    """How much bigger than 96 DPI the desktop draws text: Windows' display
    scaling, or on Linux the Xft.dpi the desktop sets (GNOME, KDE, Xfce all
    do; Tk itself doesn't read it), else GDK_SCALE, else the X server's DPI."""
    if not IS_WINDOWS:
        try:
            out = subprocess.run(["xrdb", "-query"], capture_output=True, text=True, timeout=3).stdout
            for line in out.splitlines():
                if line.startswith("Xft.dpi:"):
                    return max(1.0, min(4.0, float(line.split(":", 1)[1]) / 96.0))
        except (OSError, ValueError, subprocess.SubprocessError):
            pass
        try:
            gdk = float(os.environ.get("GDK_SCALE", "0")) * float(os.environ.get("GDK_DPI_SCALE", "1"))
            if gdk > 0:
                return max(1.0, min(4.0, gdk))
        except ValueError:
            pass
    try:
        return max(1.0, min(4.0, root.winfo_fpixels("1i") / 96.0))
    except tk.TclError:
        return 1.0


def apply_desktop_scale(root: tk.Tk) -> float:
    """Makes the whole window follow the desktop's scaling: Tk's own fonts on
    Linux are sized in pixels, which no DPI setting changes, so they are
    scaled here, and Tk's point-to-pixel factor is set to match."""
    scale = desktop_scale(root)
    if scale < 1.15:
        scale = 1.0    # a monitor that reports 100 DPI or so: leave it as Tk draws it
    widgets.set_scale(scale)
    if IS_WINDOWS or scale == 1.0:
        return scale   # Windows: Tk already sizes its point-sized fonts for the DPI
    root.tk.call("tk", "scaling", scale * 96.0 / 72.0)
    for name in tkfont.names(root):
        f = tkfont.Font(root=root, name=name, exists=True)
        size = int(f.cget("size"))
        if size < 0:   # pixels
            f.configure(size=-max(1, round(-size * scale)))
    return scale


def format_duration(seconds: float) -> str:
    """'45 s', '12 min 5 s', '1 h 4 min'."""
    s = int(round(max(0.0, seconds)))
    if s < 60:
        return f"{s} s"
    if s < 3600:
        return f"{s // 60} min {s % 60} s"
    return f"{s // 3600} h {(s % 3600) // 60} min"


# [acct2-ocr] 2026-11-22 TabKit first: its Set up and Play pages of Big Red One, Finest Hour and the Xbox 360 ports
# (Call of Duty 3's layout) take the place of gui_games', gui_fh's and gui_ports' own, whose logic they use.
class App(TabKit, Pages, LogPage, Games, FhPages, Ports, Updates):   # [waw-decomp] Ports
    def __init__(self, root: tk.Tk, launcher: bool):
        self.root = root
        self.launcher = launcher
        self.q: "queue.Queue[tuple]" = queue.Queue()
        self.cancel = threading.Event()
        self.worker: Optional[threading.Thread] = None
        self.log = Log(sinks=[lambda k, t, f: self.q.put(("log", k, t, f))])
        self._in_poll = False
        self._build_started = 0.0
        self.config_dir = SETTINGS_FILE.parent     # settings.json and profiles/
        s = common.read_json(SETTINGS_FILE)
        # A settings file copied from another system (Linux to Windows or
        # back) has paths that mean something else here: use the defaults.
        from .profiles import PATH_KEYS
        path_keys = PATH_KEYS + (MyGames.FILES_SETTING,)
        s, foreign = common.drop_foreign_paths(s, path_keys)
        if foreign:
            self.log.warn(f"{SETTINGS_FILE} was saved on another kind of system; its folders were "
                          f"not used here ({', '.join(foreign)}). Pick them again, or keep the defaults.")
        s = ProjectPaths().after_loading(s, path_keys)   # saved relative to the project folder, which may have moved
        self._saved_ui = {k: s.get(k) for k in UI_KEYS}

        # Launched from <output>/launcher: that output folder is the default.
        here = Path(__file__).resolve().parent.parent
        default_out = here.parent if (here.parent / "cod3_waw.json").exists() else common.default_output_dir()
        # Discs and downloads put in the input folder are found by themselves.
        self.input_dir = common.default_input_dir()
        in_input = inputs.scan(self.input_dir, KNOWN_XEX)
        self._input_cod3 = dict(in_input.cod3_discs)   # [acct2-decomp] every Call of Duty 3 disc there

        self.v_iso = tk.StringVar(value=s.get("cod3_source") or (str(in_input.cod3_iso) if in_input.cod3_iso else ""))
        if "waw_steam" not in s and s.get("waw_source"):
            # Settings from tool 1.x had one "waw_source" for every kind.
            old = s["waw_source"]
            s[{waw.STEAM: "waw_steam", waw.XBOX360: "waw_xbox360"}.get(waw.guess_kind(Path(old)), "waw_pc_disc")] = old
            s.setdefault("waw_steam", "")
        steam_guess = s.get("waw_steam")
        if steam_guess is None:  # first start: look for World at War in Steam
            found = waw.find_steam_waw()
            steam_guess = str(found) if found else ""
        self.v_steam = tk.StringVar(value=steam_guess)
        self.v_xbox = tk.StringVar(value=s.get("waw_xbox360") or
                                   (str(in_input.waw_xbox360) if in_input.waw_xbox360 else ""))
        self.v_pc = tk.StringVar(value=s.get("waw_pc_disc", ""))
        self.v_alt = tk.StringVar(value=s.get("waw_alternative", waw.XBOX360))
        # World at War is optional (Call of Duty 3 doesn't need it). The box is
        # ticked on first start only when a copy was found.
        use_waw = s.get("use_waw")
        if use_waw is None:
            use_waw = bool(steam_guess or self.v_xbox.get() or self.v_pc.get())
        self.v_use_waw = tk.BooleanVar(value=use_waw)
        packs = s.get("waw_map_packs")
        if packs is None:  # first start (or settings from before map packs): look for downloaded patches
            packs = [s["waw_map_pack"]] if s.get("waw_map_pack") else [str(p) for p in map_packs.find_downloads()]
            packs += [str(p) for p in in_input.map_packs if str(p) not in packs]
        self.packs: List[str] = [p for p in packs if p]
        self.v_pack = tk.StringVar()
        self.v_out = tk.StringVar(value=s.get("output_dir") if s.get("output_dir") and not launcher
                                  else str(default_out))
        work = s.get("work_dir") or ""
        if not work or Path(work) in OLD_WORK_DEFAULTS:
            work = str(common.default_work_dir())   # the work folder now defaults to the project folder
        self.v_work = tk.StringVar(value=work)
        self.v_jobs = tk.IntVar(value=int(s.get("jobs", common.recommended_jobs())))
        self.v_recomp = tk.BooleanVar(value=s.get("build_recomp", True))
        self.v_appimage = tk.BooleanVar(value=s.get("appimage", True))
        # More options asks the other way round: a plain bin/ folder instead of
        # the AppImage, the default (owner 2026-10-19). Same choice, kept in step.
        self.v_bin_folder = tk.BooleanVar(value=not self.v_appimage.get())
        self.v_bin_folder.trace_add("write", lambda *_: self._sync_linux_layout(from_box=True))
        self.v_appimage.trace_add("write", lambda *_: self._sync_linux_layout(from_box=False))
        self.v_install = tk.BooleanVar(value=s.get("install_deps", True))
        # [acct2-decomp] 2026-11-05 (owner): the AMD FidelityFX SDK box is gone; CAS and FSR 1 are in every build
        # (SDK patch 0064). An old "fidelityfx_sdk" setting is left out quietly (profiles.RETIRED_KEYS).
        self.v_upscale = tk.BooleanVar(value=s.get("upscale_textures", False))
        # [setup-layout] 2026-11-24 (owner 08:27 "another toggle for compilation that allows for a complete
        # re-upscaling"): BuildOptions.upscale_from_scratch for the next Build only. Not saved, and cleared once a
        # build has upscaled again, so a forgotten tick can't make every later build take hours.
        self.v_upscale_again = tk.BooleanVar(value=False)
        self.v_upscale_model = tk.StringVar()
        self.v_upscale_noise = tk.StringVar()
        self.v_upscale_scale = tk.StringVar()
        self._set_upscale_vars(s.get("upscale_model", upscale.DEFAULT_MODEL),
                               s.get("upscale_noise", upscale.DEFAULT_NOISE),
                               s.get("upscale_scale", upscale.DEFAULT_SCALE))
        # Which versions to build (either system can build both). Settings
        # from before these boxes: this system's own, plus Windows when the
        # old "also make Windows .exe files" box was ticked on Linux.
        self.v_linux = tk.BooleanVar(value=s.get("build_linux", IS_LINUX))
        self.v_windows = tk.BooleanVar(value=s.get("build_windows", IS_WINDOWS or bool(s.get("windows_exe"))))
        self.v_cleanup = tk.BooleanVar(value=s.get("cleanup", True))
        self.v_keep_sdk = tk.BooleanVar(value=s.get("keep_sdk", False))
        # [acct2-decomp] 2026-11-05 (owner 10:31: "Make this tracy setting a toggle within the setup tool")
        self.v_tracy = tk.BooleanVar(value=s.get("tracy", False))
        # [acct2-decomp] 2026-11-05 (owner 10:32: "refresh the dependency checks and options offered"): what
        # the build needs on this PC (build_needs.py), under "What to build", worked out again when an option
        # that changes it changes (_watch_needs).
        self.v_needs = tk.StringVar(value="")
        self._needs_gen = 0
        self._needs_after = None
        self.v_iso_status = tk.StringVar()
        self.v_waw_status = tk.StringVar()
        self.v_status = tk.StringVar(value="Ready.")
        self.v_elapsed = tk.StringVar()
        self.v_build_reason = tk.StringVar()
        self.v_progress = tk.DoubleVar(value=0)
        self.v_cod3_windowed = tk.BooleanVar(value=s.get("cod3_windowed", False))
        self.v_cod3_args = tk.StringVar(value=s.get("cod3_args", ""))
        # The game tabs (games.py): the one in view, and each one's last page,
        # theme and accent (theme.py: each game's own colors, or one of the
        # game's F2 themes).
        self.page_lists = games.available_pages(["maps"] if waw.MODS_ENABLED else [])
        self.page_order = self.page_lists[games.COD3]
        self.tabs = games.TabState.from_settings(s, self.page_lists, list(theme.ALL_PALETTES), launcher=launcher)
        self.accent = self.tabs.accent_for(self.tabs.game)
        self.v_theme = tk.StringVar(value=theme.theme_label(self.tabs.theme_for(self.tabs.game)))
        self._init_pc_settings(s)
        self._init_bro_settings(s)   # [acct2-bro]
        self._init_fh_settings(s)   # [acct2-decomp] 2026-11-21
        self._init_port_settings(s)   # [waw-decomp]
        self.my_games = MyGames(self, s)
        self._last_out = self.v_out.get().strip()

        root.title(common.APP_NAME)
        self._window_picture = WindowPicture(root)   # [portable-1221] and again in _output_changed
        self._window_picture.show(self.v_out.get())
        # Small windows (and small screens) work: the pages scroll.
        root.minsize(*SmallestWindow.on(Screens.under_the_pointer(root)))
        self._title_fonts = fonts.TitleFonts(root, MenuLetterings.SHARED.fonts,
                                             {game: own.fonts for game, own in MenuLetterings.BY_GAME.items()},
                                             otherwise=fonts.FontFace(theme.ui_family(root), "bold"))
        theme.set_tab_font(root, self._title_fonts.shared)
        theme.set_title_font(root, self._title_fonts.of_game(self.tabs.game))
        theme.apply(root, self.tabs.theme_for(self.tabs.game), self.accent, px)
        theme.listeners.append(self._on_theme)

        self._build_shell()
        # Measure the tab bar before all 36 pages are built so update_idletasks() doesn't lay them all out yet.
        self._tabs_init()   # [acct2-ocr] 2026-11-22 the game tabs fit any width (_fit_tabs)
        self.pages: Dict[str, dict] = {}
        builders = {"setup": self._page_setup, "play": self._page_play, "textures": self._page_textures,
                    "camos_gloves": self._page_camos_gloves, "maps": self._page_maps, "tools": self._page_tools,
                    "log": self._page_log, "about": self._page_about, "waw_content": self._page_waw_content,
                    # [acct2-bro] Big Red One (gui_games.py, c3w/bro.py)
                    "bro_setup": self._page_bro_setup, "bro_play": self._page_bro_play,
                    # [acct2-decomp] 2026-11-21 Finest Hour (gui_fh.py, c3w/fh.py)
                    "fh_setup": self._page_fh_setup, "fh_play": self._page_fh_play}
        # [setup-layout] 2026-11-24 no Port status pages: each About page has that section (_status_section)
        for gid in games.X360_PORTS:   # [waw-decomp] (gui_ports.py, c3w/x360_ports.py)
            builders[f"{gid}_setup"] = lambda t, g=gid: self._page_port_setup(t, g)
            builders[f"{gid}_play"] = lambda t, g=gid: self._page_port_play(t, g)
        for gid in games.KIT_TABS:   # [acct2-ocr] 2026-11-22 each tab's own Tools and About (gui_tabkit.py)
            builders[f"{gid}_tools"] = lambda t, g=gid: self._page_game_tools(t, g)
            builders[f"{gid}_about"] = lambda t, g=gid: self._page_game_about(t, g)
        for gid in pc_games.PC_GAMES:
            builders[f"{gid}_copy"] = lambda t, g=gid: self._page_pc_copy(t, g)
            builders[f"{gid}_server"] = lambda t, g=gid: self._page_pc_server(t, g)
        # Each page once (the log is in every tab's sidebar, but is one page).
        for key in dict.fromkeys(k for gid in games.GAME_ORDER for k in self.page_lists[gid]):
            self._add_page(key, builders[key])
        self._kit_after_pages()   # [acct2-ocr] 2026-11-22 each Tools page its own profile list
        self._initial_size()

        self.v_iso.trace_add("write", lambda *a: (self._validate_iso(), self._update_build_state()))
        self.v_out.trace_add("write", lambda *a: self._on_output_changed())
        for v in (self.v_steam, self.v_xbox, self.v_pc, self.v_alt):
            v.trace_add("write", lambda *a: self._validate_waw())
        self._validate_iso()
        self.my_games.start()
        self._bro_check_disc()   # [acct2-bro]
        self._fh_check_disc()   # [acct2-decomp] 2026-11-21
        for gid in games.X360_PORTS:   # [waw-decomp]
            self._port_check_disc(gid)
        self._set_packs(self.packs)
        self._update_build_state()
        self._bind_keys()
        self.show_game(self.tabs.game)
        root.protocol("WM_DELETE_WINDOW", self._on_close)
        root.after(100, self._poll)
        root.after(50, lambda: widgets.title_bar_dark(root, not theme.current["light"]))
        # [updater] The question about update checks (once), and the check when allowed.
        root.after(800, self._updates_on_start)

    # ------------------------------------------------------------------ window
    def _build_shell(self) -> None:
        """Game tabs | header | (sidebar, divider, (page, banner, bottom bar))."""
        root = self.root
        shell = self.shell = ttk.Frame(root)
        shell.pack(fill="both", expand=True)
        shell.rowconfigure(2, weight=1)
        shell.columnconfigure(2, weight=1)
        self.tabbar = self._build_tabbar(shell)
        self.tabbar.grid(row=0, column=0, columnspan=3, sticky="ew")
        self.hero = self._build_hero(shell)
        self.hero.grid(row=1, column=0, columnspan=3, sticky="ew")
        self._low = False

        sb = self.sidebar = ttk.Frame(shell, style="Sidebar.TFrame", width=px(SIDEBAR_W))
        sb.grid(row=2, column=0, sticky="ns")
        sb.pack_propagate(False)
        divider = tk.Frame(shell, width=1)
        divider.c3w_role = "divider"
        divider.grid(row=2, column=1, sticky="ns")
        theme.recolor(divider)

        top_margin = ttk.Frame(sb, style="Sidebar.TFrame", height=px(14))
        top_margin.pack(side="top", fill="x")
        # Each tab's own pages (gui_games._build_navs); only the current tab's show.
        self.nav_host = ttk.Frame(sb, style="Sidebar.TFrame")
        self.nav_host.pack(side="top", fill="x")
        self._build_navs()
        self.page_list = PageList(root, top_margin, self.navs)

        # The look, at the sidebar's foot (also on Tools > Appearance): for the tab in view.
        foot = self.sidebar_foot = ttk.Frame(sb, style="Sidebar.TFrame", padding=(px(16), px(8), px(12), px(14)))
        foot.pack(side="bottom", fill="x")
        ttk.Label(foot, text="Theme", style="SidebarDim.TLabel").pack(anchor="w")
        cb = self.cb_theme = ttk.Combobox(foot, textvariable=self.v_theme, state="readonly", width=16,
                                          values=[theme.THEMES[t].label for t in theme.THEME_ORDER])
        cb.pack(fill="x", pady=(px(2), px(6)))
        cb.bind("<<ComboboxSelected>>", lambda e: self._set_theme(theme.picker_id(self.v_theme.get(), self._own())))
        tip(cb, lambda: theme.picker_description(theme.picker_id(self.v_theme.get(), self._own()), self._own()) +
            " For this tab.")
        arow = ttk.Frame(foot, style="Sidebar.TFrame")
        arow.pack(fill="x")
        self.swatches: List[tk.Frame] = []
        sw = tk.Frame(arow, width=px(14), height=px(14), cursor="hand2")
        sw.c3w_role = "accent"
        sw.pack(side="left", padx=(0, px(6)))
        sw.bind("<Button-1>", lambda e: self._pick_accent())
        theme.recolor(sw)
        self.swatches.append(sw)
        tip(ttk.Button(arow, text="Accent color...", style="SidebarLink.TButton", cursor="hand2",
                       command=self._pick_accent), "Pick this tab's highlight color.").pack(side="left")
        widgets.DropDownList.of(cb)
        self.lbl_version = ttk.Label(foot, text=f"Version {TOOL_VERSION}", style="SidebarDim.TLabel")
        self.lbl_version.pack(anchor="w", pady=(px(10), 0))

        main = self.main = ttk.Frame(shell)
        main.grid(row=2, column=2, sticky="nsew")
        main.rowconfigure(0, weight=1)
        main.columnconfigure(0, weight=1)
        self.content = ttk.Frame(main)
        self.content.grid(row=0, column=0, sticky="nsew")
        self.content.rowconfigure(0, weight=1)
        self.content.columnconfigure(0, weight=1)
        self._build_banner(main)
        self._build_bottom_bar(main)
        self._compact = False
        root.bind("<Configure>", self._on_root_resize, add="+")

    def _add_page(self, key: str, builder: Callable) -> None:
        """A page (it scrolls when the window is too small for it); its
        sidebar buttons are made per tab (gui_games._build_navs)."""
        frame = ScrollFrame(self.content)
        self.pages[key] = {"frame": frame, "label": games.PAGE_LABELS[key], "scroll": frame, "on_show": None}
        builder(frame.inner)

    def show_page(self, key: str) -> None:
        """Shows a page; a page of another tab switches to that tab."""
        if key not in self.pages:
            return
        owner = games.owner_of(key, self.page_lists, prefer=self.tabs.game)
        if owner is None:
            return
        if owner != getattr(self, "_shown_game", None):
            self.show_game(owner, key)
            return
        self.tabs.show(owner, key)
        current = getattr(self, "page", None)
        if current != key:
            self.log.debug(f"page: {owner} > {key}")   # [acct2-ocr] 2026-11-22 what the user was looking at
        if current and current != key:
            self.pages[current]["frame"].grid_remove()
        self.page = key
        p = self.pages[key]
        p["frame"].grid(row=0, column=0, sticky="nsew")
        # [acct2-ocr] 2026-11-22 fitted at once: a page that changed while hidden (another sub-tab, the window
        # resized) kept its old size, a scroll bar it no longer needed or the bottom cut off, for up to 0.5 s
        p["scroll"].relayout()
        self._letter_page_title()
        for (gid, k), (btn, _) in self.nav_items.items():
            if gid == owner:
                btn.configure(style="NavSelected.TButton" if k == key else "Nav.TButton")
        self._color_stripes()
        if p.get("on_show"):
            p["on_show"]()

    def _letter_page_title(self) -> None:
        """The shown page's title in the shown game's lettering (the Log page belongs to every game)."""
        title = getattr(self.pages[self.page]["scroll"].inner, "c3w_page_title", None)
        if title is not None:
            title.show(MenuLetterings.of_game(self.tabs.game), self._title_fonts.of_game(self.tabs.game))

    def _color_stripes(self) -> None:
        """The marker beside the current tab's selected page."""
        c = theme.current
        for (gid, k), (_, stripe) in getattr(self, "nav_items", {}).items():
            if gid != self.tabs.game:
                continue
            try:
                stripe.configure(background=c["accent"] if getattr(self, "page", None) == k else c["sidebar"])
            except tk.TclError:
                pass

    def _on_root_resize(self, event) -> None:
        if event.widget is not self.root:
            return
        compact = event.width < px(COMPACT_BELOW)
        if compact != self._compact:
            self._compact = compact
            self.sidebar.configure(width=px(SIDEBAR_COMPACT_W if compact else SIDEBAR_W))
            if compact:
                self.sidebar_foot.pack_forget()
            else:
                self.sidebar_foot.pack(side="bottom", fill="x", after=self.nav_host)
            # [acct2-ocr] 2026-11-22 a page name too long for the narrow sidebar gets its short form
            for (_, key), (btn, _) in getattr(self, "nav_items", {}).items():
                label = games.PAGE_LABELS[key]
                btn.configure(text=COMPACT_PAGE_LABELS.get(label, label) if compact else label)
            for frame in getattr(self, "_label_frames", []):
                try:
                    frame.columnconfigure(0, minsize=px(LABEL_COMPACT_W if compact else LABEL_W))
                except tk.TclError:
                    pass
        self._pending_resize = (event.width, event.height)
        if getattr(self, "_resize_after", None) is not None:
            try:
                self.root.after_cancel(self._resize_after)
            except tk.TclError:
                pass
        self._resize_after = self.root.after(25, self._apply_root_resize)

    def _apply_root_resize(self) -> None:
        self._resize_after = None
        width, height = getattr(self, "_pending_resize", (self.root.winfo_width(), self.root.winfo_height()))
        compact = self._compact
        self._fit_tabs(width)   # [acct2-ocr] 2026-11-22 the game tabs' labels and rows
        # The header follows the window's height; a low window gives its
        # room to the page (and the bottom bar's buttons get the usual size).
        self._fit_hero(height)
        self._fit_page_list()
        low = not self._hero_h
        if low != self._low or getattr(self, "_actions_compact", None) != (compact or low):
            self._low = low
            self._compact_actions(compact or low)
        self._fit_bottom_soon()   # [acct2-ocr] 2026-11-22

    def _fit_page_list(self) -> None:
        self.page_list.fit(self.root.winfo_height() - self.tabbar.winfo_reqheight() - self._hero_h)

    # [acct2-ocr] 2026-11-22 (owner 00:13: "sizing issues ... every tab and sub-tab"): the game tabs always fit.
    # With seven of them, "UNITED OFFENSIVE" was cut off (or hidden) in any window under 1212 px at 96 DPI, the
    # first window size among them (1140 px). Now: the full names when they fit, else the short ones; else the
    # short ones without the "SETUP" box before them; else the tabs wrap onto a second row. Each tab is as wide
    # as its name (ttk's buttons otherwise keep room for 11 characters, so "FH" took as much as "COD4").
    def _tabs_init(self) -> None:
        bar = self.tabbar
        cells = [self.tab_items[g.id]["button"].master for g in games.GAMES]
        for w in [self.tab_badge_box] + cells:   # gui_games._build_tabbar packs them side by side
            w.pack_forget()
        self.tab_badge_box.grid(row=0, column=0, rowspan=len(cells), sticky="ns")
        for i, cell in enumerate(cells):
            cell.grid(row=0, column=i + 1, sticky="ns")
            self.tab_items[games.GAMES[i].id]["button"].configure(width=0)
        bar.columnconfigure(len(cells) + 1, weight=1)
        self.root.update_idletasks()
        btn = self.tab_items[games.GAMES[0].id]["button"]
        tab_font = str(ttk.Style(self.root).lookup("GameTab.TButton", "font") or "TkDefaultFont")
        self._tab_font = tkfont.Font(root=self.root, name=tab_font, exists=True)   # nametofont(root=) needs Python 3.10
        self._tab_extra = max(0, btn.winfo_reqwidth() - self._tab_font.measure(btn.cget("text")))
        self._tab_fit: Optional[tuple] = None
        self._tab_cells = cells   # last: _fit_tabs (from a <Configure> above) waits for it

    def _tab_widths(self, short: bool) -> List[int]:
        return [self._tab_font.measure((g.short if short else g.tab).upper()) + self._tab_extra for g in games.GAMES]

    def tabs_full_width(self) -> int:
        """How wide the window must be for the tabs' full names on one row (the first window size)."""
        return px(SIDEBAR_W) + sum(self._tab_widths(False)) + px(4)

    def _fit_tabs(self, width: int) -> None:
        if not hasattr(self, "_tab_cells"):
            return
        side = px(SIDEBAR_COMPACT_W if self._compact else SIDEBAR_W)
        full, short = self._tab_widths(False), self._tab_widths(True)
        if side + sum(full) <= width:
            fit = ("full", side, None)
        elif side + sum(short) <= width:
            fit = ("short", side, None)
        else:
            lead = px(8)
            rows, row, used = [], [], 0
            for i, w in enumerate(short):
                if row and lead + used + w > width:
                    rows.append(row)
                    row, used = [], 0
                row.append(i)
                used += w
            rows.append(row)
            fit = ("short", lead, tuple(tuple(r) for r in rows))
        if fit == self._tab_fit:
            return
        self._tab_fit = fit
        names, box_w, rows = fit
        for g in games.GAMES:
            self.tab_items[g.id]["button"].configure(text=(g.short if names == "short" else g.tab).upper())
        # The box before the tabs is as wide as the sidebar, so the tabs start where the pages do; without room
        # for it, it is a small margin.
        self.tab_badge_box.configure(width=box_w)
        if rows is None:
            self.tab_badge.configure(text="SETUP TOOL" if box_w >= px(SIDEBAR_W) else "SETUP")
            if not self.tab_badge.winfo_manager():
                self.tab_badge.pack(side="left", padx=(px(18), 0))
        else:
            self.tab_badge.pack_forget()
        if rows is None:
            rows = (tuple(range(len(self._tab_cells))),)
        for r, members in enumerate(rows):
            for c, i in enumerate(members):
                self._tab_cells[i].grid(row=r, column=c + 1, sticky="nsew")
        self.tab_badge_box.grid(rowspan=len(rows))
        self.log.debug(f"game tabs in {width} px: {names} names, {len(rows)} row(s)")

    def _initial_size(self) -> None:
        """Open at the size the window had last time; the first time, big
        enough for the Set up page without scrolling. Never bigger than the
        screen (then the scrollbars take over)."""
        w, h = WindowSize.saved(self._saved_ui) or (0, 0)
        smallest = SmallestWindow.on(Screens.under_the_pointer(self.root))
        if w < smallest[0] or h < smallest[1]:
            self.root.update_idletasks()
            pages = [p["scroll"] for p in self.pages.values()]
            setup = self.pages["setup"]["scroll"]
            w = (px(SIDEBAR_W) + 1 + max(p.inner.winfo_reqwidth() for p in pages) +
                 setup.vbar.winfo_reqwidth() + px(8))
            h = (setup.inner.winfo_reqheight() + self.bottom.winfo_reqheight() + self.tabbar.winfo_reqheight() +
                 px(HERO_H) + px(8))
            # [acct2-ocr] 2026-11-22 and wide enough for every game tab's full name (it was 72 px short)
            w = max(w, self.tabs_full_width())
        self.root.geometry(WindowSize.that_fits((w, h), Screens.under_the_pointer(self.root)))
        if self._saved_ui.get("ui_zoomed"):
            try:
                if IS_WINDOWS:
                    self.root.state("zoomed")
                else:
                    self.root.attributes("-zoomed", True)
            except tk.TclError:
                pass

    def _bind_keys(self) -> None:
        """Ctrl+B the tab's main button, Ctrl+L the log, Ctrl+1... a page of
        the tab, Ctrl+Tab / Ctrl+Shift+Tab (or Ctrl+PageDown / PageUp) the
        next or previous tab, F5 checks again. Bound to the main window only,
        so a dialog's keys stay its own."""
        r = self.root
        for seq in ("<Control-b>", "<Control-B>"):
            r.bind(seq, lambda e: self._main_action())
        for seq in ("<Control-l>", "<Control-L>"):
            r.bind(seq, lambda e: self.show_page("log"))
        r.bind("<F5>", lambda e: self._refresh_checks())
        for i in range(9):
            r.bind(f"<Control-Key-{i + 1}>", lambda e, n=i: self._show_nth_page(n))
        for seq in ("<Control-Tab>", "<Control-Next>"):
            r.bind(seq, lambda e: self._step_game(1))
        for seq in ("<Control-Shift-Tab>", "<Control-ISO_Left_Tab>", "<Control-Prior>"):
            try:
                r.bind(seq, lambda e: self._step_game(-1))
            except tk.TclError:   # a key name this system's Tk doesn't know
                pass

    def _shortcut_build(self) -> None:
        if str(self.btn_build.cget("state")) == "disabled":
            if self.v_build_reason.get():
                self.v_status.set(self.v_build_reason.get())
            return
        self._start_build()

    def _refresh_checks(self) -> None:
        """F5: checks the disc, World at War, the build and the current page
        again."""
        self._validate_iso()
        self._validate_waw()
        self._update_build_state()
        self._refresh_page(self.page)
        self._needs_soon(0)   # [acct2-decomp] what the build needs here
        self.v_status.set("Checked again.")

    # [acct2-decomp] 2026-11-05 (owner 10:32: "also refresh the dependency checks and options offered"; his
    # choice: re-check on change): the line under "What to build" says what this build needs on this PC
    # (build_needs.py: the build's own rules), worked out again a moment after an option that changes it
    # changes, after a build or an install, and with F5.
    def _watch_needs(self) -> None:
        for v in (self.v_recomp, self.v_linux, self.v_windows, self.v_appimage, self.v_upscale, self.v_tracy,
                  self.v_install, self.v_work):
            v.trace_add("write", lambda *_: self._needs_soon())
        self._needs_soon(300)

    def _needs_soon(self, delay_ms: int = 700) -> None:
        """Works the line out again shortly: once for a burst of changes."""
        if self._needs_after is not None:
            try:
                self.root.after_cancel(self._needs_after)
            except tk.TclError:
                pass
        self._needs_after = self.root.after(delay_ms, self._needs_check)

    def _needs_check(self) -> None:
        self._needs_after = None
        if self.worker and self.worker.is_alive():   # the build checks for itself; again when it ends
            return
        self._needs_gen += 1
        gen, opts = self._needs_gen, self._options()
        self.v_needs.set("Checking what this build needs on this PC...")

        def work():
            try:
                text = build_needs.check(opts).line()
            except Exception as e:  # noqa: BLE001 - the line says so; the page goes on
                self.log.exception(e, "checking what this build needs")   # [acct2-ocr] 2026-11-22 where
                text = f"What this build needs couldn't be checked ({e}); Tools > Check this PC shows it."
            self.q.put(("call", lambda: gen == self._needs_gen and self.v_needs.set(text)))
        threading.Thread(target=work, daemon=True).start()

    # ------------------------------------------------------------------ theme
    def _own(self) -> str:
        """The tab in view's own palette (first in its theme list)."""
        return games.game(self.tabs.game).palette

    def _set_theme(self, theme_id: str) -> None:
        """The theme of the tab in view (its own colors are the default)."""
        gid = self.tabs.game
        if theme_id == games.game(gid).palette:
            self.tabs.themes.pop(gid, None)
        else:
            self.tabs.themes[gid] = theme_id
        self._apply_look()
        self._save_quietly()

    def _pick_accent(self) -> None:
        start = theme.current["accent"]
        try:
            picked = colorchooser.askcolor(color=start, title="Accent color", parent=self.root)
        except tk.TclError:
            return
        if picked and picked[1]:
            self.tabs.accents[self.tabs.game] = theme.normalize_accent(picked[1])
            self._apply_look()
            self._save_quietly()

    def _reset_accent(self) -> None:
        self.tabs.accents.pop(self.tabs.game, None)
        self._apply_look()
        self._save_quietly()

    def _on_theme(self, c: Dict[str, str]) -> None:
        """What styles can't reach: the page markers, swatches, the tabs, the
        log's colors."""
        self._color_stripes()
        for sw in getattr(self, "swatches", []):
            try:
                sw.configure(background=c["accent"])
            except tk.TclError:
                pass
        if hasattr(self, "banner_stripe"):
            self.banner_stripe.configure(background=c.get(self._banner_kind, c["accent"]))
        widgets.title_bar_dark(self.root, not c["light"])
        self._theme_log(c)
        self._theme_pages(c)
        self._theme_games(c)
        for p in getattr(self, "pages", {}).values():
            scroll = p.get("scroll")
            if scroll is not None and hasattr(scroll, "invalidate_look"):
                scroll.invalidate_look()
        if getattr(self, "page", None):
            self._letter_page_title()
            self._fit_page_list()

    # ------------------------------------------------------------------ bottom bar and banner
    def _build_bottom_bar(self, main) -> None:
        """The tab's main buttons, Cancel, the reason the main button is off,
        progress and status: in view on every page, however small the
        window is."""
        bar = self.bottom = ttk.Frame(main)
        bar.grid(row=2, column=0, sticky="ew")
        # The progress: a thin line along the bar's top edge (a plain
        # divider while nothing runs), so the bar takes little height.
        widgets.LineProgress(bar, self.v_progress, max(2, px(3))).pack(fill="x")
        inner = self._bottom_inner = ttk.Frame(bar, padding=(px(24), px(10), px(24), px(8)))
        inner.pack(fill="x")
        inner.columnconfigure(2, weight=1)
        actions = ttk.Frame(inner)
        actions.grid(row=0, column=0, sticky="w")
        self._build_actions(actions)
        # [acct2-ocr] 2026-11-22 (owner 00:13: "sizing issues"): row 1 is for Cancel when the buttons don't fit
        # side by side (_fit_bottom); the reason and the status are rows 2 and 3.
        self._bottom_fit: Optional[tuple] = None
        self._bottom_pending = False
        # The quiet buttons are outlined, the same height as the main ones.
        self.btn_cancel = ttk.Button(inner, text="Cancel", style="Big.Ghost.TButton", command=self._cancel,
                                     state="disabled")
        self.btn_cancel.grid(row=0, column=1, sticky="w", padx=(px(6), 0))
        tip(self.btn_cancel, "Stop the job running now. A build continues where it stopped next time.")
        b = self.btn_open_out = ttk.Button(inner, text="Open output folder", style="Big.Ghost.TButton",
                                           command=lambda: self._open(self.v_out.get()))
        b.grid(row=0, column=3, sticky="e")
        tip(b, "The built game, the ripped files, the new copies, saves and logs.")
        # Why the main button is off (only shown then); a click goes to the page that fixes it.
        self.lbl_reason = ttk.Label(inner, textvariable=self.v_build_reason, style="Warn.TLabel", cursor="hand2",
                                    justify="left")
        self.lbl_reason.grid(row=2, column=0, columnspan=4, sticky="w", pady=(px(6), 0))
        self.lbl_reason.bind("<Button-1>", lambda e: self._reason_clicked())
        tip(self.lbl_reason, "Click to go where this is set.")
        # Status (cut at the window's edge, never pushing the buttons) and the time taken.
        ttk.Label(inner, textvariable=self.v_status, width=1).grid(row=3, column=0, columnspan=3, sticky="ew",
                                                                  pady=(px(4), 0))
        ttk.Label(inner, textvariable=self.v_elapsed, style="Hint.TLabel").grid(row=3, column=3, sticky="e",
                                                                               pady=(px(4), 0))
        inner.bind("<Configure>", lambda e: (self.lbl_reason.configure(wraplength=max(px(200), e.width - px(52))),
                                             self._fit_bottom_soon()), add="+")

    # [acct2-ocr] 2026-11-22 (owner 00:13: "the setup tool has sizing issues. Please go over every tab and
    # sub-tab"): the bottom bar never cuts a button off. Where the tab's buttons, Cancel and "Open output folder"
    # don't fit side by side, "Open output folder" goes first (it is on Tools > Folders too), then Cancel goes under
    # the main buttons, and in the narrowest window the main buttons wrap onto more rows, as many to a row as fit.
    def _fit_bottom_soon(self) -> None:
        if not self._bottom_pending:
            self._bottom_pending = True
            self.root.after_idle(self._fit_bottom)
            # and once the window's new size has reached the bar (a resize's sizes arrive over several idle passes)
            self.root.after(120, self._fit_bottom)

    def _fit_bottom(self) -> None:
        self._bottom_pending = False
        inner = self._bottom_inner
        try:
            room = inner.winfo_width() - 2 * px(24)
            if room <= 1:
                return
            frame = self.action_frames.get(self.tabs.game)
            buttons = list(frame.winfo_children()) if frame is not None else []
            gap = px(6)
            rows: List[list] = []
            row, used = [], 0
            for b in buttons:
                w = b.winfo_reqwidth()
                if row and used + gap + w > room:
                    rows.append(row)
                    row, used = [], 0
                used += (gap if row else 0) + w
                row.append(b)
            if row:
                rows.append(row)
            last_w = used
            cancel_w = gap + self.btn_cancel.winfo_reqwidth()
            open_w = px(12) + self.btn_open_out.winfo_reqwidth()
            show_open = not self._compact and len(rows) <= 1 and last_w + cancel_w + open_w <= room
            cancel_beside = last_w + cancel_w <= room
        except (tk.TclError, AttributeError):
            return
        fit = (tuple(len(r) for r in rows), show_open, cancel_beside, self.tabs.game)
        if fit == self._bottom_fit:
            return
        self._bottom_fit = fit
        if show_open:
            self.btn_open_out.grid()
        else:
            self.btn_open_out.grid_remove()
        if cancel_beside:   # beside the last row of the tab's buttons
            self.btn_cancel.grid(row=0, column=1, columnspan=1, sticky="sw", padx=(gap, 0), pady=0)
        else:
            self.btn_cancel.grid(row=1, column=0, columnspan=2, sticky="w", padx=0, pady=(gap, 0))
        for b in buttons:   # gui_games._build_actions packs them side by side; laid out here with grid
            if b.winfo_manager() == "pack":
                b.pack_forget()
        for r, members in enumerate(rows):
            for c, b in enumerate(members):
                b.grid(row=r, column=c, sticky="w", padx=(gap if c else 0, 0), pady=(gap if r else 0, 0))
        self.log.debug(f"bottom bar in {room} px: the tab's buttons in {len(rows)} row(s); "
                       f"Cancel {'beside them' if cancel_beside else 'under them'}; "
                       f"Open output folder {'shown' if show_open else 'left out'}")

    def show_game(self, game_id: str, page: Optional[str] = None) -> None:
        """[acct2-ocr] 2026-11-22 gui_games.Games.show_game, then the bottom bar fitted to this tab's buttons."""
        super().show_game(game_id, page)
        self._fit_bottom_soon()

    def _build_banner(self, main) -> None:
        """The "Done" note at the end of a build (no desktop notification):
        how it went and how long it took, until dismissed."""
        self._banner_kind = "good"
        b = self.banner = ttk.Frame(main, style="Surface.TFrame")
        self.banner_stripe = tk.Frame(b, width=px(5))
        self.banner_stripe.c3w_role = "stripe"
        self.banner_stripe.pack(side="left", fill="y")
        body = ttk.Frame(b, style="Surface.TFrame", padding=(px(16), px(10), px(16), px(10)))
        body.pack(side="left", fill="both", expand=True)
        body.columnconfigure(0, weight=1)
        self.banner_title = ttk.Label(body, style="SurfaceGood.TLabel")
        self.banner_title.grid(row=0, column=0, sticky="w")
        self.banner_text = ttk.Label(body, style="Surface.TLabel", justify="left", wraplength=px(560))
        self.banner_text.grid(row=1, column=0, sticky="w", pady=(px(2), 0))
        self.banner_buttons = ttk.Frame(body, style="Surface.TFrame")
        self.banner_buttons.grid(row=0, column=1, rowspan=2, sticky="e", padx=(px(12), 0))
        # The text wraps in the room the buttons leave.
        body.bind("<Configure>", lambda e: self.banner_text.configure(
            wraplength=max(px(160), e.width - self.banner_buttons.winfo_reqwidth() - px(44))), add="+")

    def _show_banner(self, kind: str, title: str, text: str, actions: List[tuple]) -> None:
        """kind: good, warn or bad. actions: (label, command)."""
        self._banner_kind = kind
        c = theme.current
        self.banner_stripe.configure(background=c[kind])
        self.banner_title.configure(text=title, style={"good": "SurfaceGood.TLabel", "warn": "SurfaceWarn.TLabel"}
                                    .get(kind, "SurfaceBad.TLabel"))
        self.banner_text.configure(text=text)
        for w in self.banner_buttons.winfo_children():
            w.destroy()
        for i, (label, cmd) in enumerate(actions + [("Dismiss", None)]):
            ttk.Button(self.banner_buttons, text=label, style="Accent.TButton" if i == 0 and cmd else "TButton",
                       command=lambda c=cmd: (self._hide_banner(), c and c())).pack(side="left", padx=(px(6), 0))
        self.banner.grid(row=1, column=0, sticky="ew")

    def _hide_banner(self) -> None:
        self.banner.grid_remove()

    def _update_build_state(self) -> None:
        """Build is on only when it can start; otherwise the reason is under
        it (and in its tooltip)."""
        if not hasattr(self, "btn_build"):
            return
        running = bool(self.worker and self.worker.is_alive())
        reason = "" if running else self._blocker(self._options(), "Build")
        self.btn_build.configure(state="disabled" if running or reason else "normal")
        self.btn_cancel.configure(state="normal" if running else "disabled")
        if self.tabs.game == games.COD3:
            self.v_build_reason.set(reason)
            if reason:
                self.lbl_reason.grid()
            else:
                self.lbl_reason.grid_remove()
        self._update_actions()   # the other tabs' main buttons (and their reason, when in view)
        self._update_page_states()

    def _blocker(self, opts: BuildOptions, what: str) -> str:
        """Why a build with these options can't start ("" when it can)."""
        src = opts.cod3_source
        if not src:
            return f"{what} needs your Call of Duty 3 disc: choose the .iso (or its extracted folder) on Set up."
        if not Path(src).exists():
            return f"{what} needs your Call of Duty 3 disc: {Path(src).name} isn't there any more (Set up)."
        if not opts.output_dir:
            return f"{what} needs an output folder: choose one on Set up."
        # [acct2-decomp] What the pipeline would refuse at once (pipeline.py: _check_cod3_source, the
        # version check): said here instead, before anything starts.
        checked = getattr(self, "_iso_checked", None)
        if checked and checked[0] == src and checked[1] is False:
            return f"{what} needs a Call of Duty 3 disc the recomp knows: {self.v_iso_status.get()} (Set up)."
        if opts.build_recomp and not (opts.build_linux or opts.build_windows):
            return f"{what} needs a version: tick Linux and/or Windows on Set up."
        return ""

    def _options_with(self, overrides: Optional[dict]) -> BuildOptions:
        """The form's options, changed by `overrides` (BuildOptions fields)."""
        opts = self._options()
        if overrides:
            known = {f.name for f in dataclasses.fields(BuildOptions)}
            opts = dataclasses.replace(opts, **{k: v for k, v in overrides.items() if k in known})
        return opts

    def _on_output_changed(self) -> None:
        # A new copy folder still at its default (inside the output folder) follows it.
        new = self.v_out.get().strip()
        for v in self.pc.values():
            if v["copy_dir"].get().strip() == pc_games.default_copy_dir(self._last_out):
                v["copy_dir"].set(pc_games.default_copy_dir(new))
        self._last_out = new
        self._update_build_state()
        self._refresh_maps()
        self.my_games.refresh()
        self._output_changed()

    # ------------------------------------------------------------------ helpers
    def _row(self, parent, r: int, label: str, var: tk.StringVar, buttons: List[tuple],
             widgets_out: Optional[list] = None, tooltip: str = "") -> ttk.Entry:
        lbl = ttk.Label(parent, text=label)
        lbl.grid(row=r, column=0, sticky="w", padx=(0, px(10)), pady=px(3))
        # Narrow at least (it stretches to the room there is), so a small
        # window doesn't scroll sideways for it.
        entry = ttk.Entry(parent, textvariable=var, width=8)
        entry.grid(row=r, column=1, sticky="ew", pady=px(3))
        if tooltip:
            tip(entry, tooltip)
        f = ttk.Frame(parent)
        f.grid(row=r, column=2, sticky="e", padx=(px(6), 0))
        made = [entry]
        for item in buttons:
            text, cmd = item[0], item[1]
            b = ttk.Button(f, text=text, command=cmd)
            if len(item) > 2 and item[2]:
                tip(b, item[2])
            made.append(b)
        widgets.flow(f, gap=4)   # [acct2-ocr] 2026-11-22 the buttons wrap on a narrow page
        if widgets_out is not None:
            widgets_out += made
        return entry

    def _pick_file(self, var: tk.StringVar, title: str, types: List[tuple]) -> None:
        start = Path(var.get()).parent if var.get() else Path.home()
        p = filedialog.askopenfilename(title=title, initialdir=str(start) if start.exists() else None,
                                       filetypes=types + [("All files", "*")], parent=self.root)
        if p:
            var.set(str(Path(p)))

    def _pick_dir(self, var: tk.StringVar, title: str) -> None:
        start = Path(var.get()) if var.get() else Path.home()
        p = filedialog.askdirectory(title=title, initialdir=str(start) if start.exists() else None, parent=self.root)
        if p:
            var.set(str(Path(p)))

    def _bg(self, func: Callable[[], None], busy_text: str = "") -> None:
        """Run a short task off the UI thread; errors become messages."""
        name = getattr(func, "__qualname__", None) or repr(func)

        def wrapper():
            self.log.debug(f"background job: {name}" + (f" ({busy_text})" if busy_text else ""))
            try:
                func()
            except common.Cancelled:
                # [setup-layout] 2026-12-07 (review round 2) Cancel isn't an error (Cancelled isn't a SetupError)
                self.log.debug(f"background job canceled: {name}")
                self.q.put(("set", self.v_status, "Canceled."))
            except SetupError as e:
                self.log.exception(e, name)   # [acct2-ocr] 2026-11-22 the message on screen, the traceback in the log
                self.q.put(("error", str(e)))
            except Exception as e:  # pragma: no cover - unexpected
                self.log.exception(e, name)
                self.q.put(("error", f"{type(e).__name__}: {e}"))
        if busy_text:
            self.v_status.set(busy_text)
        threading.Thread(target=wrapper, daemon=True).start()

    def _manifest(self) -> dict:
        """The output folder's cod3_waw.json. Read again only when the file
        changed: the main buttons ask for it on every key typed in a form."""
        out = clean_path_text(self.v_out.get())   # [acct2-decomp]
        if not out:
            return {}
        path = Path(out) / "cod3_waw.json"
        try:
            st = path.stat()
        except OSError:
            return {}
        key = (str(path), st.st_mtime_ns, st.st_size)
        cached = getattr(self, "_manifest_cache", None)
        if cached is None or cached[0] != key:
            cached = self._manifest_cache = (key, common.read_json(path))
        return dict(cached[1])

    def _info(self, title: str, text: str, kind: str = "info") -> None:
        widgets.message(self.root, title, text, kind=kind)

    def _bold_font(self) -> str:
        return "C3WBold"

    def _copy_text(self, text: str) -> None:
        self.root.clipboard_clear()
        self.root.clipboard_append(text)
        self.v_status.set("Copied.")

    def _open(self, path: str) -> None:
        if path and Path(path).exists():
            try:
                common.open_in_file_manager(Path(path))
            except OSError as e:   # [setup-layout] 2026-11-24 it said nothing (no xdg-open, or Windows refused)
                self.log.warn(f"Couldn't open {path}: {e}")
                self.v_status.set(f"Couldn't open it ({e}). The folder is {path}")
        elif path:
            self.v_status.set(f"Not there yet: {path}")
        else:   # [setup-layout] 2026-11-24 nothing chosen: it did nothing
            self.v_status.set("Choose an output folder first (Call of Duty 3's Set up page).")

    def _open_input(self) -> None:
        self.input_dir.mkdir(parents=True, exist_ok=True)
        self._open(str(self.input_dir))

    def _open_logs(self) -> None:
        out = self.v_out.get().strip()
        logs = Path(out) / "logs" if out else None
        if logs and logs.is_dir():
            self._open(str(logs))
        else:
            self._info("No logs yet", "No build logs yet.\nThey are kept in the logs folder of the output folder, "
                                      "after the first build.")

    # ------------------------------------------------------------------ Set up page
    def _page_setup(self, t) -> None:
        t.columnconfigure(0, weight=1)
        head = widgets.page_header(t, "Set up", "Make Call of Duty 3 from your own disc, then press Build. Your "
                                   "discs are only read, never changed.", columns=1)
        b = ttk.Button(head, text="Open input folder", command=self._open_input)
        b.pack(side="right", anchor="n", padx=(px(12), 0))
        tip(b, "Put your disc images and downloads here: they're found by themselves.")

        d = self.my_games.panel(t, games.COD3, 1).by_hand
        self._grid_cols(d)
        self._row(d, 0, "Call of Duty 3 (Xbox 360)", self.v_iso, [
            ("ISO...", lambda: self._pick_file(self.v_iso, "Call of Duty 3 disc image", DISC_TYPES),
             "Pick the disc image (.iso)."),
            ("Folder...", lambda: self._pick_dir(self.v_iso, "Folder extracted from the CoD3 disc"),
             "Pick a folder you already extracted the disc to.")],
            tooltip="Your Call of Duty 3 Xbox 360 disc image: USA/Europe, Germany, or Europe "
                    "(French, Spanish, Italian). All three build the campaign; only the USA/Europe disc has the "
                    "multiplayer program the recomp knows. The Japanese disc can't be built. Other discs add "
                    "voices (Play page) and the German release's pictures (Textures & censoring).")  # [acct2-decomp] KNOWN_XEX has all three
        self.lbl_iso_status = hint(d, var=self.v_iso_status)
        self.lbl_iso_status.grid(row=1, column=1, columnspan=2, sticky="w")

        w = section(t, "What to build", 3, columns=1)
        self._grid_cols(w)
        widgets.autowrap(ttk.Checkbutton(   # [acct2-ocr] 2026-11-22 it wraps on a narrow page
            w, text="Build the playable Call of Duty 3 (recompiled; 30-120 minutes per version the first time)",
            variable=self.v_recomp, command=self._update_versions)).grid(row=0, column=0, columnspan=3, sticky="w")
        vf = ttk.Frame(w)
        vf.grid(row=1, column=0, columnspan=3, sticky="w", padx=(px(26), 0), pady=(px(2), 0))
        ttk.Label(vf, text="Versions:").pack(side="left", padx=(0, px(8)))
        self.cb_linux = ttk.Checkbutton(vf, text="Linux (AppImage)", variable=self.v_linux)
        self.cb_linux.pack(side="left")
        self._sync_linux_layout(from_box=False)   # "Linux (bin/ folder)" when More options says so
        self.cb_windows = ttk.Checkbutton(vf, text="Windows (.exe)", variable=self.v_windows)
        self.cb_windows.pack(side="left", padx=(px(14), 0))
        for cb in (self.cb_linux, self.cb_windows):
            tip(cb, reason=lambda: "" if self.v_recomp.get() else "Tick \"Build the playable Call of Duty 3\" first.")
        other = ("The Windows version is cross-compiled here with llvm-mingw (downloaded automatically)."
                 if IS_LINUX else
                 "The Linux version is built inside WSL 2 (Windows Subsystem for Linux), in a private Ubuntu "
                 "the tool sets up and removes again. WSL itself must be turned on once: in an administrator "
                 "PowerShell, `wsl --install --no-distribution`, then restart.")
        hint(w, other).grid(row=2, column=0, columnspan=3, sticky="w", padx=(px(26), 0))
        self._update_versions()
        self._row(w, 3, "Output folder", self.v_out, [
            ("Browse...", lambda: self._pick_dir(self.v_out, "Where everything goes"), ""),
            # [setup-layout] 2026-11-24 Open, as on every other tab's Set up
            ("Open", lambda: self._open(self.v_out.get()), "The output folder.")],
            tooltip="Where the game, the ripped files, saves and logs go.")
        widgets.autowrap(ttk.Checkbutton(w, text="Install anything that's missing (you approve the list first; recommended)",  # [acct2-decomp]
                        variable=self.v_install)).grid(row=4, column=0, columnspan=3, sticky="w", pady=(px(4), 0))  # [acct2-ocr] wraps
        # [setup-layout] 2026-11-24 the only place for this box (World at War's Content page had it too)
        waw_box = ttk.Checkbutton(w, text="Also rip World at War (choose your copy on World at War's Content page)",
                                  variable=self.v_use_waw, command=self._update_build_state)
        waw_box.grid(row=5, column=0, columnspan=3, sticky="w", pady=(px(2), 0))
        tip(waw_box, "Not needed to play Call of Duty 3. Rip content on World at War's tab rips it on its own.")
        # [acct2-decomp] 2026-11-05: what this build needs here, kept up to date (_watch_needs).
        self.lbl_needs = hint(w, var=self.v_needs)
        self.lbl_needs.grid(row=6, column=0, columnspan=3, sticky="w", pady=(px(4), 0))

        # Rarely changed: under "More options" (closed by default).
        more = ttk.Frame(t)
        more.grid(row=7, column=0, sticky="w", padx=px(24), pady=(px(14), 0))
        self.btn_more = widgets.link(more, "Show more options", self._toggle_options)
        self.btn_more.pack(side="left")
        self.adv = section(t, "More options", 8, columns=1, top=8)
        self._grid_cols(self.adv)
        self._row(self.adv, 0, "Work folder (temporary)", self.v_work, [
            ("Browse...", lambda: self._pick_dir(self.v_work, "Temporary build folder"), "")],
            tooltip="Temporary build files. Emptied after a build when \"Delete temporary files\" is on "
                    "(tools/ is kept, and the built SDK when that box is ticked).")  # [acct2-decomp]
        ttk.Label(self.adv, text="Build threads").grid(row=1, column=0, sticky="w", pady=px(3))
        jf = ttk.Frame(self.adv)
        jf.grid(row=1, column=1, columnspan=2, sticky="w", pady=px(3))
        ttk.Spinbox(jf, from_=1, to=max(1, common.cpu_count()), textvariable=self.v_jobs, width=5).pack(side="left")
        ttk.Label(jf, text=f"{common.cpu_count()} CPU threads, {common.total_ram_gb():.0f} GB RAM "
                           f"(about 2 GB per build thread; {common.recommended_jobs()} recommended)",
                  style="Hint.TLabel").pack(side="left", padx=(px(10), 0))
        checks = [("Linux version as a plain bin/ folder instead of the AppImage", self.v_bin_folder,
                   "Off (the default): the Linux version is one file, CoD3-x86_64.AppImage. On: a bin/ folder "
                   "with the game's programs and libraries. Either way 'Call of Duty 3.sh' starts it, and a "
                   "build removes what an earlier build made the other way.", ""),
                  ("Delete temporary files when done", self.v_cleanup, "", ""),
                  # [setup-layout] 2026-11-24 the ports' wording (the same setting); the tools note is in its tip
                  ("Keep the built SDK for faster rebuilds of every game", self.v_keep_sdk, "", ""),
                  # [acct2-decomp] 2026-11-05 (owner: "Make this tracy setting a toggle within the setup tool")
                  ("Build the SDK with the Tracy profiler (for developers)", self.v_tracy,
                   "Tracy is a profiler for the SDK's own non-Release builds; the game built here never loads it. "
                   "Off (the default): no TracyClient library is built. Some antivirus programs (Kaspersky, for "
                   "one) delete TracyClient.dll while the SDK builds. Changing this builds the SDK again at the "
                   "next Build.", "")]
        boxes = {}
        for i, (text, var, help_text, why) in enumerate(checks):
            cb = ttk.Checkbutton(self.adv, text=text, variable=var, state="disabled" if why else "normal")
            cb.grid(row=2 + i, column=0, columnspan=3, sticky="w", pady=px(1))
            if help_text or why:
                tip(cb, help_text, reason=(lambda w=why: w) if why else None)
            boxes[str(var)] = cb
        # [acct2-decomp] The built SDK is only ever deleted with the temporary files
        # (pipeline.cleanup returns at once when they're kept): the box means nothing then.
        keep = boxes[str(self.v_keep_sdk)]
        tip(keep, "Downloaded tools are always kept. Only with \"Delete temporary files\": the temporary files are "
                  "all kept otherwise.",
            reason=lambda: "" if self.v_cleanup.get() else "Nothing is deleted: \"Delete temporary files\" is off.")
        def keep_state(*_a) -> None:
            keep.configure(state="normal" if self.v_cleanup.get() else "disabled")
        self.v_cleanup.trace_add("write", keep_state)   # a click, or a profile loaded
        keep_state()
        self.cb_bin_folder = boxes[str(self.v_bin_folder)]
        self.v_linux.trace_add("write", lambda *_: self._update_versions())
        self._update_versions()
        self._toggle_options(show=False)
        self._watch_needs()   # [acct2-decomp]

        hint(t, "Nothing is downloaded before you approve the list (what, from where, into which folder). "
                "Everything stays in this project folder (Tools > Folders). Cancel any time; Build "
                "continues where it stopped.").grid(row=10, column=0, sticky="w", padx=px(24), pady=(px(18), px(18)))

    def _grid_cols(self, frame) -> None:
        """Labels in a column of the same width on every page (narrower in a
        narrow window: _on_root_resize)."""
        frame.columnconfigure(0, minsize=px(LABEL_COMPACT_W if getattr(self, "_compact", False) else LABEL_W))
        frame.columnconfigure(1, weight=1)
        if not hasattr(self, "_label_frames"):
            self._label_frames: List = []
        self._label_frames.append(frame)

    def _sync_linux_layout(self, from_box: bool) -> None:
        """v_appimage (saved, profiles, the build) and More options' "plain
        bin/ folder" box are one choice; the Linux version box names it."""
        if from_box:
            if self.v_appimage.get() == self.v_bin_folder.get():
                self.v_appimage.set(not self.v_bin_folder.get())
        elif self.v_bin_folder.get() == self.v_appimage.get():
            self.v_bin_folder.set(not self.v_appimage.get())
        if hasattr(self, "cb_linux"):
            self.cb_linux.configure(text="Linux (AppImage)" if self.v_appimage.get() else "Linux (bin/ folder)")

    def _update_versions(self) -> None:
        state = "normal" if self.v_recomp.get() else "disabled"
        for cb in (self.cb_linux, self.cb_windows):
            cb.configure(state=state)
        if hasattr(self, "cb_bin_folder"):
            self.cb_bin_folder.configure(
                state="normal" if (self.v_recomp.get() and self.v_linux.get()) else "disabled")

    def _toggle_options(self, show: Optional[bool] = None) -> None:
        if show is None:
            show = not self.adv.winfo_ismapped()
        for w in (self.adv, self.adv.head):
            if show:
                w.grid()
            else:
                w.grid_remove()
        self.btn_more.configure(text="Hide more options" if show else "Show more options")
        if "setup" in getattr(self, "pages", {}):
            self.pages["setup"]["scroll"].relayout()

    def _set_packs(self, packs: List[str]) -> None:
        self.packs = [str(p) for p in map_packs.patch_order(packs)]
        names = [Path(p).name for p in self.packs]
        self.v_pack.set(", ".join(names) if names else "none")
        self._validate_waw()

    def _add_packs(self) -> None:
        start = Path(self.packs[-1]).parent if self.packs else Path.home() / "Downloads"
        chosen = filedialog.askopenfilenames(title="Downloaded World at War patches with map packs",
                                             initialdir=str(start) if start.exists() else None,
                                             filetypes=PATCH_TYPES + [("All files", "*")], parent=self.root)
        if chosen:
            self._set_packs(list(dict.fromkeys(self.packs + [str(Path(c)) for c in chosen])))

    def _open_pack_pages(self) -> None:
        have = {Path(p).name.lower() for p in self.packs}
        pages = [k.page for k in map_packs.KNOWN_PATCHES if k.archive.lower() not in have]
        for page in pages or [k.page for k in map_packs.KNOWN_PATCHES]:
            webbrowser.open(page)

    def _find_steam(self) -> None:
        found = waw.find_steam_waw()
        if found:
            self.v_steam.set(str(found))
        else:
            self._info("Not found", "World at War wasn't found in your Steam libraries.\n"
                                    "Use Browse to pick its folder, or use the Xbox 360 or PC disc.")

    def _validate_iso(self) -> None:
        self._iso_gen = getattr(self, "_iso_gen", 0) + 1
        gen = self._iso_gen
        p = clean_path_text(self.v_iso.get())   # [acct2-decomp] ~ and pasted quotes
        if not p:
            self.v_iso_status.set("Choose the .iso, or a folder you already extracted it to.")
            self.lbl_iso_status.configure(style="Hint.TLabel") if hasattr(self, "lbl_iso_status") else None
            return

        def work():
            path = Path(p)
            ok = False
            sha = None
            try:
                if path.is_dir():
                    xex = path / "default.xex"
                    if not xex.exists():
                        msg = "No default.xex in this folder."
                    else:
                        sha = common.sha1_file(xex)   # [acct2-decomp] read once
                        ok = sha in KNOWN_XEX
                        msg = KNOWN_XEX.get(sha) or disc_programs.other_edition("cod3", "default.xex", sha)
                elif (packed := self.my_games.check_packed(games.COD3, p)) is not None:
                    disc, msg = packed
                    sha, ok = (disc.program, True) if disc else (None, False)
                elif path.is_file():
                    with XisoImage(path) as img:
                        sha = hashlib.sha1(img.read("default.xex")).hexdigest()
                        ok = sha in KNOWN_XEX
                        msg = (KNOWN_XEX.get(sha) or
                               disc_programs.other_edition("cod3", "default.xex", sha)) + \
                            f" - {len(img.files)} files, {common.human(img.total_size)}"
                else:
                    msg = "Not found."
                # [acct2-decomp] what this disc gives (multiplayer only from the USA/Europe one), and what
                # the other discs in the input folder are for
                msg += disc_needs.setup_note(sha, getattr(self, "_input_cod3", {}))
            except (SetupError, OSError) as e:
                msg = str(e)
            except Exception as e:  # noqa: BLE001 [acct2-decomp] a damaged image: say so, never keep an old status
                self.log.exception(e, f"reading the disc {p}")   # [acct2-ocr] 2026-11-22 where
                msg = f"Can't read it: {type(e).__name__}: {e}"
            if gen == self._iso_gen:   # still the same disc (never read Tk vars on a worker thread)
                self.q.put(("iso_status", msg, ok))
        threading.Thread(target=work, daemon=True).start()

    def _validate_waw(self) -> None:
        steam_set = bool(self.v_steam.get().strip())
        for wdg in getattr(self, "alt_widgets", []):
            try:
                wdg.configure(state="disabled" if steam_set else "normal")
            except tk.TclError:
                pass
        self._waw_gen = getattr(self, "_waw_gen", 0) + 1
        gen = self._waw_gen
        source, notes = waw.choose_source(self.v_steam.get(), self.v_xbox.get(), self.v_pc.get(), self.v_alt.get())
        self._update_actions()   # "Rip content" needs a source
        if source.kind == waw.NONE:
            self.v_waw_status.set("Choose your copy: a Steam folder or a disc.")
            if hasattr(self, "lbl_waw_status"):
                self.lbl_waw_status.configure(style="Hint.TLabel")
            return

        packs = list(self.packs)

        def work():
            ok, msg = waw.check_source(source)
            text = ("Using: " if ok else "Problem with the ") + waw.KIND_LABELS[source.kind] + \
                (f" - {msg}" if ok else f": {msg}")
            if source.kind == waw.NONE:
                text = msg
            extra = []
            if packs and source.kind not in (waw.STEAM, waw.NONE):
                missing = [Path(p).name for p in packs if not Path(p).is_file()]
                extra.append(f"Map packs: {len(packs)} download(s)" +
                             (f"; not found: {', '.join(missing)}." if missing else "."))
            elif packs and source.kind == waw.STEAM:
                extra.append("Steam has every map pack, so the downloads aren't used.")
            if gen == self._waw_gen:   # a newer check started meanwhile: its result wins
                self.q.put(("waw_status", " ".join([text] + notes + extra), ok and source.kind != waw.NONE))
        threading.Thread(target=work, daemon=True).start()

    # ------------------------------------------------------------------ building
    def _set_upscale_vars(self, model: str, noise: int, scale: int) -> None:
        self.v_upscale_model.set(upscale.MODELS.get(model, upscale.MODELS[upscale.DEFAULT_MODEL])[1])
        self.v_upscale_noise.set(upscale.NOISE_LEVELS.get(noise, upscale.NOISE_LEVELS[upscale.DEFAULT_NOISE]))
        self.v_upscale_scale.set(upscale.SCALES.get(scale, upscale.SCALES[upscale.DEFAULT_SCALE]))

    def _upscale_model_key(self) -> str:
        label = self.v_upscale_model.get()
        return next((k for k, (_, text) in upscale.MODELS.items() if text == label), upscale.DEFAULT_MODEL)

    def _upscale_noise_level(self) -> int:
        label = self.v_upscale_noise.get()
        return next((k for k, text in upscale.NOISE_LEVELS.items() if text == label), upscale.DEFAULT_NOISE)

    def _upscale_scale(self) -> int:
        label = self.v_upscale_scale.get()
        return next((k for k, text in upscale.SCALES.items() if text == label), upscale.DEFAULT_SCALE)

    def _options(self) -> BuildOptions:
        use = self.v_use_waw.get()   # unticked: no World at War at all, whatever is filled in
        return BuildOptions(
            cod3_source=clean_path_text(self.v_iso.get()),  # [acct2-decomp]
            waw_steam=self.v_steam.get().strip() if use else "",
            waw_xbox360=self.v_xbox.get().strip() if use else "",
            waw_pc_disc=self.v_pc.get().strip() if use else "", waw_alternative=self.v_alt.get(),
            waw_map_packs=list(self.packs) if use and not self.v_steam.get().strip() else [],
            build_linux=self.v_linux.get(), build_windows=self.v_windows.get(),
            output_dir=clean_path_text(self.v_out.get()), work_dir=self.v_work.get().strip() or str(common.default_work_dir()),
            jobs=self._jobs(), build_recomp=self.v_recomp.get(),
            appimage=self.v_appimage.get(), cleanup=self.v_cleanup.get(), keep_sdk=self.v_keep_sdk.get(),
            install_deps=self.v_install.get(), tracy=self.v_tracy.get(),  # [acct2-decomp] tracy
            upscale_textures=self.v_upscale.get(), upscale_model=self._upscale_model_key(),
            upscale_noise=self._upscale_noise_level(), upscale_scale=self._upscale_scale(),
            upscale_from_scratch=self.v_upscale.get() and self.v_upscale_again.get())

    def _start_build(self, overrides: Optional[dict] = None, what: str = "Build",
                     blocker: Optional[Callable[[BuildOptions, str], str]] = None,
                     done: Optional[tuple] = None) -> None:
        """Starts a build; `overrides` (BuildOptions fields) make it a
        repair that redoes only what's broken, or World at War's rip.
        `blocker` says why it can't start (default: Call of Duty 3's needs);
        `done` is the (label, command) the "Done" note offers."""
        if self.worker and self.worker.is_alive():
            return
        opts = self._options_with(overrides)
        why = (blocker or self._blocker)(opts, what)
        if why:
            self.v_status.set(why)
            return
        self._save()
        self.cancel.clear()
        common.APPROVAL.reset()
        common.APPROVAL.ask = self._ask_approval
        self._hide_banner()
        self._build_started = time.monotonic()
        self._build_what = what
        self._job_resumes = True     # the pipeline continues where it stopped
        self._task_actions = [done] if done else None
        self._task_quiet = False
        self.show_page("log")
        self._log_show_live()

        # [setup-layout] 2026-11-24 "Upscale every texture again" is spent once the upscaling step has begun (it
        # deletes the old copies first): a build that finishes or is canceled after that clears the box, so the
        # next Build carries on with the copies made instead of deleting them again.
        upscaled = {"began": False}

        def on_step(i, n, t):
            if t.startswith("Upscaling textures"):
                upscaled["began"] = True
            self.q.put(("step", i, n, t))

        def spent():
            if opts.upscale_from_scratch and upscaled["began"]:
                self.q.put(("call", lambda: self.v_upscale_again.set(False)))

        def work():
            self.log.debug(f"{what} pressed")   # [acct2-ocr] 2026-11-22
            try:
                with self.my_games.readable_disc(opts.cod3_source if self._takes_the_discs_files(opts) else "") as disc:
                    opts.cod3_source = disc or opts.cod3_source
                    Pipeline(opts, self.log, self.cancel, on_step=on_step).run()
                spent()
                self.q.put(("done", "good", self._where_summary(opts)))
            except common.Cancelled:
                spent()
                self.log.debug(f"{what}: canceled")
                self.q.put(("done", "warn", f"Press {what} to continue later."))  # [acct2-decomp] also Repair, Rip
            except SetupError as e:
                self.log.error(str(e))
                self.log.exception(e, what)   # [acct2-ocr] 2026-11-22 its traceback, as details
                self.q.put(("done", "bad", str(e)))
            except Exception as e:  # pragma: no cover
                self.log.exception(e, what)   # [acct2-ocr] 2026-11-22 the whole traceback (it was one line)
                self.q.put(("done", "bad", f"Unexpected error: {e}"))
        self.worker = threading.Thread(target=work, daemon=True)
        self.worker.start()
        self._update_build_state()
        self._tick()

    @staticmethod
    def _takes_the_discs_files(opts: BuildOptions) -> bool:
        """A repair or a rip of another game leaves Call of Duty 3's disc alone (Pipeline.preflight)."""
        return not opts.only_steps or "assets" in opts.only_steps

    def _tick(self) -> None:
        """The time the build has taken, next to the status."""
        if self.worker and self.worker.is_alive():
            self.v_elapsed.set(format_duration(time.monotonic() - self._build_started))
            self.root.after(1000, self._tick)

    def _start_task(self, what: str, work: Callable[[common.Runner], str],
                    actions: Optional[List[tuple]] = None) -> None:
        """Runs a job other than a build on the worker thread (a new copy,
        building a Rust tool): Cancel stops it, progress and status show in
        the bottom bar, and its output goes to the log. `work` returns the
        text of the "Done" note; with `actions` None, no note (the status
        line says it)."""
        if self.worker and self.worker.is_alive():
            self.v_status.set("Busy: wait for the job running now, or cancel it.")
            return
        self.cancel.clear()
        common.APPROVAL.ask = self._ask_approval   # anything to download is listed first
        self._hide_banner()
        self._build_started = time.monotonic()
        self._build_what = what
        self._job_resumes = False
        self._task_actions = list(actions) if actions is not None else []
        self._task_quiet = actions is None
        self.v_progress.set(0)
        self.log.step(what)

        def run():
            started = time.monotonic()
            try:
                text = work(common.Runner(self.log, self.cancel))
                self.log.debug(f"{what}: done in {time.monotonic() - started:.1f} s")   # [acct2-ocr] 2026-11-22
                self.q.put(("done", "good", text or ""))
            except common.Cancelled:
                self.log.debug(f"{what}: canceled after {time.monotonic() - started:.1f} s")
                self.q.put(("done", "warn", "Canceled."))
            except SetupError as e:
                self.log.error(str(e))
                self.log.exception(e, what)   # [acct2-ocr] 2026-11-22 its traceback, as details
                self.q.put(("done", "bad", str(e)))
            except Exception as e:  # pragma: no cover - unexpected
                self.log.exception(e, what)   # [acct2-ocr] 2026-11-22 the whole traceback (it was one line)
                self.q.put(("done", "bad", f"Unexpected error: {e}"))
        self.worker = threading.Thread(target=run, daemon=True)
        self.worker.start()
        self.v_status.set(f"{what}...")
        self._update_build_state()
        self._tick()

    def _build_done(self, kind: str, text: str) -> None:
        took = format_duration(time.monotonic() - self._build_started)
        what = getattr(self, "_build_what", "Build")
        actions = getattr(self, "_task_actions", None)
        self.root.title(common.APP_NAME)
        self.v_elapsed.set("")
        self.v_progress.set(1.0 if kind == "good" else self.v_progress.get())
        self._update_build_state()
        self._needs_soon(200)   # [acct2-decomp] what is installed now
        self._refresh_maps()
        self.my_games.refresh()
        self.my_games.add_packs()   # those found before there was a game to put them in, or while the job ran
        if hasattr(self, "_refresh_censored"):
            self._refresh_censored()   # [acct2-decomp] a job may have swapped (or failed to swap) them
        if kind == "good" and actions is not None:
            # A rip or another job: its own note; a quiet one (starting the
            # LAN server) leaves the status line to what it started.
            quiet = getattr(self, "_task_quiet", False)
            if text:
                self.log.info(text)
            if quiet:
                self.v_progress.set(0)
                if text:
                    self.v_status.set(text.splitlines()[0])
            else:
                self.v_status.set(f"{what} finished in {took}.")
                self._show_banner("good", f"Done: {what.lower()} finished in {took}.",
                                  text or "Details are on the Log page.", actions)
            self._output_changed()
        elif kind == "good":
            self.v_status.set(f"{what} finished in {took}.")
            self.log.info(text)
            self._show_banner("good", f"Done: {what.lower()} finished in {took}.",
                              "Everything is in the output folder. Play starts the game; Where things go lists "
                              "every folder.",
                              [("Play", lambda: self.show_page("play")), ("Where things go", self._show_locations)])
            self._output_changed()
        elif kind == "warn":
            self.v_status.set(f"Canceled after {took}.")
            self._show_banner("warn", f"Canceled after {took}.", text, [])
            if getattr(self, "page", "") == "camos_gloves" and hasattr(self, "_camos_gloves"):
                self._camos_gloves.refresh()
        else:
            self.v_status.set(text.splitlines()[0] if text else "Stopped.")
            self._show_banner("bad", f"{what} stopped after {took}.", text,
                              [("Show log", lambda: self.show_page("log"))])
            if getattr(self, "page", "") == "camos_gloves" and hasattr(self, "_camos_gloves"):
                self._camos_gloves.refresh()

    def _cancel(self) -> None:
        self.cancel.set()
        self.v_status.set("Canceling...")

    def _tools_dir(self) -> Path:
        return Path(self.v_work.get() or common.default_work_dir()) / "tools"

    def _jobs(self) -> int:
        """Build threads; an empty or garbled box means the recommended number."""
        try:
            return min(max(1, common.cpu_count()), max(1, int(self.v_jobs.get())))  # [acct2-decomp] the box's own limit
        except (tk.TclError, ValueError):
            return common.recommended_jobs()

    # ------------------------------------------------------------------ approval
    def _ask_approval(self, items: List[common.Install]) -> bool:
        """Called from the build thread: shows the list in the window and
        waits for the answer (no answer, a closed window or Cancel = no)."""
        done = threading.Event()
        answer: dict = {}
        self.q.put(("approve", items, done, answer))
        while not done.wait(0.2):
            if self.cancel.is_set():
                return False
        return bool(answer.get("ok"))

    def _show_approval(self, items: List[common.Install], done: threading.Event, answer: dict) -> None:
        """What will be downloaded and installed, from where, into which
        folder; nothing happens until "Download and install" (owner,
        2026-10-10)."""
        rows = [(i.what + (f"  ({i.size})" if i.size else ""), i.source, i.where) for i in items]

        def finish(ok: bool) -> None:
            answer["ok"] = ok
            done.set()
        self._table_window("Approve downloads",
                           "These will be downloaded and installed. Nothing happens until you approve.",
                           ["What", "From", "Goes into"], rows,
                           "Downloads are pinned releases checked against their SHA-256 (see docs/SOURCES.md). "
                           "\"Where things go\" lists every folder the tool uses.",
                           [("Download and install", lambda: finish(True)), ("Cancel", lambda: finish(False))],
                           on_close=lambda: finish(False))

    def _where_summary(self, opts: BuildOptions) -> str:
        out = Path(opts.output_dir)
        if opts.only_steps == ["waw"]:
            return f"World at War's files: {out / waw.OUTPUT_DATA}"
        return (f"The game and the ripped files: {out}\n"
                f"Saves, game settings and logs: {out / 'userdata'}\n"
                f"Downloaded tools (kept for the next build): {Path(opts.work_dir) / 'tools'}")

    def _table_window(self, title: str, heading: str, columns: List[str], rows: List[tuple], note: str,
                      buttons: List[tuple], on_close: Optional[Callable[[], None]] = None,
                      open_column: Optional[int] = None) -> None:
        """A table that follows the font size and the screen: long text wraps
        at the width in view, the rows scroll, the buttons stay in view. The
        first button is the main one."""
        d = widgets.dialog(self.root, title)
        ttk.Label(d, text=heading, style="Heading.TLabel", wraplength=px(640), justify="left").pack(
            side="top", anchor="w", padx=px(16), pady=(px(14), px(8)))
        bar = ttk.Frame(d)
        bar.pack(side="bottom", fill="x", padx=px(16), pady=px(14))
        if note:
            hint(d, note).pack(side="bottom", anchor="w", padx=px(16))
        body = ScrollFrame(d)
        body.pack(side="top", fill="both", expand=True, padx=px(16))
        t = body.inner
        for c, name in enumerate(columns):
            ttk.Label(t, text=name, style="Bold.TLabel").grid(row=0, column=c, sticky="w", padx=(0, px(12)),
                                                             pady=(0, px(4)))
            t.columnconfigure(c, weight=1 if c else 0)
        for r, row in enumerate(rows, start=1):
            for c, text in enumerate(row):
                lbl = ttk.Label(t, text=text, justify="left", style="Bold.TLabel" if c == 0 else "Hint.TLabel")
                lbl.grid(row=r, column=c, sticky="nw", padx=(0, px(12)), pady=px(3))
            if open_column is not None and Path(row[open_column]).is_dir():
                folder = row[open_column]
                ttk.Button(t, text="Open", command=lambda f=folder: self._open(f)).grid(
                    row=r, column=len(row), sticky="ne", pady=px(3))

        def close(action: Optional[Callable[[], None]] = None) -> None:
            try:
                d.grab_release()
            except tk.TclError:
                pass
            d.destroy()
            if action:
                action()
        for i, (text, action) in enumerate(reversed(buttons)):
            ttk.Button(bar, text=text, command=lambda a=action: close(a),
                       style="Accent.TButton" if i == len(buttons) - 1 else "TButton").pack(
                side="right", padx=(px(6), 0))
        if on_close:
            d.protocol("WM_DELETE_WINDOW", lambda: close(on_close))
            d.bind("<Escape>", lambda e: close(on_close))
        else:
            d.protocol("WM_DELETE_WINDOW", close)
            d.bind("<Escape>", lambda e: close())
        sw, sh = d.winfo_screenwidth(), d.winfo_screenheight()
        w, h = min(px(860), int(sw * 0.85)), min(px(560), int(sh * 0.8))
        d.update_idletasks()
        x = self.root.winfo_rootx() + max(0, (self.root.winfo_width() - w) // 2)
        y = self.root.winfo_rooty() + max(0, (self.root.winfo_height() - h) // 3)
        d.geometry(f"{w}x{h}+{max(0, min(x, sw - w))}+{max(0, min(y, sh - h))}")
        d.minsize(min(w, px(420)), min(h, px(240)))
        d.deiconify()
        try:
            d.grab_set()
        except tk.TclError:
            pass
        d.focus_set()

    # ------------------------------------------------------------------ plumbing
    def _poll(self) -> None:
        # Rescheduled first, and never run inside itself: a dialog opened
        # from here can't start a second chain of polls.
        self.root.after(100, self._poll)
        if self._in_poll:
            return
        self._in_poll = True
        pending_logs: List[tuple] = []
        last_progress_frac = None
        last_status_text: Optional[str] = None
        try:
            for _ in range(500):
                msg = self.q.get_nowait()
                kind = msg[0]
                if kind == "log":
                    _, k, text, frac = msg
                    if k == "progress":
                        if frac is not None:
                            last_progress_frac = frac
                        if text:
                            last_status_text = text
                    else:
                        pending_logs.append((k, text))
                        if k in ("step", "warn", "error"):   # [acct2-ocr] 2026-11-22 the first line (not a traceback)
                            last_status_text = (text.strip().splitlines() or [""])[0]
                    continue
                if pending_logs:
                    self._append_batch(pending_logs)
                    pending_logs.clear()
                if kind == "step":
                    _, i, n, title = msg
                    self.root.title(f"{common.APP_NAME} - [{i + 1}/{n}] {title}")
                    last_progress_frac = 0
                elif kind == "done":
                    self._build_done(msg[1], msg[2])
                elif kind == "set":
                    msg[1].set(msg[2])
                elif kind == "waw_status":
                    self.v_waw_status.set(msg[1])
                    self.lbl_waw_status.configure(style="Good.TLabel" if msg[2] else "Warn.TLabel")
                elif kind == "iso_status":
                    self.v_iso_status.set(msg[1])
                    self.lbl_iso_status.configure(style="Good.TLabel" if msg[2] else "Warn.TLabel")
                    self._iso_checked = (clean_path_text(self.v_iso.get()), bool(msg[2]))   # [acct2-decomp]
                    self._update_build_state()
                elif kind == "approve":
                    self._show_approval(msg[1], msg[2], msg[3])
                elif kind == "checked":
                    self._show_check(*msg[1:])
                elif kind == "info":
                    last_status_text = None
                    self.v_status.set("Ready.")
                    self._info(msg[1], msg[2])
                elif kind == "error":
                    last_status_text = None
                    self.v_status.set("Ready.")
                    self._info("Error", msg[1], kind="error")
                elif kind == "refresh":
                    self._refresh_maps()
                elif kind == "call":
                    msg[1]()
        except queue.Empty:
            pass
        finally:
            if pending_logs:
                self._append_batch(pending_logs)
            if last_progress_frac is not None:
                self.v_progress.set(last_progress_frac)
            if last_status_text is not None:
                self.v_status.set(last_status_text)
            self._in_poll = False

    # ------------------------------------------------------------------ settings
    def _settings(self) -> dict:
        """The build and play settings: what config/settings.json holds and
        what a profile keeps."""
        return {
            "cod3_source": self.v_iso.get(), "waw_steam": self.v_steam.get(), "waw_xbox360": self.v_xbox.get(),
            "waw_pc_disc": self.v_pc.get(), "waw_alternative": self.v_alt.get(), "waw_map_packs": self.packs,
            "use_waw": self.v_use_waw.get(),
            "build_linux": self.v_linux.get(), "build_windows": self.v_windows.get(),
            "output_dir": self.v_out.get(),
            "work_dir": self.v_work.get(), "jobs": self._jobs(), "build_recomp": self.v_recomp.get(),
            "appimage": self.v_appimage.get(), "install_deps": self.v_install.get(),
            "cleanup": self.v_cleanup.get(), "keep_sdk": self.v_keep_sdk.get(),
            "tracy": self.v_tracy.get(),   # [acct2-decomp]
            "upscale_textures": self.v_upscale.get(), "upscale_model": self._upscale_model_key(),
            "upscale_noise": self._upscale_noise_level(), "upscale_scale": self._upscale_scale(),
            "cod3_windowed": self.v_cod3_windowed.get(), "cod3_args": self.v_cod3_args.get(),
            **self._pc_settings(),
            **self._bro_settings(),   # [acct2-bro]
            **self._fh_settings(),   # [acct2-decomp] 2026-11-21
            **self._port_settings(),   # [waw-decomp]
        }

    def _apply_settings(self, s: dict) -> None:
        """Fills the form from a settings dict (a loaded profile); keys it
        doesn't have stay as they are."""
        strings = {"cod3_source": self.v_iso, "waw_steam": self.v_steam, "waw_xbox360": self.v_xbox,
                   "waw_pc_disc": self.v_pc, "waw_alternative": self.v_alt, "output_dir": self.v_out,
                   "work_dir": self.v_work, "cod3_args": self.v_cod3_args}
        bools = {"use_waw": self.v_use_waw, "build_linux": self.v_linux, "build_windows": self.v_windows,
                 "build_recomp": self.v_recomp, "appimage": self.v_appimage, "install_deps": self.v_install,
                 "cleanup": self.v_cleanup, "keep_sdk": self.v_keep_sdk, "tracy": self.v_tracy,  # [acct2-decomp]
                 "upscale_textures": self.v_upscale, "cod3_windowed": self.v_cod3_windowed}
        for k, var in strings.items():
            if isinstance(s.get(k), str):
                var.set(s[k])
        for k, var in bools.items():
            if isinstance(s.get(k), bool):
                var.set(s[k])
        if isinstance(s.get("jobs"), int):
            self.v_jobs.set(s["jobs"])
        self._set_upscale_vars(s.get("upscale_model", self._upscale_model_key()),
                               s.get("upscale_noise", self._upscale_noise_level()),
                               s.get("upscale_scale", self._upscale_scale()))
        if isinstance(s.get("waw_map_packs"), list):
            self._set_packs([p for p in s["waw_map_packs"] if isinstance(p, str) and p])
        self._pc_apply_settings(s)
        self._bro_apply_settings(s)   # [acct2-bro]
        self._fh_apply_settings(s)   # [acct2-decomp] 2026-11-21
        self._port_apply_settings(s)   # [waw-decomp]
        self._update_versions()
        self._update_upscale()
        self._validate_waw()
        self._update_build_state()

    def _ui_settings(self) -> dict:
        ui = self.tabs.to_settings()   # the tab in view, each tab's page, theme and accent
        try:
            zoomed = (self.root.state() == "zoomed") if IS_WINDOWS else bool(int(self.root.attributes("-zoomed")))
        except (tk.TclError, ValueError):
            zoomed = False
        ui["ui_zoomed"] = zoomed
        if zoomed or self.root.state() != "normal":
            for key in (WindowSize.SETTING, WindowSize.SCALE_SETTING):
                ui[key] = self._saved_ui.get(key) or ""
        else:
            ui.update(WindowSize.to_save(self.root.winfo_width(), self.root.winfo_height()))
        return ui

    def _save(self) -> None:
        from .profiles import PATH_KEYS
        kept = {**self._settings(), **self.my_games.settings()}
        common.write_json(SETTINGS_FILE, {**ProjectPaths().for_saving(kept, PATH_KEYS + (MyGames.FILES_SETTING,)),
                                          **self._ui_settings()})

    def _save_quietly(self) -> None:
        try:
            self._save()
        except OSError:
            pass

    def _on_close(self) -> None:
        """Quitting while a job or a LAN server runs asks once, naming both;
        nothing is stopped unless the answer is yes."""
        job = bool(self.worker and self.worker.is_alive())
        servers = self._pc_servers_running()
        if job or servers:
            what = []
            if job:
                what.append(f"{getattr(self, '_build_what', 'A build')} is running")
            if servers:
                what.append(f"the {' and '.join(servers)} LAN server{'s are' if len(servers) > 1 else ' is'} running")
            text = "; ".join(what)
            several = (job and servers) or len(servers) > 1
            text = text[0].upper() + text[1:] + f". Stop {'them' if several else 'it'} and quit?"
            if job and getattr(self, "_job_resumes", False):
                text += "\nA build continues where it stopped next time."
            if not widgets.ask_yes_no(self.root, "Still running", text, yes="Stop and quit", no="Keep running",
                                      danger=True):
                return
            if job:
                self.cancel.set()
            self._pc_stop_all_servers()
        try:
            self._save()
        except Exception as e:  # noqa: BLE001 - never keep the window from closing
            self.log.exception(e, "saving the settings on close")   # [acct2-ocr] 2026-11-22
        self.log.debug("window closed" + (" (a job was canceled)" if job else ""))
        self.root.destroy()


def run(launcher: bool = False) -> int:
    if IS_WINDOWS:
        # Sharp text at Windows' display scaling instead of a stretched
        # bitmap (Tk then sizes its fonts for the real DPI).
        try:
            import ctypes
            ctypes.windll.shcore.SetProcessDpiAwareness(1)
        except (AttributeError, OSError):
            pass
    # [acct2-ocr] 2026-11-22 this start's session log (cod3_waw_setup.main starts it first; this is for a start
    # without it), with the window's own versions
    common.start_session_log("the window" + (" (launcher)" if launcher else ""))
    name_this_program()
    root = tk.Tk()
    common.session_info(f"window: Tk {root.tk.call('info', 'patchlevel')}, windowing system "
                        f"{root.tk.call('tk', 'windowingsystem')}, screen {root.winfo_screenwidth()}x"
                        f"{root.winfo_screenheight()}, setup tool {TOOL_VERSION}")
    apply_desktop_scale(root)
    theme.setup_fonts(root, windows=IS_WINDOWS)
    app = App(root, launcher)

    def tk_error(kind, value, tb):
        """An error in a button's or a timer's code: Tk only printed it to the console (often hidden). Now the
        log has it, with its traceback, and the status line says so."""
        import traceback as _tb
        app.log.error(f"In the window's code: {kind.__name__}: {value}\n" +
                      "".join(_tb.format_exception(kind, value, tb)).rstrip())
        try:
            app.v_status.set(f"Something went wrong ({kind.__name__}: {value}); the Log page has the details.")
        except Exception:   # noqa: BLE001 - the window may be half built
            pass
    root.report_callback_exception = tk_error
    app.log.debug(f"settings: {SETTINGS_FILE}; config folder {app.config_dir}")
    root.mainloop()
    common.end_session_log(0)
    return 0
