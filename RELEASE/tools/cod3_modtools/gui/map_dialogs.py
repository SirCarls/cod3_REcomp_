"""Modal dialogs for Blank Maps, Base-Map Variants (mp_merv / ederdam), Save As & Controls Help."""
from __future__ import annotations

import re
import tkinter as tk
from pathlib import Path
from tkinter import filedialog, messagebox, ttk
from typing import Dict, Optional, Tuple

from .. import SUPPORTED_MP_GAMETYPES
from ..compilers.linker import LinkReport
from ..compilers.map_format import RadiantMap
from ..maps.catalog import BaseMapSource, StockMapCatalog
from ..maps.variant_builder import MapVariantService
from ..paths import ModWorkspacePaths
from ..project import ModProject
from .theme import ACCENT, BG_DARK, BG_HEADER, BG_PANEL, FG_TEXT, attach_tooltip


_MAP_ID_RE = re.compile(r"^[a-zA-Z][a-zA-Z0-9_]{1,31}$")


def validate_map_id(raw_id: str, base_map_id: str = "") -> Tuple[bool, str]:
    """Validate a playable CoD3 map ID and guarantee it cannot overwrite a base map."""
    clean = raw_id.strip()
    if not clean:
        return False, "Enter a map ID (letters, numbers, underscores, e.g. mp_merv_forged)."
    if not _MAP_ID_RE.match(clean):
        return False, "Use 2-32 characters starting with a letter (only A-Z, 0-9, _)."
    if base_map_id and clean.lower() == base_map_id.strip().lower():
        return False, f"Must use a separate ID from base map '{base_map_id}' so stock files stay untouched."
    return True, f"Ready: '{clean}' will save & play as a separate map."


class NewForgeMapDialog(tk.Toplevel):
    """User-friendly wizard to start a Blank Forge Map or fork an existing CoD3 map (mp_merv / ederdam)."""

    def __init__(
        self,
        master: tk.Misc,
        workspace: ModWorkspacePaths,
        game_dir: Optional[Path] = None,
    ) -> None:
        super().__init__(master)
        self.title("New Playable Forge / Radiant Map")
        self.configure(background=BG_PANEL)
        self.resizable(False, False)
        self.workspace = workspace
        self.created: Optional[ModProject] = None
        self.open_in_forge_immediately: bool = False
        self._choices_by_id: Dict[str, BaseMapSource] = {}

        self.var_source_mode = tk.StringVar(value="variant")
        self.var_base_map = tk.StringVar(value="mp_merv")
        self.var_game_dir = tk.StringVar(value=str(game_dir) if game_dir else "")
        self.var_new_id = tk.StringVar(value="mp_merv_forged")
        self.var_display = tk.StringVar(value="Merville Battery (Forged)")
        self.var_mode = tk.StringVar(value="mp")
        self.var_author = tk.StringVar(value="Modder")
        self.var_starter_cover = tk.BooleanVar(value=True)
        self.var_open_now = tk.BooleanVar(value=True)
        self.var_id_status = tk.StringVar(value="")
        self.gt_vars = {gt: tk.BooleanVar(value=True) for gt in SUPPORTED_MP_GAMETYPES}

        hdr = ttk.Frame(self, style="Header.TFrame", padding=(14, 10))
        hdr.pack(fill="x")
        ttk.Label(hdr, text="Create a New Playable CoD3 Map", style="Header.TLabel").pack(anchor="w")
        ttk.Label(
            hdr,
            text="Start fresh on a blank Halo 3-style Forge canvas, or build on top of mp_merv / ederdam safely.",
            style="Muted.TLabel",
        ).pack(anchor="w", pady=(2, 0))

        frm = ttk.Frame(self, padding=14)
        frm.pack(fill="both", expand=True)

        mode_box = ttk.LabelFrame(frm, text="1. Starting Template", padding=8)
        mode_box.grid(row=0, column=0, columnspan=2, sticky="ew", pady=(0, 8))
        r_blank = ttk.Radiobutton(
            mode_box,
            text="Blank Canvas (build from zero — open Forge world)",
            variable=self.var_source_mode,
            value="blank",
            command=self._toggle_base,
        )
        r_var = ttk.Radiobutton(
            mode_box,
            text="Start From Existing CoD3 Map (e.g. mp_merv, ederdam — stock stays untouched)",
            variable=self.var_source_mode,
            value="variant",
            command=self._toggle_base,
        )
        r_blank.pack(anchor="w", pady=2)
        r_var.pack(anchor="w", pady=2)

        self.chk_starter = ttk.Checkbutton(
            mode_box,
            text="Include starter bunkers, center 4x4 platform & M1 Garand (Blank mode)",
            variable=self.var_starter_cover,
        )
        self.chk_starter.pack(anchor="w", padx=(20, 0), pady=(2, 0))

        ttk.Label(frm, text="Game Folder (optional, reads your .cod maps):").grid(row=1, column=0, sticky="w", pady=4)
        gd_row = ttk.Frame(frm)
        gd_row.grid(row=1, column=1, sticky="ew", pady=4)
        gd_entry = ttk.Entry(gd_row, textvariable=self.var_game_dir, width=28)
        gd_entry.pack(side="left", fill="x", expand=True)
        btn_gd = ttk.Button(gd_row, text="Browse...", command=self._browse_game)
        btn_gd.pack(side="left", padx=(4, 0))
        attach_tooltip(gd_entry, "Optional CoD3 folder containing mp/, sp/, assets/, or userdata/. Read strictly read-only.")

        ttk.Label(frm, text="Base Map (mp_merv / ederdam / SP / MP):").grid(row=2, column=0, sticky="w", pady=4)
        self.cb_base = ttk.Combobox(
            frm,
            textvariable=self.var_base_map,
            values=("mp_merv", "ederdam", "mp_fuel", "rouen", "blkbrn", "chambois"),
            width=34,
        )
        self.cb_base.grid(row=2, column=1, sticky="ew", pady=4)
        self.cb_base.bind("<<ComboboxSelected>>", lambda _e: self._on_base_changed())

        ttk.Label(frm, text="New Separate Map ID:").grid(row=3, column=0, sticky="w", pady=4)
        self.ent_new_id = ttk.Entry(frm, textvariable=self.var_new_id, width=37)
        self.ent_new_id.grid(row=3, column=1, sticky="ew", pady=4)

        self.lbl_id_status = tk.Label(
            frm, textvariable=self.var_id_status, bg=BG_PANEL, fg="#52B788", anchor="w", font=("TkDefaultFont", 8)
        )
        self.lbl_id_status.grid(row=4, column=1, sticky="ew", pady=(0, 4))

        ttk.Label(frm, text="Display Name In-Game:").grid(row=5, column=0, sticky="w", pady=4)
        ttk.Entry(frm, textvariable=self.var_display, width=37).grid(row=5, column=1, sticky="ew", pady=4)

        ttk.Label(frm, text="Game Mode:").grid(row=6, column=0, sticky="w", pady=4)
        cb_mode = ttk.Combobox(frm, textvariable=self.var_mode, values=("mp", "sp"), state="readonly", width=34)
        cb_mode.grid(row=6, column=1, sticky="ew", pady=4)

        gt_box = ttk.LabelFrame(frm, text="Supported Multiplayer Modes", padding=6)
        gt_box.grid(row=7, column=0, columnspan=2, sticky="ew", pady=6)
        presets = ttk.Frame(gt_box)
        presets.pack(fill="x", pady=(0, 4))
        ttk.Label(presets, text="Quick Presets:", style="Muted.TLabel").pack(side="left", padx=(0, 6))
        for p_lbl, p_gts in (
            ("All Modes", SUPPORTED_MP_GAMETYPES),
            ("Slayer / TDM", ("dm", "tdm")),
            ("CTF + War", ("ctf", "war")),
        ):
            ttk.Button(presets, text=p_lbl, command=lambda g=p_gts: self._apply_gt_preset(g)).pack(side="left", padx=2)

        chk_row = ttk.Frame(gt_box)
        chk_row.pack(fill="x")
        for gt in SUPPORTED_MP_GAMETYPES:
            ttk.Checkbutton(chk_row, text=gt.upper(), variable=self.gt_vars[gt]).pack(side="left", padx=6)

        ttk.Checkbutton(
            frm,
            text="Open immediately in Halo 3 Forge / Radiant Editor",
            variable=self.var_open_now,
        ).grid(row=8, column=0, columnspan=2, sticky="w", pady=(4, 2))

        btns = ttk.Frame(frm)
        btns.grid(row=9, column=0, columnspan=2, sticky="e", pady=(10, 0))
        ttk.Button(btns, text="Cancel", command=self.destroy).pack(side="right", padx=(6, 0))
        self.btn_create = ttk.Button(btns, text="Create Playable Map", style="Accent.TButton", command=self._on_create)
        self.btn_create.pack(side="right")

        self.var_new_id.trace_add("write", lambda *_: self._validate_live())
        self.var_base_map.trace_add("write", lambda *_: self._validate_live())
        self._refresh_discovered()
        self._toggle_base()
        self._validate_live()
        self.transient(master)
        self.grab_set()

    def _apply_gt_preset(self, gts: tuple) -> None:
        sel = set(gts)
        for gt, v in self.gt_vars.items():
            v.set(gt in sel)

    def _toggle_base(self) -> None:
        is_blank = self.var_source_mode.get() == "blank"
        self.cb_base.configure(state="disabled" if is_blank else "normal")
        self.chk_starter.configure(state="normal" if is_blank else "disabled")
        if is_blank and self.var_new_id.get() == "mp_merv_forged":
            self.var_new_id.set("mp_blank_forge")
            self.var_display.set("Blank Forge Arena")
        elif not is_blank and self.var_new_id.get() == "mp_blank_forge":
            self._on_base_changed()
        self._validate_live()

    def _browse_game(self) -> None:
        chosen = filedialog.askdirectory(title="Select Built CoD3 Game Folder", parent=self)
        if chosen:
            self.var_game_dir.set(chosen)
            self._refresh_discovered()

    def _refresh_discovered(self) -> None:
        gd = Path(self.var_game_dir.get()).resolve() if self.var_game_dir.get().strip() else None
        items = StockMapCatalog.combined_base_choices(gd)
        self._choices_by_id = {it.map_id.lower(): it for it in items}
        if items:
            self.cb_base.configure(values=[it.map_id for it in items])

    def _on_base_changed(self) -> None:
        bid = self.var_base_map.get().strip()
        if not bid:
            return
        self.var_new_id.set(f"{bid}_forged")
        src = self._choices_by_id.get(bid.lower())
        if src is not None:
            clean_title = src.display_name.split(" (")[0].split(" [")[0]
            self.var_display.set(f"{clean_title} (Forged)")
            self.var_mode.set(src.mode)
        else:
            self.var_display.set(f"{bid} (Forged)")
        self._validate_live()

    def _validate_live(self) -> None:
        base = "" if self.var_source_mode.get() == "blank" else self.var_base_map.get().strip()
        ok, msg = validate_map_id(self.var_new_id.get(), base_map_id=base)
        self.var_id_status.set(("✓ " if ok else "✗ ") + msg)
        self.lbl_id_status.configure(fg="#52B788" if ok else "#EF476F")
        self.btn_create.configure(state="normal" if ok else "disabled")

    def _on_create(self) -> None:
        gts = [gt for gt, v in self.gt_vars.items() if v.get()]
        gd = Path(self.var_game_dir.get()).resolve() if self.var_game_dir.get().strip() else None
        try:
            if self.var_source_mode.get() == "blank":
                self.created = MapVariantService.create_blank_project(
                    self.workspace,
                    map_id=self.var_new_id.get().strip(),
                    display_name=self.var_display.get().strip(),
                    mode=self.var_mode.get(),
                    gametypes=gts,
                    author=self.var_author.get().strip(),
                    starter_cover=bool(self.var_starter_cover.get()),
                )
            else:
                self.created = MapVariantService.create_variant_project(
                    self.workspace,
                    new_map_id=self.var_new_id.get().strip(),
                    display_name=self.var_display.get().strip(),
                    base_map_id=self.var_base_map.get().strip(),
                    mode=self.var_mode.get(),
                    game_dir=gd,
                    gametypes=gts,
                    author=self.var_author.get().strip(),
                )
            self.open_in_forge_immediately = bool(self.var_open_now.get())
            self.destroy()
        except Exception as exc:
            messagebox.showerror("Create Map Error", str(exc), parent=self)


class SaveAsMapDialog(tk.Toplevel):
    """Save the open Radiant/Forge map as an independent playable map package."""

    def __init__(
        self,
        master: tk.Misc,
        workspace: ModWorkspacePaths,
        source_project: ModProject,
        rmap: RadiantMap,
    ) -> None:
        super().__init__(master)
        self.title("Save As Separate Playable Map")
        self.configure(background=BG_PANEL)
        self.resizable(False, False)
        self.workspace = workspace
        self.source_project = source_project
        self.rmap = rmap
        self.result_project: Optional[ModProject] = None
        self.result_report: Optional[LinkReport] = None

        self.var_new_id = tk.StringVar(value=f"{rmap.name}_v2")
        self.var_display = tk.StringVar(value=f"{rmap.display_name} (Custom)")
        self.var_build = tk.BooleanVar(value=True)
        self.var_game_dir = tk.StringVar(value="")
        self.var_id_status = tk.StringVar(value="")

        hdr = ttk.Frame(self, style="Header.TFrame", padding=(14, 8))
        hdr.pack(fill="x")
        ttk.Label(hdr, text="Save As Separate Playable Map", style="Header.TLabel").pack(anchor="w")
        ttk.Label(
            hdr,
            text="Writes a new independent map add-on; source templates and stock maps are never overwritten.",
            style="Muted.TLabel",
        ).pack(anchor="w")

        frm = ttk.Frame(self, padding=14)
        frm.pack(fill="both", expand=True)

        ttk.Label(frm, text="Base Map Reference:").grid(row=0, column=0, sticky="w", pady=4)
        ttk.Label(frm, text=rmap.base_map or "(Standalone / Blank Map)").grid(row=0, column=1, sticky="w", pady=4)

        ttk.Label(frm, text="New Separate Map ID:").grid(row=1, column=0, sticky="w", pady=4)
        ttk.Entry(frm, textvariable=self.var_new_id, width=34).grid(row=1, column=1, sticky="ew", pady=4)

        self.lbl_status = tk.Label(
            frm, textvariable=self.var_id_status, bg=BG_PANEL, fg="#52B788", anchor="w", font=("TkDefaultFont", 8)
        )
        self.lbl_status.grid(row=2, column=1, sticky="ew", pady=(0, 4))

        ttk.Label(frm, text="In-Game Display Name:").grid(row=3, column=0, sticky="w", pady=4)
        ttk.Entry(frm, textvariable=self.var_display, width=34).grid(row=3, column=1, sticky="ew", pady=4)

        ttk.Checkbutton(
            frm, text="Build Playable Package (.cod / .ents / forge_layout.json / dlmaps.txt)", variable=self.var_build
        ).grid(row=4, column=0, columnspan=2, sticky="w", pady=6)

        ttk.Label(frm, text="Optional Deploy Game Folder:").grid(row=5, column=0, sticky="w", pady=4)
        gd_row = ttk.Frame(frm)
        gd_row.grid(row=5, column=1, sticky="ew", pady=4)
        ttk.Entry(gd_row, textvariable=self.var_game_dir, width=25).pack(side="left", fill="x", expand=True)
        ttk.Button(gd_row, text="Browse...", command=self._browse_gd).pack(side="left", padx=(4, 0))

        btns = ttk.Frame(frm)
        btns.grid(row=6, column=0, columnspan=2, sticky="e", pady=(10, 0))
        ttk.Button(btns, text="Cancel", command=self.destroy).pack(side="right", padx=(6, 0))
        self.btn_save = ttk.Button(btns, text="Save As Separate Map", style="Accent.TButton", command=self._on_save)
        self.btn_save.pack(side="right")

        self.var_new_id.trace_add("write", lambda *_: self._validate_live())
        self._validate_live()
        self.transient(master)
        self.grab_set()

    def _validate_live(self) -> None:
        ok, msg = validate_map_id(self.var_new_id.get(), base_map_id=self.rmap.base_map)
        self.var_id_status.set(("✓ " if ok else "✗ ") + msg)
        self.lbl_status.configure(fg="#52B788" if ok else "#EF476F")
        self.btn_save.configure(state="normal" if ok else "disabled")

    def _browse_gd(self) -> None:
        chosen = filedialog.askdirectory(title="Select Built CoD3 Game Folder", parent=self)
        if chosen:
            self.var_game_dir.set(chosen)

    def _on_save(self) -> None:
        gd = Path(self.var_game_dir.get()).resolve() if self.var_game_dir.get().strip() else None
        try:
            self.result_project, self.result_report = MapVariantService.save_as_separate_map(
                self.workspace,
                self.source_project,
                self.rmap,
                new_map_id=self.var_new_id.get().strip(),
                new_display_name=self.var_display.get().strip(),
                build_playable=bool(self.var_build.get()),
                install_game_dir=gd,
            )
            self.destroy()
        except Exception as exc:
            messagebox.showerror("Save As Error", str(exc), parent=self)


class HelpControlsDialog(tk.Toplevel):
    """Beginner-friendly Quick Start & Controls Reference card ([F1])."""

    GUIDE_TEXT = (
        "QUICK WORKFLOW — MAKE A PLAYABLE MAP\n"
        "  1. Create a Blank Forge Map OR fork an existing map (mp_merv, ederdam).\n"
        "  2. Switch between Radiant Quad View and Halo 3 Forge Monitor with [Tab].\n"
        "  3. Spawn Forge items ([Space] or double-click) or add CSG Brushes (+ Box / + Ramp / Hollow / Carve).\n"
        "  4. Click 'Audit' to verify spawns & budgets, then click 'Save As Separate Map...' or 'Deploy...'!\n\n"
        "CAMERA & MONITOR NAVIGATION\n"
        "  • W / A / S / D     Fly Forward / Left / Back / Right\n"
        "  • Q / E             Descend / Climb in 3D Monitor mode\n"
        "  • Right-Drag / Arrows Look / Rotate Monitor Camera smoothly\n"
        "  • Left-Click (3D)   Select Forge item, Entity, or Radiant Brush (shows XYZ gizmo & facing arrow)\n"
        "  • Middle/Right-Drag (2D)  Pan Ortho View | Wheel: Zoom 2D Ortho View\n\n"
        "HALO 3 FORGE TOOLS\n"
        "  • [Space]           Spawn currently selected Forge item at Monitor cursor\n"
        "  • [F]               Grab object under crosshair / Drop held object cleanly\n"
        "  • Wheel or [ / ]    Push or pull held object closer/farther along tractor beam\n"
        "  • [V]               Drop selected/held object directly to floor below\n"
        "  • [U]               Reset Pitch & Roll upright cleanly\n"
        "  • [R]               Rotate Yaw by Angle Snap (45°/90°/15°/Free)\n"
        "  • [C]               Clone selected/held object\n"
        "  • [M]               Cycle Physics (Normal Gravity / Fixed Frozen / Phased No-Clip)\n"
        "  • [P]               Toggle Precision 0.2x fine-tuning speed\n"
        "  • [G]               Toggle Magnet edge snapping\n"
        "  • [Delete]          Remove selected Forge item, Brush, or Entity\n"
        "  • [Ctrl+S]          Quick save silently to status bar"
    )

    def __init__(self, master: tk.Misc) -> None:
        super().__init__(master)
        self.title("CoD3 Radiant & Halo 3 Forge — Quick Guide")
        self.configure(background=BG_PANEL)
        self.resizable(False, False)

        hdr = ttk.Frame(self, style="Header.TFrame", padding=(14, 10))
        hdr.pack(fill="x")
        ttk.Label(hdr, text="CoD3 Radiant + Halo 3 Forge Controls", style="Header.TLabel").pack(anchor="w")

        body = ttk.Frame(self, padding=14)
        body.pack(fill="both", expand=True)
        txt = tk.Text(
            body, width=78, height=24, bg=BG_DARK, fg=FG_TEXT, relief="flat", padx=10, pady=8, wrap="word"
        )
        txt.insert("1.0", self.GUIDE_TEXT)
        txt.configure(state="disabled")
        txt.pack(fill="both", expand=True)

        ttk.Button(body, text="Close [Esc]", style="Accent.TButton", command=self.destroy).pack(anchor="e", pady=(10, 0))
        self.bind("<Escape>", lambda _e: self.destroy())
        self.transient(master)
        self.grab_set()


class ForgeBudgetDialog(tk.Toplevel):
    """Visual Halo 3 Forge Budget Breakdown modal showing resource meters, caps & warnings."""

    def __init__(self, master: tk.Misc, rmap: RadiantMap, forge_session) -> None:
        super().__init__(master)
        self.title("Halo 3 Forge Resource Budget Breakdown")
        self.configure(background=BG_PANEL)
        self.resizable(False, False)

        rep = forge_session.compute_budget(extra_brush_count=len(rmap.brushes))
        hdr = ttk.Frame(self, style="Header.TFrame", padding=(14, 8))
        hdr.pack(fill="x")
        ttk.Label(hdr, text=f"Forge Budget — {rmap.display_name}", style="Header.TLabel").pack(anchor="w")

        frm = ttk.Frame(self, padding=14)
        frm.pack(fill="both", expand=True)

        limits = forge_session.limits
        meters = (
            ("Map Funds ($)", rep.total_points, rep.max_points),
            ("Forge Entities", rep.entity_count, limits.max_entities),
            ("Dynamic Lights", rep.light_count, limits.max_lights),
            ("Vehicles", rep.vehicle_count, limits.max_vehicles),
            ("Gadgets / Triggers", rep.trigger_count, limits.max_triggers),
        )
        for idx, (label, used, cap) in enumerate(meters):
            ttk.Label(frm, text=label, width=20).grid(row=idx, column=0, sticky="w", pady=4)
            pb = ttk.Progressbar(frm, length=240, maximum=max(1, cap), value=min(used, cap))
            pb.grid(row=idx, column=1, padx=8, pady=4)
            ttk.Label(frm, text=f"{used} / {cap}").grid(row=idx, column=2, sticky="e", pady=4)

        summary = f"Radiant Brushes: {len(rmap.brushes)} | Placed Forge Types: {len(rep.per_item_counts)}"
        if rep.warnings:
            summary += "\nWarnings:\n- " + "\n- ".join(rep.warnings)
        ttk.Label(frm, text=summary, style="Muted.TLabel", wraplength=440, justify="left").grid(
            row=len(meters), column=0, columnspan=3, sticky="w", pady=(8, 6)
        )
        ttk.Button(frm, text="Close", style="Accent.TButton", command=self.destroy).grid(
            row=len(meters) + 1, column=2, sticky="e", pady=(4, 0)
        )
        self.transient(master)
        self.grab_set()
