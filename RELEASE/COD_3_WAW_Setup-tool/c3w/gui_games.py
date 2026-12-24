"""The game tabs: the strip of tabs across the top, the header drawn for
each game, each tab's own sidebar, and the pages of the World at War, Call
of Duty 2 and United Offensive tabs.

- Big Red One [acct2-bro]: Set up (your Xbox disc, then Build: c3w/bro.py) and
  Play (gui_tabkit.py has the ones in use).
- World at War: Content (its sources, map packs and "Rip content", moved
  here from Call of Duty 3's Set up page) and Mods & maps (when switched on).
- United Offensive: New copy (the tool newcopy: find the install, make and
  check the data-only copy) and LAN server (iw-server, started and stopped
  from here). [f2-menus] 2026-11-10: Call of Duty 2's tab had the two pages
  too; the owner took them out (games.py).
- Every tab's Port status section, at the top of its About page
  ([setup-layout] 2026-11-24; it was a page of its own).

A mixin for gui.App, like gui_pages.Pages: it uses the App's variables and
helpers (v_out, _row, _open, _info, _start_task ...).
"""
from __future__ import annotations

import subprocess
import threading
import time
import tkinter as tk
import tkinter.font as tkfont
from pathlib import Path
from tkinter import ttk
from typing import Dict, List, Optional

from . import bro, common, disc_hd, games, gui_art, pc_games, theme, upscale, waw, widgets
from .common import IS_WINDOWS, SetupError
from .menu_lettering import MenuLetterings
from .pipeline import TOOL_VERSION
from .small_window import ActionButtons
from .widgets import hint, px, section, tip

DISC_TYPES = [("Discs, packed or not", "*.iso *.ISO *.7z *.rar *.zip")]
HERO_H = games.HERO_H                   # the header's usual height, for the first window size
# The main buttons in the bottom bar: (key, label). Upper case, like a launcher's.
ACTION_LABELS = {"build": "BUILD", "play": "PLAY", "rip": "RIP CONTENT", "copy": "MAKE A NEW COPY",
                 "server": "START LAN SERVER", "stop": "STOP SERVER"}
BRO_DEFAULT_SIZE = "Default"   # [acct2-bro] the window size list's first entry: the port's own size
STATE_STYLES = {games.READY: "ChipGood.TLabel", games.TESTING: "ChipWarn.TLabel", games.NEXT: "ChipInfo.TLabel",
                games.LATER: "ChipDim.TLabel"}


def show_text(label, text: str) -> None:
    """A gridded label that takes no room while it has nothing to say."""
    label.configure(text=text)
    if text:
        label.grid()
    else:
        label.grid_remove()


def language_label(lang: str) -> str:
    return lang.title() if lang else "Automatic"


def language_value(label: str) -> str:
    return "" if label in ("", "Automatic") else label.lower()


class Games:
    # ------------------------------------------------------------------ tab bar and header
    def _build_tabbar(self, parent) -> ttk.Frame:
        """The game tabs across the top: one per game, each with a colored
        line under it (the game's own accent; bright when selected)."""
        bar = ttk.Frame(parent, style="TabBar.TFrame")
        box = self.tab_badge_box = ttk.Frame(bar, style="TabBar.TFrame", width=px(200))
        box.pack(side="left", fill="y")
        box.pack_propagate(False)
        self.tab_badge = ttk.Label(box, text="SETUP TOOL", style="TabBar.TLabel")
        self.tab_badge.pack(side="left", padx=(px(18), 0))
        self.tab_items: Dict[str, dict] = {}
        for g in games.GAMES:
            cell = ttk.Frame(bar, style="TabBar.TFrame")
            cell.pack(side="left", fill="y")
            btn = ttk.Button(cell, text=g.tab.upper(), style="GameTab.TButton", cursor="hand2",
                             command=lambda gid=g.id: self.show_game(gid))
            btn.pack(side="top", fill="both", expand=True)
            line = tk.Frame(cell, height=px(3))
            line.c3w_role = "tabline"
            line.pack(side="bottom", fill="x")
            tip(btn, f"{g.name}  (Ctrl+Tab: next tab)")
            self.tab_items[g.id] = {"button": btn, "line": line}
        return bar

    def _build_hero(self, parent) -> tk.Canvas:
        cv = tk.Canvas(parent, height=px(HERO_H), highlightthickness=0, borderwidth=0)
        cv.c3w_role = "hero"
        cv.bind("<Configure>", lambda e: self._redraw_hero_soon(), add="+")
        self._hero_pending = False
        self._hero_size = (0, 0, "")
        self._hero_h = px(HERO_H)
        return cv

    def _fit_hero(self, window_h: int) -> None:
        """The header's height for the window's (hidden in a low window)."""
        want = games.hero_height(window_h, widgets.ui_scale())
        if want == self._hero_h:
            return
        self._hero_h = want
        if want:
            self.hero.configure(height=want)
            self.hero.grid()
            self._redraw_hero_soon()
        else:
            self.hero.grid_remove()

    def _redraw_hero_soon(self) -> None:
        if not self._hero_pending:
            self._hero_pending = True
            self.root.after_idle(self._redraw_hero)

    def _redraw_hero(self, force: bool = False) -> None:
        self._hero_pending = False
        cv = self.hero
        if not self._hero_h:
            return    # hidden in a low window
        g = games.game(self.tabs.game)
        strong = self.tabs.theme_for(g.id) == "contrast"
        key = (cv.winfo_width(), cv.winfo_height(), g.id + theme.current["accent"] + theme.current["bg"] + str(strong))
        if key == self._hero_size and not force:
            return
        self._hero_size = key
        ui = tkfont.Font(root=self.root, name="TkDefaultFont", exists=True).actual("family")
        gui_art.draw_hero(cv, g.id, g.wordmark, g.tagline, theme.current, self._title_fonts.of_game(g.id), ui,
                          MenuLetterings.of_game(g.id).mark, strong=strong)

    def _color_tabs(self, c: Dict[str, str]) -> None:
        """Each tab's line in its own game's accent (dim unless selected)."""
        for gid, item in getattr(self, "tab_items", {}).items():
            selected = gid == self.tabs.game
            item["button"].configure(style="GameTabSelected.TButton" if selected else "GameTab.TButton")
            if selected:
                color = c["accent"]
            else:
                own = theme.colors(self.tabs.theme_for(gid), self.tabs.accent_for(gid))["accent"]
                color = theme.mix(c["tabbar"], own, 0.55)
            try:
                item["line"].configure(background=color)
            except tk.TclError:
                pass

    def show_game(self, game_id: str, page: Optional[str] = None) -> None:
        """Switches to a game's tab: its look, its sidebar, its main buttons
        and its last page (or `page`)."""
        if game_id not in self.page_lists:
            return
        changed = game_id != self.tabs.game or not getattr(self, "_shown_game", None)
        _, page = self.tabs.show(game_id, page)
        if changed:
            self._shown_game = game_id
            for gid, nav in self.navs.items():
                if gid == game_id:
                    nav.pack(side="top", fill="x")
                else:
                    nav.pack_forget()
            for gid, frame in self.action_frames.items():
                if gid == game_id:
                    frame.pack(side="left")
                else:
                    frame.pack_forget()
            g = games.game(game_id)
            self.cb_theme.configure(values=[theme.picker_label(t, g.palette) for t in theme.palettes_for(g.palette)])
            self._apply_look()
            self._update_build_state()
        self.show_page(page)

    def _step_game(self, delta: int) -> str:
        self.show_game(self.tabs.step(delta))
        return "break"

    def _apply_look(self) -> None:
        """The current tab's colors and accent."""
        gid = self.tabs.game
        self.accent = self.tabs.accent_for(gid)
        self.v_theme.set(theme.picker_label(self.tabs.theme_for(gid), games.game(gid).palette))
        theme.set_title_font(self.root, self._title_fonts.of_game(gid))
        theme.apply(self.root, self.tabs.theme_for(gid), self.accent, px)
        self._redraw_hero(force=True)

    def _build_navs(self) -> None:
        """Each tab's sidebar: a button and marker stripe per page."""
        self.navs: Dict[str, ttk.Frame] = {}
        self.nav_items: Dict[tuple, tuple] = {}
        for g in games.GAMES:
            nav = ttk.Frame(self.nav_host, style="Sidebar.TFrame")
            self.navs[g.id] = nav
            for i, key in enumerate(self.page_lists[g.id]):
                label = games.PAGE_LABELS[key]
                row = ttk.Frame(nav, style="Sidebar.TFrame")
                row.pack(fill="x")
                stripe = tk.Frame(row, width=px(4))
                stripe.c3w_role = "stripe"
                stripe.pack(side="left", fill="y")
                btn = ttk.Button(row, text=label, style="Nav.TButton", command=lambda k=key: self.show_page(k))
                btn.pack(side="left", fill="x", expand=True)
                tip(btn, f"{label}  (Ctrl+{i + 1})" if i < 9 else label)
                self.nav_items[(g.id, key)] = (btn, stripe)

    def _show_nth_page(self, n: int) -> None:
        pages = self.page_lists[self.tabs.game]
        if n < len(pages):
            self.show_page(pages[n])

    # ------------------------------------------------------------------ the bottom bar's buttons
    def _build_actions(self, host) -> None:
        """Each tab's main buttons for the bottom bar (only the current tab's
        are shown)."""
        self.action_frames: Dict[str, ttk.Frame] = {}
        self.pc_actions: Dict[str, dict] = {}
        for g in games.GAMES:
            f = ttk.Frame(host)
            self.action_frames[g.id] = f
            if g.id == games.COD3:
                self.btn_build = ttk.Button(f, text=ACTION_LABELS["build"], style="Big.Accent.TButton",
                                            command=self._start_build)
                self.btn_build.pack(side="left")
                tip(self.btn_build, "Rip the game and build what's ticked on Set up (Ctrl+B). Nothing is "
                    "downloaded before you approve the list.", reason=self.v_build_reason.get)
                self.btn_play_bar = ttk.Button(f, text=ACTION_LABELS["play"], style="Big.TButton",
                                               command=self._play_cod3)
                self.btn_play_bar.pack(side="left", padx=(px(6), 0))
                tip(self.btn_play_bar, "Start Call of Duty 3.", reason=lambda: self._play_exe()[1]
                    if self._play_exe()[0] is None else "")
            elif g.id == games.BRO:   # [acct2-bro]
                build = ttk.Button(f, text=ACTION_LABELS["build"], style="Big.Accent.TButton", command=self._bro_build)
                build.pack(side="left")
                tip(build, "Build Big Red One from your disc (Ctrl+B). Nothing is downloaded before you approve the "
                    "list.", reason=self._bro_build_reason)
                play = ttk.Button(f, text=ACTION_LABELS["play"], style="Big.TButton", command=self._play_bro)
                play.pack(side="left", padx=(px(6), 0))
                tip(play, "Start Big Red One.", reason=self._bro_play_reason)
                self.bro_actions = {"build": build, "play": play}
            elif g.id == games.FH:   # [acct2-decomp] 2026-11-21 (gui_fh.py)
                self._fh_make_actions(f, ACTION_LABELS)
            elif g.id in games.X360_PORTS:   # [waw-decomp] Build and Play (gui_ports.py); World at War also rips
                self._port_make_actions(f, g.id, ACTION_LABELS)
                if g.id == games.WAW:
                    self.btn_rip = ttk.Button(f, text=ACTION_LABELS["rip"], style="Big.TButton", command=self._start_rip)
                    self.btn_rip.pack(side="left", padx=(px(6), 0))
                    tip(self.btn_rip, "Rip World at War's files for Call of Duty 3 (its Content page).",
                        reason=self._rip_blocker)
            else:   # United Offensive: the Rust tools' New copy and LAN server
                copy = ttk.Button(f, text=ACTION_LABELS["copy"], style="Big.Accent.TButton",
                                  command=lambda gid=g.id: self._pc_make_copy(gid))
                copy.pack(side="left")
                tip(copy, "Make a copy of the game with only its data (Ctrl+B).",   # [f2-menus] no "Rust engine"
                    reason=lambda gid=g.id: self._pc_copy_reason(gid))
                server = ttk.Button(f, text=ACTION_LABELS["server"], style="Big.TButton",
                                    command=lambda gid=g.id: self._pc_server_toggle(gid))
                server.pack(side="left", padx=(px(6), 0))
                tip(server, "Start or stop the LAN server.", reason=lambda gid=g.id: self._pc_server_reason(gid))
                self.pc_actions[g.id] = {"copy": copy, "server": server}

    def _compact_actions(self, compact: bool) -> None:
        """In a narrow or low window the bottom bar's buttons are the usual
        size (all of them, so they stay one height)."""
        self._actions_compact = compact
        ActionButtons.set_small(self._action_buttons(), compact)

    def _action_buttons(self) -> List[ttk.Button]:
        out = [self.btn_build, self.btn_play_bar, self.btn_rip, self.btn_cancel, self.btn_open_out]
        out += list(getattr(self, "bro_actions", {}).values())   # [acct2-bro]
        out += list(getattr(self, "fh_actions", {}).values())   # [acct2-decomp] 2026-11-21
        out += self._port_action_buttons()   # [waw-decomp]
        for b in self.pc_actions.values():
            out += [b["copy"], b["server"]]
        return out

    def _action_style(self, accent: bool) -> str:
        style = "Accent.TButton" if accent else "TButton"
        return style if getattr(self, "_actions_compact", False) else "Big." + style

    def _main_action(self) -> None:
        """Ctrl+B: the current tab's main button."""
        gid = self.tabs.game
        if gid == games.COD3:
            self._shortcut_build()
        elif gid == games.BRO:   # [acct2-bro]
            why = self._bro_build_reason()
            if why:
                self.v_status.set(why)
            else:
                self._bro_build()
        elif gid == games.FH:   # [acct2-decomp] 2026-11-21
            why = self._fh_build_reason()
            if why:
                self.v_status.set(why)
            else:
                self._fh_build()
        elif gid in games.X360_PORTS:   # [waw-decomp]
            why = self._port_build_reason(gid)
            if why:
                self.v_status.set(why)
            else:
                self._port_build(gid)
        elif gid == games.WAW:
            if str(self.btn_rip.cget("state")) != "disabled":
                self._start_rip()
            elif self.v_build_reason.get():
                self.v_status.set(self.v_build_reason.get())
        else:
            why = self._pc_copy_reason(gid)
            if why:
                self.v_status.set(why)
            else:
                self._pc_make_copy(gid)

    def _update_actions(self) -> None:
        """Every tab's main buttons on or off, and the current tab's reason
        under them."""
        if not hasattr(self, "btn_rip"):
            return
        busy = bool(self.worker and self.worker.is_alive())
        exe, _ = self._play_exe()
        # The highlighted button is the next step: Build until the game is
        # built, then Play (owner 2026-10-19: Build "shouldn't be green after
        # it's succeeded"; the highlight is the accent color).
        self.btn_build.configure(style=self._action_style(accent=not exe))
        self.btn_play_bar.configure(state="normal" if exe else "disabled", style=self._action_style(accent=bool(exe)))
        rip_why = "" if busy else self._rip_blocker()
        self.btn_rip.configure(state="disabled" if busy or rip_why else "normal")
        bro_why = self._bro_update_actions(busy)   # [acct2-bro]
        fh_why = self._fh_update_actions(busy)   # [acct2-decomp] 2026-11-21
        port_why = self._port_update_actions(busy)   # [waw-decomp]
        for gid, b in self.pc_actions.items():
            copy_why = self._pc_copy_reason(gid)
            b["copy"].configure(state="disabled" if copy_why else "normal")
            running = self._pc_server_running(gid)
            b["server"].configure(text=ACTION_LABELS["stop" if running else "server"],
                                  style=self._action_style(accent=running),
                                  state="disabled" if self._pc_server_reason(gid) else "normal")
        gid = self.tabs.game
        if gid == games.BRO:   # [acct2-bro]
            reason = bro_why
        elif gid == games.FH:   # [acct2-decomp] 2026-11-21
            reason = fh_why
        elif gid in games.X360_PORTS:   # [waw-decomp]
            reason = port_why.get(gid, "")
        elif gid == games.WAW:
            reason = rip_why
        elif gid in self.pc_actions:
            reason = "" if busy else (self._pc_copy_reason(gid) or "")
        else:
            return   # Call of Duty 3's reason is set by _update_build_state
        self.v_build_reason.set(reason)
        if reason:
            self.lbl_reason.grid()
        else:
            self.lbl_reason.grid_remove()

    def _reason_clicked(self) -> None:
        """The reason under the main button was clicked: the page that fixes it."""
        gid = self.tabs.game
        self.show_page({games.COD3: "setup", games.BRO: "bro_setup",   # [acct2-bro]
                        games.FH: "fh_setup",   # [acct2-decomp] 2026-11-21
                        **{port: f"{port}_setup" for port in games.X360_PORTS}}.get(gid, f"{gid}_copy"))


    # ------------------------------------------------------------------ Big Red One [acct2-bro] (c3w/bro.py)
    def _init_bro_settings(self, s: dict) -> None:
        """Big Red One's disc and Play choices, from settings.json."""
        play = bro.PlayOptions.from_settings(s)
        self.v_bro_source = tk.StringVar(value=s.get("bro_source") if isinstance(s.get("bro_source"), str) else "")
        self.v_bro_level = tk.StringVar()
        self.v_bro_size = tk.StringVar()
        self.v_bro_fullscreen = tk.BooleanVar()
        self.v_bro_vsync = tk.BooleanVar()
        self.v_bro_mouse_look = tk.BooleanVar()
        self.v_bro_mouse_speed = tk.StringVar()
        self.v_bro_mute = tk.BooleanVar()
        # [setup-layout] 2026-11-25 HD textures (c3w/disc_hd.py): made by a build, used and added to by a start
        self.v_bro_hd = tk.BooleanVar()
        self.v_bro_save_textures = tk.BooleanVar()
        self.v_bro_hd_build = tk.BooleanVar(value=s.get("bro_hd_build") is True)
        self.v_bro_hd_status = tk.StringVar(value="")
        self.v_bro_language = tk.StringVar()   # [setup-layout] 2026-11-25 (bro.LANGUAGES)
        if not hasattr(self, "v_clear_lift_cache"):
            self.v_clear_lift_cache = tk.BooleanVar(value=False)   # shared by Big Red One's and Finest Hour's tabs
        self._bro_set_play(play)
        self.v_bro_status = tk.StringVar(value="")
        self.v_bro_play_reason = tk.StringVar(value="")
        self._bro_disc_why = "Checking your disc..."   # why Build can't start for the disc ("" = it can)
        self._bro_gen = 0
        self._bro_proc = None
        self.v_bro_source.trace_add("write", lambda *a: self._bro_check_disc())

    def _bro_set_play(self, play: "bro.PlayOptions") -> None:
        self.v_bro_level.set(dict(bro.LEVELS).get(play.level, bro.LEVELS[0][1]))
        self.v_bro_size.set(play.size or BRO_DEFAULT_SIZE)
        self.v_bro_fullscreen.set(play.fullscreen)
        self.v_bro_vsync.set(play.vsync)
        self.v_bro_mouse_look.set(play.mouse_look)
        self.v_bro_mouse_speed.set(str(play.mouse_speed))
        self.v_bro_mute.set(play.mute)
        self.v_bro_hd.set(play.hd_textures)
        self.v_bro_save_textures.set(play.save_textures)
        self.v_bro_language.set(dict(bro.LANGUAGES).get(play.language, bro.LANGUAGES[0][1]))

    def _bro_play_options(self) -> "bro.PlayOptions":
        level = next((key for key, label in bro.LEVELS if label == self.v_bro_level.get()), "")
        size = self.v_bro_size.get().strip()
        speed = pc_games.parse_int(self.v_bro_mouse_speed.get(), *bro.MOUSE_SPEED_RANGE)
        return bro.PlayOptions(level=level, size="" if size == BRO_DEFAULT_SIZE else size,
                               fullscreen=bool(self.v_bro_fullscreen.get()), vsync=bool(self.v_bro_vsync.get()),
                               mouse_look=bool(self.v_bro_mouse_look.get()),
                               mouse_speed=bro.DEFAULT_MOUSE_SPEED if speed is None else speed,
                               mute=bool(self.v_bro_mute.get()), hd_textures=bool(self.v_bro_hd.get()),
                               save_textures=bool(self.v_bro_save_textures.get()),
                               language=next((key for key, label in bro.LANGUAGES
                                              if label == self.v_bro_language.get()), ""))

    def _bro_settings(self) -> dict:
        return {"bro_source": self.v_bro_source.get(), "bro_hd_build": bool(self.v_bro_hd_build.get()),
                **self._bro_play_options().to_settings()}

    def _bro_apply_settings(self, s: dict) -> None:
        if isinstance(s.get("bro_source"), str):
            self.v_bro_source.set(s["bro_source"])
        if isinstance(s.get("bro_hd_build"), bool):
            self.v_bro_hd_build.set(s["bro_hd_build"])
        merged = {**self._bro_play_options().to_settings(), **{k: v for k, v in s.items() if k.startswith("bro_")}}
        self._bro_set_play(bro.PlayOptions.from_settings(merged))

    def _bro_out(self) -> Optional[Path]:
        out = self._out_path()
        return out / bro.OUTPUT_SUBDIR if out else None

    # ------------------------------------------------------------------ Big Red One: Set up
    def _page_bro_setup(self, t) -> None:
        t.columnconfigure(0, weight=1)
        widgets.page_header(t, "Set up", "Make Call of Duty 2: Big Red One from your own Xbox disc, then press "
                                         "Build. Your disc is only read, never changed.", columns=1)
        self.pages["bro_setup"]["on_show"] = self._bro_check_disc
        d = section(t, "Your disc", 1, columns=1)
        self._grid_cols(d)
        self._row(d, 0, "Big Red One (Xbox)", self.v_bro_source, [
            ("ISO...", lambda: self._pick_file(self.v_bro_source, "Big Red One disc image", DISC_TYPES),
             "Pick the disc image (.iso, full or trimmed)."),
            ("Folder...", lambda: self._pick_dir(self.v_bro_source, "Folder copied from the Big Red One disc"),
             "Pick a folder holding the disc's files (default.xbe and the rest).")],
            tooltip="Your original Xbox Call of Duty 2: Big Red One: its disc image, or a folder copied from it.")
        self.lbl_bro_status = hint(d, var=self.v_bro_status)
        self.lbl_bro_status.grid(row=1, column=1, columnspan=2, sticky="w", pady=(px(2), 0))

        o = section(t, "Where it goes", 3, columns=1)
        self._grid_cols(o)
        self._row(o, 0, "Output folder", self.v_out, [
            ("Browse...", lambda: self._pick_dir(self.v_out, "Output folder"), ""),
            ("Open", lambda: self._open(str(self._bro_out() or "")), "The game's folder (bro/ in the output folder).")],
            tooltip="The same output folder as the other tabs: Big Red One goes into its bro/ folder.")
        hint(o, "The game goes into bro/ there: the disc's files (about 4 GB), the port, your saves and a launcher "
                "(play.sh). The build itself takes about 1.5 GB in the work folder for the hour it runs.").grid(
            row=1, column=0, columnspan=3, sticky="w", pady=(px(4), 0))

        b = section(t, "The build", 5, columns=1)
        hint(b, "The same steps as Call of Duty 3: your disc is checked and its files copied; xboxrecomp (the "
                "recompiler, MIT) and Capstone are downloaded once, after you approve them; default.xbe is turned "
                "into C (about an hour, mostly on one core); then it is built with Vulkan graphics and SDL2 sound. "
                "A build that stops goes on where it stopped.").pack(anchor="w")
        opts = ttk.Frame(b)
        opts.pack(anchor="w", pady=(px(8), 0))
        # [pkg-1215] 2026-12-15 (owner: "each game we decomp will need exe, appimage, or bin options"): the same
        # Windows and Linux choices as the other tabs
        if not IS_WINDOWS:
            tip(ttk.Checkbutton(opts, text="Windows version too (bro.exe, made with llvm-mingw)", variable=self.v_windows),
                "The same setting as Call of Duty 3's.").pack(anchor="w")
            tip(ttk.Checkbutton(opts, text="Linux version as one AppImage (else a plain bin/ folder)",
                                variable=self.v_appimage), "One file in the game's folder holding every program of the game (the default), or a plain bin/ folder. The same setting on every tab (More options' \"plain bin/ folder\" on Call of Duty 3's).").pack(anchor="w")
        tip(ttk.Checkbutton(opts, text="Install what's missing (listed for approval first)", variable=self.v_install),
            "The same setting as Call of Duty 3's: the build's packages (CMake, a C compiler, SDL2, Vulkan, glslc, "
            "OpenSSL) through your package manager.").pack(anchor="w")
        tip(ttk.Checkbutton(opts, text="Delete the build files when done", variable=self.v_cleanup),
            "The same setting as Call of Duty 3's. The recompiled C is the game's code; it stays in the work "
            "folder only while it is needed.").pack(anchor="w")
        # [waw-decomp/speed1] 2026-11-23 (owner 21:00): the kept recompiler output (bro.LiftCache), emptied on purpose
        if not hasattr(self, "v_clear_lift_cache"):
            self.v_clear_lift_cache = tk.BooleanVar(value=False)   # shared by Big Red One's and Finest Hour's tabs
        tip(ttk.Checkbutton(opts, text="Clear the lift cache (recompile from scratch)",
                            variable=self.v_clear_lift_cache),
            "Each disc's recompiled C is kept, compressed, in the work folder's tools/lift-cache (cleanup or not), "
            "so the next build of the same disc skips the long recompile. Tick this to delete it first: the next "
            "build recompiles. It unticks itself when that build starts.").pack(anchor="w")
        tip(ttk.Checkbutton(opts, text="Make HD textures (waifu2x)", variable=self.v_bro_hd_build),
            "After the build, every texture on the disc (the levels' and the loose ones), with the few the game "
            "saved while played (Play's \"Save the textures the game uses\"), is upscaled with waifu2x, with the "
            "style, noise reduction and scale chosen for Call of Duty 3's upscaling, into bro/hd in the output "
            "folder. Play's \"HD textures\" uses them."
            ).pack(anchor="w")
        ok, why = bro.supported()
        if not ok:
            hint(b, why, style="Warn.TLabel").pack(anchor="w", pady=(px(8), 0))
        bf = ttk.Frame(b)
        bf.pack(anchor="w", pady=(px(10), px(18)))
        widgets.button_row(bf, [("Check disc", self._bro_check_disc, "Read the disc again."),
                                ("Show log", lambda: self.show_page("log"), "The build's output.")])

    def _bro_check_disc(self) -> None:
        """Checks the disc off the UI thread (it reads default.xbe, and a folder's file list)."""
        if not hasattr(self, "v_bro_source"):
            return
        self._bro_gen += 1
        gen, text = self._bro_gen, self.v_bro_source.get()
        if not text.strip():
            self._bro_disc_why = "Build needs your Big Red One disc: choose its .iso (or a folder) on Set up."
            self._bro_show_status("Choose your disc image (.iso) or a folder copied from the disc.", "Hint.TLabel")
            self._update_actions()
            return
        self._bro_disc_why = "Checking your disc..."
        self._bro_show_status("Checking...", "Hint.TLabel")

        def work():
            disc, line = self.my_games.check_packed(games.BRO, text) or bro.check_disc(text)

            def done():
                if gen != self._bro_gen:
                    return   # a newer check started meanwhile
                self._bro_disc_why = "" if disc else line
                self._bro_show_status(line, "Good.TLabel" if disc else "Warn.TLabel")
                self._update_actions()
            self.q.put(("call", done))
        threading.Thread(target=work, daemon=True).start()

    def _bro_show_status(self, text: str, style: str) -> None:
        self.v_bro_status.set(text)
        if hasattr(self, "lbl_bro_status"):
            self.lbl_bro_status.configure(style=style)

    def _bro_build_reason(self) -> str:
        """Why Big Red One's Build can't start ("" when it can)."""
        if self.worker and self.worker.is_alive():
            return "Busy: wait for the job running now, or cancel it."
        ok, why = bro.supported()
        if not ok:
            return why
        if self._bro_disc_why:
            return self._bro_disc_why
        if self._out_path() is None:
            return "Build needs an output folder: choose one on Set up."
        return ""

    def _take_clear_lift_cache(self) -> bool:
        """[waw-decomp/speed1] 2026-11-23: whether the build clears the lift cache first; the box unticks itself
        (a one-time request)."""
        var = getattr(self, "v_clear_lift_cache", None)
        if var is None or not var.get():
            return False
        var.set(False)
        return True

    def _bro_build(self) -> None:
        why = self._bro_build_reason()
        if why:
            self.v_status.set(why)
            return
        opts = bro.BuildOptions(source=self.v_bro_source.get(), output_dir=str(self._out_path()),
                                work_dir=self.v_work.get().strip() or str(common.default_work_dir()),
                                jobs=self._jobs(), install_deps=bool(self.v_install.get()),
                                cleanup=bool(self.v_cleanup.get()), tool_version=TOOL_VERSION,
                                clear_lift_cache=self._take_clear_lift_cache(),   # [waw-decomp/speed1] 2026-11-23
                                windows=bool(self.v_windows.get()),   # [pkg-1215] every game: both systems
                                appimage=bool(self.v_appimage.get()),   # [pkg-1215] AppImage or bin/
                                hd_build=bool(self.v_bro_hd_build.get()),   # [setup-layout] 2026-11-25
                                upscale_settings=upscale.Settings(self._upscale_model_key(),
                                                                  self._upscale_noise_level(), self._upscale_scale()))
        self._save_quietly()
        common.APPROVAL.reset()

        def work(runner: common.Runner) -> str:
            with self.my_games.readable_disc(opts.source) as opts.source:
                return bro.run_build(opts, runner, self.log, self.cancel,
                                     on_step=lambda i, n, title: self.q.put(("step", i, n, title)))
        self.show_page("log")
        self._start_task("Build Big Red One", work, [("Play", lambda: self.show_page("bro_play")),
                                                     ("Open game folder", lambda: self._open(str(self._bro_out())))])

    # ------------------------------------------------------------------ Big Red One: Play
    def _bro_play_shown(self) -> None:
        """The Play page shown: the language row is open only for a build from the European disc."""
        if hasattr(self, "cb_bro_language"):
            self.cb_bro_language.configure(
                state="readonly" if bro.disc_languages(self._bro_out()) else "disabled")
        self._update_actions()

    def _page_bro_play(self, t) -> None:
        t.columnconfigure(0, weight=1)
        widgets.page_header(t, "Play", "Start Big Red One, with the port's own settings.", columns=1)
        self.pages["bro_play"]["on_show"] = self._bro_play_shown
        g = section(t, "Call of Duty 2: Big Red One", 1, columns=1)
        self._grid_cols(g)
        top = ttk.Frame(g)
        top.grid(row=0, column=0, columnspan=3, sticky="ew")
        self.btn_bro_play_page = ttk.Button(top, text="Play Big Red One", style="Accent.TButton",
                                            command=self._play_bro)
        self.btn_bro_play_page.pack(side="left")
        self.lbl_bro_play_reason = ttk.Label(top, textvariable=self.v_bro_play_reason, style="Hint.TLabel",
                                             wraplength=px(440), justify="left")
        self.lbl_bro_play_reason.pack(side="left", padx=(px(14), 0))
        hint(g, "Keyboard: W A S D move, the mouse looks, the left and right mouse buttons are the triggers, Space "
                "is A, Ctrl B, R X, F Y, Q and E white and black, Enter Start, Esc Back. A gamepad works too.").grid(
            row=1, column=0, columnspan=3, sticky="w", pady=(px(6), 0))

        s = section(t, "Settings", 3, columns=1)
        self._grid_cols(s)
        rows = (("Start in", ttk.Combobox(s, textvariable=self.v_bro_level, state="readonly", width=18,
                                          values=[label for _, label in bro.LEVELS]),
                 "The menus, or straight into a level."),
                ("Window size", ttk.Combobox(s, textvariable=self.v_bro_size, state="readonly", width=18,
                                             values=[BRO_DEFAULT_SIZE] + [x for x in bro.WINDOW_SIZES if x]),
                 "The size the game draws at (Default: 1280 x 960 in a window)."),
                ("Mouse speed", ttk.Spinbox(s, from_=bro.MOUSE_SPEED_RANGE[0], to=bro.MOUSE_SPEED_RANGE[1],
                                            increment=100, textvariable=self.v_bro_mouse_speed, width=8),
                 f"How far the view turns for the mouse ({bro.DEFAULT_MOUSE_SPEED} is the port's own)."),
                # [setup-layout] 2026-11-25: the port's game.language, for the European disc only
                ("Language", ttk.Combobox(s, textvariable=self.v_bro_language, state="readonly", width=18,
                                          values=[label for _, label in bro.LANGUAGES]),
                 "The game's text and voices: French, Spanish or Italian. Only the European disc has more than "
                 "one language, so this is greyed out for the others."))
        self.cb_bro_language = rows[-1][1]
        for r, (label, field, help_text) in enumerate(rows):
            ttk.Label(s, text=label).grid(row=r, column=0, sticky="w", pady=px(3))
            field.grid(row=r, column=1, sticky="w", pady=px(3))
            tip(field, help_text)
        boxes = ttk.Frame(s)
        boxes.grid(row=len(rows), column=0, columnspan=3, sticky="w", pady=(px(6), 0))
        for text, var, help_text in (("Fullscreen", self.v_bro_fullscreen, "Fill the screen instead of a window."),
                                     ("VSync", self.v_bro_vsync, "Wait for the screen's refresh (no tearing)."),
                                     ("Mouse look", self.v_bro_mouse_look,
                                      "The mouse turns the view while the window has the focus."),
                                     ("Mute", self.v_bro_mute, "No sound.")):
            tip(ttk.Checkbutton(boxes, text=text, variable=var), help_text).pack(side="left", padx=(0, px(14)))
        # [setup-layout] 2026-11-25 HD textures (c3w/disc_hd.py), on a row of their own
        hd = ttk.Frame(s)
        hd.grid(row=len(rows) + 1, column=0, columnspan=3, sticky="w", pady=(px(6), 0))
        for text, var, help_text in (("HD textures", self.v_bro_hd,
                                      "The upscaled textures a build made with \"Make HD textures\" on (Set up)."),
                                     ("Save the textures the game uses", self.v_bro_save_textures,
                                      "Each texture the HD pack doesn't have yet is saved into bro/hd/dump the first "
                                      "time the game loads it; the next build with \"Make HD textures\" on adds "
                                      "them to the pack. The disc's own textures are read from the disc, so only "
                                      "the few the game makes as it starts come this way.")):
            tip(ttk.Checkbutton(hd, text=text, variable=var), help_text).pack(side="left", padx=(0, px(14)))
        hint(s, var=self.v_bro_hd_status).grid(row=len(rows) + 2, column=0, columnspan=3, sticky="w",
                                               pady=(px(4), 0))
        hint(s, "Saved for the next start. The game keeps its own options and saves in saves/.").grid(
            row=len(rows) + 3, column=0, columnspan=3, sticky="w", pady=(px(6), 0))

        f = section(t, "Folders", 5, columns=1)
        bf = ttk.Frame(f)
        bf.pack(anchor="w", pady=(0, px(18)))
        widgets.button_row(bf, [("Open game folder", lambda: self._open(str(self._bro_out() or "")),
                                 "bro/ in the output folder: the game, its saves and play.sh."),
                                ("Open saves", lambda: self._open(str((self._bro_out() or Path()) / "saves")), ""),
                                ("Open logs", lambda: self._open(str((self._bro_out() or Path()) / "logs")),
                                 "bro.log: what the game wrote at its last start; build.log: the last build.")])

    def _bro_play_reason(self) -> str:
        out = self._out_path()
        if out is None:
            return "Choose an output folder on Set up first."
        if self.worker and self.worker.is_alive():
            return "A job is running: wait for it to finish (or Cancel it)."
        cmd, why = bro.play_command(out)
        if cmd is None:
            return why
        if self._bro_proc is not None and self._bro_proc.poll() is None:
            return "Big Red One is running."
        return ""

    def _play_bro(self) -> None:
        why = self._bro_play_reason()
        if why:
            self._info("Not started", why, kind="warning")
            return
        opts = self._bro_play_options()
        problems = opts.problems()
        if problems:
            self._info("Not started", "\n".join(problems), kind="warning")
            return
        out = self._out_path()
        cmd, _ = bro.play_command(out)
        lay = bro.layout(out, out)
        self._save()
        lay.logs.mkdir(parents=True, exist_ok=True)
        log_path = lay.logs / "bro.log"
        if log_path.exists():
            log_path.replace(lay.logs / "bro.previous.log")
        self.log.info("Launching: " + " ".join(cmd) + f" (its output: {log_path})")
        started = time.monotonic()

        def ended(code: int) -> None:
            took = time.monotonic() - started
            self.q.put(("call", lambda: (self.log.info(f"Big Red One exited after {took / 60:.1f} min (exit code "
                                                       f"{code}); its output is in {log_path}."),
                                         self._update_actions())))
        try:
            with open(log_path, "wb") as f:
                kwargs = {} if IS_WINDOWS else {"start_new_session": True}
                self._bro_proc = common.start_and_collect(cmd, on_exit=ended, cwd=str(lay.out),
                                                          env=bro.play_env(opts, game_out=lay.out), stdout=f,
                                                          stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL,
                                                          **kwargs)
        except OSError as e:
            self._info("Could not start", f"Big Red One didn't start.\n{e}", kind="error")
            return
        self.v_status.set("Big Red One is starting...")
        self._update_actions()

    def _bro_update_actions(self, busy: bool) -> str:
        """Big Red One's Build and Play buttons and its Play page; returns the reason Build is off."""
        if not hasattr(self, "bro_actions"):
            return ""
        why = "" if busy else self._bro_build_reason()
        play_why = self._bro_play_reason()
        built = bro.installed(self._out_path()) is not None if self._out_path() else False
        self.bro_actions["build"].configure(state="disabled" if busy or why else "normal",
                                            style=self._action_style(accent=not built))
        self.bro_actions["play"].configure(state="disabled" if play_why else "normal",
                                           style=self._action_style(accent=built))
        if hasattr(self, "btn_bro_play_page"):
            self.btn_bro_play_page.configure(state="disabled" if play_why else "normal")
            self.v_bro_play_reason.set(play_why or "Ready: built from your disc.")
            self.lbl_bro_play_reason.configure(style="Warn.TLabel" if play_why else "Good.TLabel")
            self.v_bro_hd_status.set(disc_hd.status(self._bro_out(), "bro"))
        return why

    # ------------------------------------------------------------------ port status (on each About page)
    # [setup-layout] 2026-11-24 a section at the top of the tab's About page (gui_tabkit._page_game_about); it was a
    # page of its own on six tabs, between the game's pages and Tools. Its documents are in About's Documents.
    def _status_section(self, t, game_id: str, row: int) -> int:
        """The Port status section of a tab's About page, at `row`; returns the next free row (unchanged when the
        tab has no status rows)."""
        rows = games.PORT_STATUS.get(game_id, ())
        if not rows:
            return row
        s = section(t, "Port status", row, columns=1)
        s.columnconfigure(2, weight=1)
        for r, m in enumerate(rows):
            ttk.Label(s, text=games.STATE_LABELS[m.state], style=STATE_STYLES[m.state], width=8).grid(
                row=r, column=0, sticky="nw", pady=px(4))
            ttk.Label(s, text=m.what, style="Bold.TLabel").grid(row=r, column=1, sticky="nw", padx=(px(12), px(12)),
                                                                pady=px(4))
            hint(s, m.note).grid(row=r, column=2, sticky="nw", pady=px(4))
        return row + 2

    # ------------------------------------------------------------------ World at War: Content
    def _page_waw_content(self, t) -> None:
        t.columnconfigure(0, weight=1)
        widgets.page_header(t, "Content", "Rip World at War's files from your own copy. It is only read, "
                                          "never run or changed.", columns=1)
        self.pages["waw_content"]["on_show"] = self._validate_waw
        ww = section(t, "Your copy", 1, columns=1)
        self._grid_cols(ww)
        self.steam_widgets: list = []
        self._row(ww, 0, "Steam folder", self.v_steam, [
            ("Find", self._find_steam, "Look in your Steam libraries."),
            ("Browse...", lambda: self._pick_dir(self.v_steam, "World at War folder in your Steam library"), "")],
            widgets_out=self.steam_widgets, tooltip="When set, Steam is the only source used.")
        hint(ww, "On Steam? That's all you need. Otherwise, use a disc:").grid(
            row=1, column=0, columnspan=3, sticky="w", pady=(px(2), px(6)))
        rb1 = ttk.Radiobutton(ww, text="Xbox 360 disc image", value=waw.XBOX360, variable=self.v_alt)
        rb1.grid(row=2, column=0, sticky="w", pady=px(3))
        e1 = ttk.Entry(ww, textvariable=self.v_xbox, width=8)   # (stretches; narrow at least)
        e1.grid(row=2, column=1, sticky="ew", pady=px(3))
        bf1 = ttk.Frame(ww)
        bf1.grid(row=2, column=2, sticky="e", padx=(px(6), 0))
        b1 = ttk.Button(bf1, text="Browse...", command=lambda: self._pick_file(
            self.v_xbox, "World at War Xbox 360 disc image", DISC_TYPES))
        b1.pack(side="left", padx=(px(4), 0))
        rb2 = ttk.Radiobutton(ww, text="PC disc", value=waw.PC_DISC, variable=self.v_alt)
        rb2.grid(row=3, column=0, sticky="w", pady=px(3))
        e2 = ttk.Entry(ww, textvariable=self.v_pc, width=8)
        e2.grid(row=3, column=1, sticky="ew", pady=px(3))
        pf = ttk.Frame(ww)
        pf.grid(row=3, column=2, sticky="e", padx=(px(6), 0))
        b2 = ttk.Button(pf, text="Image...", command=lambda: self._pick_file(
            self.v_pc, "World at War PC disc image", DISC_TYPES))
        b2.pack(side="left", padx=(px(4), 0))
        b3 = ttk.Button(pf, text="Drive/folder...", command=lambda: self._pick_dir(
            self.v_pc, "The World at War PC disc (drive), or a folder installed from it"))
        b3.pack(side="left", padx=(px(4), 0))
        tip(b3, "The disc drive, or a folder installed from the PC disc.")
        self.lbl_waw_status = hint(ww, var=self.v_waw_status, style="Accent.TLabel")
        self.lbl_waw_status.grid(row=4, column=0, columnspan=3, sticky="w", pady=(px(8), 0))

        mp = section(t, "Map packs", 3, columns=1)
        self._grid_cols(mp)
        ttk.Label(mp, text="Downloads").grid(row=0, column=0, sticky="nw", pady=px(3))
        hint(mp, var=self.v_pack, style="TLabel").grid(row=0, column=1, columnspan=2, sticky="w", pady=px(3))
        mf = ttk.Frame(mp)
        mf.grid(row=1, column=1, columnspan=2, sticky="w", pady=(px(2), px(4)))
        b4 = ttk.Button(mf, text="Add...", command=self._add_packs)
        b4.pack(side="left")
        tip(b4, "Add the official PC patch downloads (1.4, 1.5, 1.6).")
        b5 = ttk.Button(mf, text="Clear", command=lambda: self._set_packs([]))
        b5.pack(side="left", padx=(px(4), 0))
        b6 = ttk.Button(mf, text="Download pages", command=self._open_pack_pages)
        b6.pack(side="left", padx=(px(4), 0))
        tip(b6, "Open the patches' download pages in your browser.")
        hint(mp, "Only for discs (Steam has them all). The patches are unpacked, never run.").grid(
            row=2, column=0, columnspan=3, sticky="w")
        self.alt_widgets = [rb1, e1, b1, rb2, e2, b2, b3, b4, b5, b6]
        for wdg in self.alt_widgets:
            tip(wdg, reason=lambda: "Not used: a Steam folder is set." if self.v_steam.get().strip() else "")

        # [setup-layout] 2026-11-24 "Also rip it when Call of Duty 3 is built" was here too: the same setting
        # (v_use_waw) as Call of Duty 3's Set up box "Also rip World at War", which stays (it changes what Call of
        # Duty 3's Build does). This section is the rip's result now.
        o = section(t, "Ripped files", 5, columns=1)
        hint(o, "Rip content (below) rips World at War now. To rip it with every Call of Duty 3 build, tick "
                "\"Also rip World at War\" on Call of Duty 3's Set up page.").pack(anchor="w")
        bf = ttk.Frame(o)
        bf.pack(anchor="w", pady=(px(10), px(18)))
        b = ttk.Button(bf, text="Open ripped files", command=self._open_waw_data)
        b.pack(side="left")
        tip(b, "data/waw in the output folder.")

    def _open_waw_data(self) -> None:
        out = self.v_out.get().strip()
        self._open(str(Path(out) / waw.OUTPUT_DATA) if out else "")

    def _waw_source(self) -> waw.Source:
        return waw.choose_source(self.v_steam.get(), self.v_xbox.get(), self.v_pc.get(), self.v_alt.get())[0]

    def _rip_blocker(self) -> str:
        """Why "Rip content" can't start ("" when it can)."""
        if self._waw_source().kind == waw.NONE:
            return "Rip needs your World at War: a Steam folder or a disc (Content page)."
        if not self.v_out.get().strip():
            return "Rip needs an output folder: choose one on Call of Duty 3's Set up page."
        return ""

    def _start_rip(self) -> None:
        """Rips only World at War (the pipeline's "waw" step, with the
        ripper it needs), whatever "Also rip it" says."""
        why = self._rip_blocker()
        if why:
            self.v_status.set(why)
            return
        packs = list(self.packs) if not self.v_steam.get().strip() else []
        self._start_build({"only_steps": ["waw"], "build_recomp": False, "waw_steam": self.v_steam.get().strip(),
                           "waw_xbox360": self.v_xbox.get().strip(), "waw_pc_disc": self.v_pc.get().strip(),
                           "waw_map_packs": packs},
                          what="Rip", blocker=lambda opts, what: self._rip_blocker(),
                          done=("Open ripped files", self._open_waw_data))

    # ------------------------------------------------------------------ Call of Duty 2 / United Offensive: settings
    def _init_pc_settings(self, s: dict) -> None:
        """Each PC game's choices, from settings.json (first start: the
        install found in Steam, the copy in the output folder)."""
        self.pc: Dict[str, Dict[str, tk.Variable]] = {}
        self.pc_ui: Dict[str, dict] = {}
        self.pc_servers: Dict[str, pc_games.ServerProcess] = {}
        self._pc_install_ok: Dict[str, str] = {}
        self._pc_gen: Dict[str, int] = {}
        self._pc_searching: set = set()   # first start: Steam is searched off the UI thread
        for gid, pg in pc_games.PC_GAMES.items():
            install = s.get(f"{gid}_install")
            if not isinstance(install, str):
                install = ""
                self._pc_searching.add(gid)
            port = s.get(f"{gid}_port")
            clients = s.get(f"{gid}_max_clients")
            self.pc[gid] = {
                "install": tk.StringVar(value=install),
                "copy_dir": tk.StringVar(value=s.get(f"{gid}_copy_dir") or
                                         pc_games.default_copy_dir(self.v_out.get())),
                "full_copy": tk.BooleanVar(value=bool(s.get(f"{gid}_full_copy", False))),
                "language": tk.StringVar(value=language_label(s.get(f"{gid}_language") or "")
                                         if (s.get(f"{gid}_language") or "") in pc_games.LANGUAGES else "Automatic"),
                "map": tk.StringVar(value=s.get(f"{gid}_map") or pg.default_map),
                "port": tk.StringVar(value=str(port if isinstance(port, int) else pc_games.DEFAULT_PORT)),
                "hostname": tk.StringVar(value=s.get(f"{gid}_hostname") or pc_games.DEFAULT_HOSTNAME),
                "max_clients": tk.StringVar(value=str(clients if isinstance(clients, int)
                                                      else pc_games.DEFAULT_MAX_CLIENTS)),
            }
            self._pc_install_ok[gid] = ""
            self._pc_gen[gid] = 0
            v = self.pc[gid]
            v["install"].trace_add("write", lambda *a, g=gid: self._pc_check_install(g))
            for name in ("copy_dir", "map", "port", "hostname", "max_clients"):
                v[name].trace_add("write", lambda *a, g=gid: self._pc_refresh(g))
            self.pc_servers[gid] = pc_games.ServerProcess(
                on_line=lambda line, g=gid: self.q.put(("call", lambda: self._pc_server_line(g, line))),
                on_exit=lambda code, g=gid: self.q.put(("call", lambda: self._pc_server_exited(g, code))))
        for gid in list(self._pc_searching):
            if f"{gid}_copy" not in games.game(gid).pages:   # [f2-menus] no New copy page: nothing to look for
                self._pc_searching.discard(gid)
                continue
            self._pc_find(gid, first_start=True)

    def _pc_settings(self) -> dict:
        out: dict = {}
        for gid, v in self.pc.items():
            if gid not in self._pc_searching or v["install"].get().strip():
                out[f"{gid}_install"] = v["install"].get()   # (still searching: looked for again next time)
            out[f"{gid}_copy_dir"] = v["copy_dir"].get()
            out[f"{gid}_full_copy"] = bool(v["full_copy"].get())
            out[f"{gid}_language"] = language_value(v["language"].get())
            out[f"{gid}_map"] = v["map"].get().strip()
            out[f"{gid}_hostname"] = v["hostname"].get()
            for key, rng in (("port", pc_games.PORT_RANGE), ("max_clients", pc_games.MAX_CLIENTS_RANGE)):
                value = pc_games.parse_int(v[key].get(), *rng)
                if value is not None:
                    out[f"{gid}_{key}"] = value
        return out

    def _pc_apply_settings(self, s: dict) -> None:
        for gid, v in self.pc.items():
            for key in ("install", "copy_dir", "map", "hostname"):
                if isinstance(s.get(f"{gid}_{key}"), str):
                    v[key].set(s[f"{gid}_{key}"])
            if isinstance(s.get(f"{gid}_full_copy"), bool):
                v["full_copy"].set(s[f"{gid}_full_copy"])
            if isinstance(s.get(f"{gid}_language"), str) and s[f"{gid}_language"] in pc_games.LANGUAGES:
                v["language"].set(language_label(s[f"{gid}_language"]))
            for key in ("port", "max_clients"):
                value = s.get(f"{gid}_{key}")
                if isinstance(value, int) and not isinstance(value, bool):
                    v[key].set(str(value))

    # ------------------------------------------------------------------ Call of Duty 2 / United Offensive: New copy
    def _page_pc_copy(self, t, gid: str) -> None:
        pg = pc_games.PC_GAMES[gid]
        v = self.pc[gid]
        ui = self.pc_ui.setdefault(gid, {})
        t.columnconfigure(0, weight=1)
        widgets.page_header(t, "New copy", f"A copy of {pg.name} with only its data. Program files never come "
                                           "along, so neither does any DRM.", columns=1)   # [f2-menus]
        self.pages[f"{gid}_copy"]["on_show"] = lambda: self._pc_check_install(gid)
        s = section(t, "Your game", 1, columns=1)
        self._grid_cols(s)
        self._row(s, 0, "Game folder", v["install"], [
            ("Find", lambda: self._pc_find(gid), "Look in your Steam libraries."),
            ("Browse...", lambda: self._pick_dir(v["install"], f"{pg.name} folder (Steam or CB copy)"), "")],
            tooltip="Your Steam or CB install. Empty: newcopy looks in Steam.")
        ui["install_status"] = hint(s, "")
        ui["install_status"].grid(row=1, column=1, columnspan=2, sticky="w")

        c = section(t, "The copy", 3, columns=1)
        self._grid_cols(c)
        self._row(c, 0, "Copy folder", v["copy_dir"], [
            ("Browse...", lambda: self._pick_dir(v["copy_dir"], "Where the new copy goes"), ""),
            ("Open", lambda: self._open(self._pc_copy_path(gid)), "")],
            tooltip=f"The copy goes into {gid}/ in this folder.")
        ttk.Label(c, text="Language").grid(row=1, column=0, sticky="w", pady=px(3))
        lang = ttk.Combobox(c, textvariable=v["language"], state="readonly", width=14,
                            values=[language_label(x) for x in pc_games.LANGUAGES])
        lang.grid(row=1, column=1, sticky="w", pady=px(3))
        tip(lang, "Only matters when your install has several.")
        full = ttk.Checkbutton(c, text="Full copy (no hard links)", variable=v["full_copy"])
        full.grid(row=2, column=0, columnspan=3, sticky="w", pady=(px(4), 0))
        tip(full, "Copies every file. Otherwise files on the same drive are hard-linked: instant, no extra space.")
        ui["copy_reason"] = hint(c, "", style="Warn.TLabel")
        ui["copy_reason"].grid(row=3, column=0, columnspan=3, sticky="w", pady=(px(4), 0))

        k = section(t, "Check", 5, columns=1)
        bf = ttk.Frame(k)
        bf.pack(anchor="w")
        widgets.button_row(bf, [("Check game", lambda: self._pc_run_newcopy(gid, "find"),
                                 "List what newcopy finds: version, language, missing files."),
                                ("Check copy", lambda: self._pc_run_newcopy(gid, "check"),
                                 "Read every file of the copy and compare it with its list.")])
        hint(k, "Results go to the Log page.").pack(anchor="w", pady=(px(6), px(18)))
        self._pc_check_install(gid)

    def _pc_copy_path(self, gid: str) -> str:
        """The copy itself: <copy folder>/<game>."""
        base = self.pc[gid]["copy_dir"].get().strip()
        return str(Path(base) / gid) if base else ""

    def _pc_find(self, gid: str, first_start: bool = False) -> None:
        """Looks for the game in the Steam libraries, off the UI thread (it
        lists folders, maybe on slow drives). At first start, quietly: a
        folder found fills the empty box."""
        pg = pc_games.PC_GAMES[gid]
        if not first_start:
            self.v_status.set(f"Looking for {pg.name} in your Steam libraries...")

        def work():
            found = pc_games.find_steam(pg)

            def done():
                var = self.pc[gid]["install"]
                if first_start:
                    self._pc_searching.discard(gid)
                    if found and not var.get().strip():
                        var.set(str(found[0]))
                elif found:
                    var.set(str(found[0]))
                    self.v_status.set(f"Found: {found[0]}" +
                                      (f" (and {len(found) - 1} more)" if len(found) > 1 else ""))
                else:
                    self.v_status.set("Ready.")
                    self._info("Not found", f"{pg.name} isn't in your Steam libraries.\n"
                                            "Use Browse to pick its folder (a CB copy works too).")
            self.q.put(("call", done))
        threading.Thread(target=work, daemon=True).start()

    def _pc_check_install(self, gid: str) -> None:
        """Checks the game folder off the UI thread (it lists folders)."""
        if gid not in self.pc:
            return
        self._pc_gen[gid] += 1
        gen = self._pc_gen[gid]
        text = self.pc[gid]["install"].get()
        pg = pc_games.PC_GAMES[gid]

        def work():
            if not text.strip():
                found = pc_games.find_steam(pg)
                msg = (f"Empty: newcopy uses Steam ({found[0]})." if found else
                       "Empty: newcopy looks in Steam, but it isn't there. Pick the folder.")
                result = ("", msg, "Hint.TLabel" if found else "Warn.TLabel")
            else:
                why = pc_games.check_install(text, pg)
                ok_msg = pc_games.recognize(Path(text.strip()), pg)[1] if not why else ""
                result = (why, ok_msg or why, "Warn.TLabel" if why else "Good.TLabel")

            def done():
                if gen != self._pc_gen.get(gid):
                    return   # a newer check started meanwhile
                self._pc_install_ok[gid] = result[0]
                lbl = self.pc_ui.get(gid, {}).get("install_status")
                if lbl is not None:
                    lbl.configure(text=result[1], style=result[2])
                self._pc_refresh(gid)
            self.q.put(("call", done))
        threading.Thread(target=work, daemon=True).start()

    def _pc_copy_reason(self, gid: str) -> str:
        """Why "Make a new copy" can't start ("" when it can)."""
        if self.worker and self.worker.is_alive():
            return "Busy: wait for the job running now, or cancel it."
        v = self.pc[gid]
        return (self._pc_install_ok.get(gid) or
                pc_games.check_copy_folder(v["copy_dir"].get(), v["install"].get()))

    def _pc_refresh(self, gid: str) -> None:
        """The page's reason lines and the main buttons."""
        ui = self.pc_ui.get(gid, {})
        v = self.pc[gid]
        if "copy_reason" in ui:
            show_text(ui["copy_reason"], pc_games.check_copy_folder(v["copy_dir"].get(), v["install"].get()))
        if "server_reason" in ui:
            show_text(ui["server_reason"], self._pc_server_reason(gid, inputs_only=True))
        self._update_actions()

    def _pc_tool_maker(self, tool: str):
        """A function for the worker thread that returns newcopy or iw-server,
        built first when needed. The form is read here, on the UI thread."""
        out = Path(self.v_out.get().strip() or common.default_output_dir())
        work = Path(self.v_work.get().strip() or common.default_work_dir())
        jobs, allow_install = self._jobs(), bool(self.v_install.get())
        tool_root = Path(__file__).resolve().parent.parent

        def make(runner: common.Runner) -> Path:
            common.claim_work_dir(work)
            return pc_games.ensure_tool(tool, tool_root, out, work, jobs, runner, self.log, self.cancel,
                                        allow_install)
        return make

    def _pc_make_copy(self, gid: str) -> None:
        why = self._pc_copy_reason(gid)
        if why:
            self.v_status.set(why)
            return
        pg = pc_games.PC_GAMES[gid]
        v = self.pc[gid]
        install, out = v["install"].get(), v["copy_dir"].get()
        full, lang = bool(v["full_copy"].get()), language_value(v["language"].get())
        tool = self._pc_tool_maker("newcopy")
        self._save_quietly()

        def work(runner: common.Runner) -> str:
            exe = tool(runner)
            Path(out.strip()).mkdir(parents=True, exist_ok=True)
            runner.run(pc_games.newcopy_make(exe, pg, out, install, full, lang),
                       line_filter=pc_games.copy_progress(self.log))
            return f"The new copy is in {Path(out.strip()) / gid}."
        self._start_task("New copy", work, [("Open copy", lambda: self._open(self._pc_copy_path(gid)))])

    def _pc_run_newcopy(self, gid: str, command: str) -> None:
        """Check game (newcopy find) or Check copy (newcopy check); the report
        goes to the log, and its gist to a message."""
        pg = pc_games.PC_GAMES[gid]
        v = self.pc[gid]
        install = v["install"].get()
        copy_dir = self._pc_copy_path(gid)
        if command == "check" and not Path(copy_dir or ".").joinpath("newcopy.toml").is_file():
            self._info("No copy yet", f"There is no new copy in {copy_dir or 'the copy folder'} yet.\n"
                                      "Make one first.", kind="warning")
            return
        if command == "find" and self._pc_install_ok.get(gid):
            self._info("Check the folder", self._pc_install_ok[gid], kind="warning")
            return
        tool = self._pc_tool_maker("newcopy")

        def work(runner: common.Runner) -> str:
            exe = tool(runner)
            lines: List[str] = []

            def keep(line: str) -> None:
                lines.append(line)
            if command == "find":
                runner.run(pc_games.newcopy_find(exe, install), line_filter=keep)
                # The chosen folder's entry (newcopy lists Steam's installs first).
                f = pc_games.pick_found(pc_games.parse_find("\n".join(lines)), gid, install)
                if f is None:
                    raise SetupError(f"newcopy found no {pg.name} install" +
                                     (" in the game folder." if install.strip() else ". Pick its folder."))
                return pc_games.find_summary(f)
            rc = runner.run(pc_games.newcopy_check(exe, copy_dir), check=False, line_filter=keep)
            if rc != 0:
                raise SetupError("The copy doesn't match its list; Make a new copy repairs it. See the Log page.")
            return "Every file of the copy matches."
        self._start_task("Check" if command == "check" else "Check game", work,
                         [("Show log", lambda: self.show_page("log"))])

    # ------------------------------------------------------------------ Call of Duty 2 / United Offensive: LAN server
    def _page_pc_server(self, t, gid: str) -> None:
        pg = pc_games.PC_GAMES[gid]
        v = self.pc[gid]
        ui = self.pc_ui.setdefault(gid, {})
        t.columnconfigure(0, weight=1)
        widgets.page_header(t, "LAN server", f"Host a game your {pg.name} can join. A server of our own: your "
                                             "game's program is only read, never run.", columns=1)   # [f2-menus]
        # The form two fields a row (map and port, name and players), so the
        # server's output is in view without scrolling.
        s = section(t, "Server", 1, columns=1)
        self._grid_cols(s)
        s.columnconfigure(1, weight=0)
        s.columnconfigure(4, weight=1)
        fields = (("Map", ttk.Combobox(s, textvariable=v["map"], values=list(pg.maps), width=20),
                   "Pick one, or type the name of another map you have."),
                  ("Port", ttk.Spinbox(s, from_=pc_games.PORT_RANGE[0], to=pc_games.PORT_RANGE[1],
                                       textvariable=v["port"], width=7),
                   f"UDP. The games use {pc_games.DEFAULT_PORT}."),
                  ("Server name", ttk.Entry(s, textvariable=v["hostname"], width=22), "What the LAN list shows."),
                  ("Players", ttk.Spinbox(s, from_=pc_games.MAX_CLIENTS_RANGE[0], to=pc_games.MAX_CLIENTS_RANGE[1],
                                          textvariable=v["max_clients"], width=7), "Most players at once."))
        for i, (label, field, help_text) in enumerate(fields):
            r, c = divmod(i, 2)
            ttk.Label(s, text=label).grid(row=r, column=c * 2, sticky="w", pady=px(3),
                                          padx=(px(24) if c else 0, px(10)))
            field.grid(row=r, column=c * 2 + 1, sticky="w", pady=px(3))
            tip(field, help_text)
        ui["server_reason"] = hint(s, "", style="Warn.TLabel")
        ui["server_reason"].grid(row=2, column=0, columnspan=5, sticky="w", pady=(px(4), 0))
        line = ttk.Frame(s)
        line.grid(row=3, column=0, columnspan=5, sticky="w", pady=(px(8), 0))
        ui["server_state"] = ttk.Label(line, text="Stopped.", style="Hint.TLabel")
        ui["server_state"].pack(side="left", padx=(0, px(18)))
        ui["join"] = ttk.Label(line, text="", style="Bold.TLabel")
        ui["join"].pack(side="left")
        b = ttk.Button(line, text="Copy", command=lambda: self._copy_text(self._pc_join_command(gid)))
        b.pack(side="left", padx=(px(10), 0))
        tip(b, "Copy the console command.")
        hint(s, "To join: Multiplayer > LAN in the game, or that line in its console (~). Players spectate "
                "for now.").grid(row=4, column=0, columnspan=5, sticky="w", pady=(px(4), 0))

        o = section(t, "Server output", 3, columns=1)
        o.columnconfigure(0, weight=1)
        box = tk.Text(o, height=10, width=40, wrap="word", font="C3WMono", borderwidth=0, highlightthickness=1,
                      padx=px(8), pady=px(6), state="disabled")
        box.grid(row=0, column=0, sticky="ew", pady=(0, px(18)))
        theme.recolor(box)
        ui["output"] = box
        self._pc_update_join(gid)
        for name in ("port",):
            v[name].trace_add("write", lambda *a, g=gid: self._pc_update_join(g))

    def _pc_join_command(self, gid: str) -> str:
        port = pc_games.parse_int(self.pc[gid]["port"].get(), *pc_games.PORT_RANGE) or pc_games.DEFAULT_PORT
        return f"connect {pc_games.local_address() or '127.0.0.1'}:{port}"

    def _pc_update_join(self, gid: str) -> None:
        lbl = self.pc_ui.get(gid, {}).get("join")
        if lbl is not None:
            lbl.configure(text=self._pc_join_command(gid))

    def _pc_server_settings(self, gid: str) -> pc_games.ServerSettings:
        v = self.pc[gid]
        return pc_games.ServerSettings(map=v["map"].get(), port=v["port"].get(), hostname=v["hostname"].get(),
                                       max_clients=v["max_clients"].get())

    def _pc_server_running(self, gid: str) -> bool:
        server = getattr(self, "pc_servers", {}).get(gid)
        return bool(server and server.running)

    def _pc_server_reason(self, gid: str, inputs_only: bool = False) -> str:
        """Why the server can't start ("" when it can, or while it runs)."""
        if not inputs_only and self._pc_server_running(gid):
            return ""
        problems = self._pc_server_settings(gid).problems()
        if problems:
            return problems[0]
        port = pc_games.parse_int(self.pc[gid]["port"].get(), *pc_games.PORT_RANGE)
        for other in self.pc:
            if other != gid and self._pc_server_running(other) and \
                    pc_games.parse_int(self.pc[other]["port"].get(), *pc_games.PORT_RANGE) == port:
                return f"Port {port} is in use by the {pc_games.PC_GAMES[other].name} server."
        if not inputs_only and self.worker and self.worker.is_alive():
            return "Busy: wait for the job running now, or cancel it."
        return ""

    def _pc_server_toggle(self, gid: str) -> None:
        if self._pc_server_running(gid):
            self._pc_stop_server(gid)
        else:
            self._pc_start_server(gid)

    def _pc_start_server(self, gid: str) -> None:
        why = self._pc_server_reason(gid)
        if why:
            self.v_status.set(why)
            return
        pg = pc_games.PC_GAMES[gid]
        settings = self._pc_server_settings(gid)
        install = self.pc[gid]["install"].get()
        tool = self._pc_tool_maker("iw-server")
        self._save_quietly()

        def work(runner: common.Runner) -> str:
            exe = tool(runner)
            # The game's program, for its tables (only read, never run).
            game_exe = pc_games.game_executable(install, pg)
            cmd = pc_games.server_command(exe, pg, settings, game_exe)
            env = pc_games.server_env(None, install, game_exe)
            self.q.put(("call", lambda: self._pc_launch_server(gid, cmd, env, exe.parent)))
            return ""
        self._start_task("Starting the LAN server", work, None)

    def _pc_launch_server(self, gid: str, cmd: List[str], env: dict, cwd: Path) -> None:
        self._pc_output(gid, None)
        self.log.info("Starting: " + " ".join(f'"{c}"' if " " in c else c for c in cmd))
        try:
            self.pc_servers[gid].start(cmd, env=env, cwd=cwd)
        except SetupError as e:
            self._info("Server not started", str(e), kind="error")
            return
        port = cmd[cmd.index("--port") + 1]
        self._pc_set_state(gid, f"Running on UDP port {port}.", "Good.TLabel")
        self.v_status.set(f"{pc_games.PC_GAMES[gid].name} LAN server started.")
        self._update_actions()

    def _pc_stop_server(self, gid: str) -> None:
        server = self.pc_servers[gid]
        self._pc_set_state(gid, "Stopping...", "Hint.TLabel")
        threading.Thread(target=server.stop, daemon=True).start()

    def _pc_server_line(self, gid: str, line: str) -> None:
        self.log.output(f"[{games.game(gid).short} server] {line}")
        self._pc_output(gid, line)

    def _pc_server_exited(self, gid: str, code: int) -> None:
        stopped = self.pc_servers[gid].stopping
        name = pc_games.PC_GAMES[gid].name
        if stopped:
            self._pc_set_state(gid, "Stopped.", "Hint.TLabel")
            self.v_status.set(f"{name} LAN server stopped.")
        else:
            self._pc_set_state(gid, f"Stopped by itself (exit code {code}): see the output.", "Warn.TLabel")
            self.v_status.set(f"The {name} LAN server stopped (exit code {code}).")
            self.log.warn(f"The {name} LAN server stopped (exit code {code}).")
        self._update_actions()

    def _pc_set_state(self, gid: str, text: str, style: str) -> None:
        lbl = self.pc_ui.get(gid, {}).get("server_state")
        if lbl is not None:
            lbl.configure(text=text, style=style)

    def _pc_output(self, gid: str, line: Optional[str]) -> None:
        """Adds a line to the page's server output (None empties it)."""
        box = self.pc_ui.get(gid, {}).get("output")
        if box is None:
            return
        box.configure(state="normal")
        if line is None:
            box.delete("1.0", "end")
        else:
            box.insert("end", line + "\n")
            if int(box.index("end-1c").split(".")[0]) > 500:
                box.delete("1.0", "100.0")
            box.see("end")
        box.configure(state="disabled")

    def _pc_stop_all_servers(self) -> None:
        """When the tool quits: every LAN server it started ends with it."""
        for server in self.pc_servers.values():
            server.stop(wait=False)

    def _pc_servers_running(self) -> List[str]:
        return [pc_games.PC_GAMES[g].name for g in self.pc if self._pc_server_running(g)]

    def _theme_games(self, c: Dict[str, str]) -> None:
        """What styles can't reach on these pages: the output boxes."""
        for ui in getattr(self, "pc_ui", {}).values():
            if "output" in ui:
                theme.recolor(ui["output"], c)
        self._color_tabs(c)
