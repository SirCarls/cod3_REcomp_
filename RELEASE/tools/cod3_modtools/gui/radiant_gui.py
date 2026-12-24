"""CoD3 Radiant + Halo 3 Forge Mode Level Editor (thin OOP View delegating to RadiantDocumentController)."""
from __future__ import annotations

import json
import subprocess
import tkinter as tk
from pathlib import Path
from tkinter import filedialog, messagebox, ttk
from typing import Callable, Optional

from .. import SUPPORTED_MP_GAMETYPES
from ..compilers.csg_tools import BrushCsgOperations
from ..compilers.linker import link_project
from ..compilers.map_format import MapBrush, RadiantMap
from ..paths import ModWorkspacePaths
from ..project import ModProject
from .editor_controller import Camera3D, MapEditHistory, RadiantDocumentController
from .forge_panels import (
    ENTITY_TEMPLATES,
    ForgePalettePanel,
    MapInspectorPanel,
    OutlinerPanel,
)
from .map_dialogs import ForgeBudgetDialog, HelpControlsDialog, SaveAsMapDialog
from .theme import apply_dark_theme, attach_tooltip
from .viewport3d import OrthoPane, Viewport3DCanvas


class RadiantWindow(tk.Toplevel):
    """CoD3 Radiant + Halo 3 Forge Mode GUI orchestrating controller actions across viewports & panels."""

    def __init__(
        self,
        master: Optional[tk.Misc],
        project: ModProject,
        workspace: Optional[ModWorkspacePaths] = None,
        start_in_forge: bool = False,
        on_saved_as: Optional[Callable[[ModProject], None]] = None,
    ) -> None:
        super().__init__(master)
        self.on_saved_as = on_saved_as
        self.ctrl = RadiantDocumentController(project=project, workspace=workspace)

        self.var_grid = tk.IntVar(value=self.ctrl.rmap.grid_size)
        self.var_view_mode = tk.StringVar(value="Halo 3 Forge" if start_in_forge else "Quad View")
        self.var_gt_filter = tk.StringVar(value="all")
        self.var_budget_bar = tk.StringVar(value="Budget: $0 / $2500")
        self.var_status = tk.StringVar(value="Ready — Press [Tab] for Halo 3 Forge Mode or [F1] for Controls.")
        self.var_coords_status = tk.StringVar(value="Cam: (0, 0, 0)")

        self._update_window_title()
        self.geometry("1420x880")
        apply_dark_theme(self)

        self._build_menu_bar()
        self._build_ui()
        self._bind_keys()
        self._apply_layout_mode()
        self.after(60, self.redraw_all)

    # Compatibility accessors delegating cleanly to self.ctrl
    @property
    def project(self) -> ModProject:
        return self.ctrl.project

    @property
    def workspace(self) -> ModWorkspacePaths:
        return self.ctrl.workspace

    @property
    def map_path(self) -> Path:
        return self.ctrl.map_path

    @property
    def rmap(self) -> RadiantMap:
        return self.ctrl.rmap

    @rmap.setter
    def rmap(self, value: RadiantMap) -> None:
        self.ctrl.rmap = value
        self.ctrl.forge.objects = value.forge_objects

    @property
    def forge(self):
        return self.ctrl.forge

    @property
    def history(self) -> MapEditHistory:
        return self.ctrl.history

    @property
    def camera(self) -> Camera3D:
        return self.ctrl.camera

    @property
    def sel_kind(self) -> Optional[str]:
        return self.ctrl.sel_kind

    @sel_kind.setter
    def sel_kind(self, value: Optional[str]) -> None:
        self.ctrl.sel_kind = value

    @property
    def sel_id(self) -> Optional[int]:
        return self.ctrl.sel_id

    @sel_id.setter
    def sel_id(self, value: Optional[int]) -> None:
        self.ctrl.sel_id = value

    def set_status(self, message: str) -> None:
        self.var_status.set(message)

    def _update_window_title(self) -> None:
        base_tag = f" [Base: {self.rmap.base_map}]" if self.rmap.base_map else ""
        self.title(
            f"CoD3 Radiant & Forge — {self.project.display_name} "
            f"({self.map_path.name}, {self.rmap.mode.upper()}){base_tag}"
        )

    def _typing_in_field(self) -> bool:
        try:
            w = self.focus_get()
        except Exception:
            return False
        return isinstance(w, (tk.Entry, ttk.Entry, tk.Text, ttk.Combobox))

    def _hotkey(self, fn: Callable[[], None]) -> None:
        if not self._typing_in_field():
            fn()

    def _bind_keys(self) -> None:
        self.bind("<Control-z>", lambda _e: self.on_undo())
        self.bind("<Control-y>", lambda _e: self.on_redo())
        self.bind("<Control-s>", lambda _e: self.on_save(silent=True))
        self.bind("<Control-S>", lambda _e: self.on_save_as())
        self.bind("<F1>", lambda _e: self.on_show_help())
        self.bind("<Tab>", lambda _e: self._hotkey(self._toggle_forge_mode))
        self.bind("<space>", lambda _e: self._hotkey(self.on_forge_spawn_selected))
        self.bind("w", lambda _e: self._hotkey(lambda: self._move_cam(32, 0, 0)))
        self.bind("s", lambda _e: self._hotkey(lambda: self._move_cam(-32, 0, 0)))
        self.bind("a", lambda _e: self._hotkey(lambda: self._move_cam(0, -32, 0)))
        self.bind("d", lambda _e: self._hotkey(lambda: self._move_cam(0, 32, 0)))
        self.bind("e", lambda _e: self._hotkey(lambda: self._move_cam(0, 0, 26)))
        self.bind("q", lambda _e: self._hotkey(lambda: self._move_cam(0, 0, -26)))
        self.bind("f", lambda _e: self._hotkey(self.on_forge_grab_or_drop))
        self.bind("p", lambda _e: self._hotkey(self.on_forge_toggle_precision))
        self.bind("g", lambda _e: self._hotkey(self.on_forge_toggle_magnets))
        self.bind("m", lambda _e: self._hotkey(self.on_forge_cycle_physics))
        self.bind("r", lambda _e: self._hotkey(lambda: self.on_forge_rotate(dyaw=45.0)))
        self.bind("c", lambda _e: self._hotkey(self.on_forge_clone))
        self.bind("y", lambda _e: self._hotkey(self.on_forge_symmetry_mirror))
        self.bind("u", lambda _e: self._hotkey(self.on_forge_upright))
        self.bind("v", lambda _e: self._hotkey(self.on_forge_drop_now))
        self.bind("bracketleft", lambda _e: self._hotkey(lambda: self._adjust_beam(-32.0)))
        self.bind("bracketright", lambda _e: self._hotkey(lambda: self._adjust_beam(32.0)))
        self.bind("<Left>", lambda _e: self._hotkey(lambda: self._on_3d_look_delta(-18.0, 0.0)))
        self.bind("<Right>", lambda _e: self._hotkey(lambda: self._on_3d_look_delta(18.0, 0.0)))
        self.bind("<Up>", lambda _e: self._hotkey(lambda: self._on_3d_look_delta(0.0, -14.0)))
        self.bind("<Down>", lambda _e: self._hotkey(lambda: self._on_3d_look_delta(0.0, 14.0)))
        self.bind("<Delete>", lambda _e: self._hotkey(self.on_delete_selected))

    def _build_menu_bar(self) -> None:
        mbar = tk.Menu(self)

        m_file = tk.Menu(mbar, tearoff=False)
        m_file.add_command(label="Save Map [Ctrl+S]", command=lambda: self.on_save(silent=True))
        m_file.add_command(label="Save As Separate Playable Map...", command=self.on_save_as)
        m_file.add_separator()
        m_file.add_command(label="Import Classic .map...", command=self.on_import_map)
        m_file.add_command(label="Export Classic .map...", command=self.on_export_map)
        m_file.add_separator()
        m_file.add_command(label="Close Editor", command=self.destroy)
        mbar.add_cascade(label="File", menu=m_file)

        m_edit = tk.Menu(mbar, tearoff=False)
        m_edit.add_command(label="Undo [Ctrl+Z]", command=self.on_undo)
        m_edit.add_command(label="Redo [Ctrl+Y]", command=self.on_redo)
        m_edit.add_separator()
        m_edit.add_command(label="Duplicate Selected [C]", command=self._duplicate_any_selected)
        m_edit.add_command(label="Symmetry Mirror Across Origin [Y]", command=self.on_forge_symmetry_mirror)
        m_edit.add_command(label="Delete Selected [Del]", command=self.on_delete_selected)
        mbar.add_cascade(label="Edit", menu=m_edit)

        m_csg = tk.Menu(mbar, tearoff=False)
        m_csg.add_command(label="+ Box Brush", command=self.on_add_brush)
        m_csg.add_command(label="+ Sloped Ramp / Wedge", command=self.on_add_wedge_ramp)
        m_csg.add_command(label="+ 8-Sided Pillar", command=self.on_add_pillar)
        m_csg.add_command(label="+ Staircase", command=self.on_add_staircase)
        m_csg.add_separator()
        m_csg.add_command(label="Hollow Brush into Room", command=self.on_csg_hollow)
        m_csg.add_command(label="Carve Doorway Through Brush", command=self.on_csg_carve_doorway)
        m_csg.add_command(label="Rotate Brush 90°", command=self.on_rotate_brush_z90)
        m_csg.add_separator()
        m_csg.add_command(label="+ Place Entity At Camera", command=self.on_add_selected_entity)
        mbar.add_cascade(label="Radiant CSG", menu=m_csg)

        m_forge = tk.Menu(mbar, tearoff=False)
        m_forge.add_command(label="Toggle Monitor / Quad View [Tab]", command=self._toggle_forge_mode)
        m_forge.add_command(label="Spawn Selected Item [Space]", command=self.on_forge_spawn_selected)
        m_forge.add_command(label="+ Spawn Auto-Paired Teleporters", command=self.on_forge_spawn_tele_pair)
        m_forge.add_command(label="Grab / Drop [F]", command=self.on_forge_grab_or_drop)
        m_forge.add_command(label="Drop To Floor Now [V]", command=self.on_forge_drop_now)
        m_forge.add_command(label="Reset Upright [U]", command=self.on_forge_upright)
        m_forge.add_command(label="Mirror Selected Across Arena [Y]", command=self.on_forge_symmetry_mirror)
        m_forge.add_command(label="Cycle Physics Mode [M]", command=self.on_forge_cycle_physics)
        m_forge.add_command(label="Toggle Precision 0.2x [P]", command=self.on_forge_toggle_precision)
        m_forge.add_command(label="Toggle Magnets [G]", command=self.on_forge_toggle_magnets)
        m_forge.add_separator()
        m_forge.add_command(label="Budget Breakdown...", command=self.on_show_budget)
        m_forge.add_command(label="Delete All Of Selected Type", command=self.on_forge_delete_all_type)
        mbar.add_cascade(label="Halo 3 Forge", menu=m_forge)

        m_build = tk.Menu(mbar, tearoff=False)
        m_build.add_command(label="Playability Audit (Spawns & Budgets)", command=self.on_audit_map)
        m_build.add_command(label="Build & Link Playable Package (.cod)", command=self.on_build_link)
        m_build.add_command(label="Deploy To Built Game Folder...", command=self.on_deploy_to_game)
        m_build.add_separator()
        m_build.add_command(label="Launch Vulkan 3D Viewport", command=self.on_open_vk)
        mbar.add_cascade(label="Build & Play", menu=m_build)

        m_help = tk.Menu(mbar, tearoff=False)
        m_help.add_command(label="Controls & Quick Guide [F1]", command=self.on_show_help)
        mbar.add_cascade(label="Help", menu=m_help)
        self.configure(menu=mbar)

    def _build_ui(self) -> None:
        tb = ttk.Frame(self, padding=(8, 4))
        tb.pack(fill="x")
        for text, cmd, tip, accent in (
            ("Save", lambda: self.on_save(silent=True), "Save .c3map cleanly without popup [Ctrl+S]", True),
            ("Save As...", self.on_save_as, "Fork this map under a separate playable Map ID", True),
            ("Undo", self.on_undo, "Undo last edit [Ctrl+Z]", False),
            ("Redo", self.on_redo, "Redo edit [Ctrl+Y]", False),
            ("+ Box", self.on_add_brush, "Add a solid structural block brush at camera", False),
            ("+ Ramp", self.on_add_wedge_ramp, "Add a 5-plane sloped ramp brush", False),
            ("+ Pillar", self.on_add_pillar, "Add an 8-sided column pillar brush", False),
            ("Hollow", self.on_csg_hollow, "Turn selected box brush into a 6-wall hollow room", False),
            ("Carve Door", self.on_csg_carve_doorway, "Punch a center doorway opening into selected wall", False),
            ("Audit", self.on_audit_map, "Check spawns, gametypes & Halo 3 Forge budgets for in-game play", False),
            ("Deploy...", self.on_deploy_to_game, "Compile & install straight into your game's userdata/addons/", True),
        ):
            btn = ttk.Button(tb, text=text, style="Accent.TButton" if accent else "TButton", command=cmd)
            btn.pack(side="left", padx=2)
            attach_tooltip(btn, tip)

        ttk.Label(tb, text="Grid:").pack(side="left", padx=(6, 2))
        cb_grid = ttk.Combobox(tb, textvariable=self.var_grid, values=(4, 8, 16, 32, 64), width=4, state="readonly")
        cb_grid.pack(side="left")
        cb_grid.bind("<<ComboboxSelected>>", lambda _e: self._on_grid_changed())

        ttk.Label(tb, text="View:").pack(side="left", padx=(6, 2))
        cb_view = ttk.Combobox(tb, textvariable=self.var_view_mode, values=("Quad View", "3D Only", "Halo 3 Forge"), width=12, state="readonly")
        cb_view.pack(side="left")
        cb_view.bind("<<ComboboxSelected>>", lambda _e: self._apply_layout_mode())

        ttk.Label(tb, text="Mode:").pack(side="left", padx=(6, 2))
        cb_gt = ttk.Combobox(tb, textvariable=self.var_gt_filter, values=("all",) + SUPPORTED_MP_GAMETYPES, width=5, state="readonly")
        cb_gt.pack(side="left")
        cb_gt.bind("<<ComboboxSelected>>", lambda _e: self.redraw_all())

        btn_help = ttk.Button(tb, text="? Help", command=self.on_show_help)
        btn_help.pack(side="right", padx=2)
        attach_tooltip(btn_help, "Show controls & workflow guide [F1].")

        fb = ttk.Frame(self, padding=(8, 3))
        fb.pack(fill="x")
        for text, cmd, tip, accent in (
            ("Spawn [Space]", self.on_forge_spawn_selected, "Spawn selected palette item & grab [Space]", True),
            ("+ Tele Pair", self.on_forge_spawn_tele_pair, "Auto-spawn paired Teleporter Sender & Receiver", False),
            ("Grab/Drop [F]", self.on_forge_grab_or_drop, "Grab item under crosshair or release held item [F]", False),
            ("Floor [V]", self.on_forge_drop_now, "Drop held/selected item to floor [V]", False),
            ("Upright [U]", self.on_forge_upright, "Reset Pitch & Roll upright [U]", False),
            ("Mirror [Y]", self.on_forge_symmetry_mirror, "Symmetry-mirror selected item or brush across center [Y]", False),
            ("Rot [R]", lambda: self.on_forge_rotate(dyaw=45.0), "Rotate Yaw [R]", False),
            ("Physics [M]", self.on_forge_cycle_physics, "Cycle Normal / Fixed / Phased [M]", False),
            ("Precision [P]", self.on_forge_toggle_precision, "Toggle 0.2x precision [P]", False),
            ("Magnets [G]", self.on_forge_toggle_magnets, "Toggle magnetic flush snapping [G]", False),
            ("Del", self.on_delete_selected, "Delete selection [Delete]", False),
        ):
            btn = ttk.Button(fb, text=text, style="Accent.TButton" if accent else "TButton", command=cmd)
            btn.pack(side="left", padx=2)
            attach_tooltip(btn, tip)

        btn_budget = ttk.Button(fb, textvariable=self.var_budget_bar, command=self.on_show_budget)
        btn_budget.pack(side="right", padx=4)
        attach_tooltip(btn_budget, "Open Halo 3 Forge Budget Breakdown meters.")

        main = ttk.PanedWindow(self, orient="horizontal")
        main.pack(fill="both", expand=True, padx=8, pady=4)

        left_tabs = ttk.Notebook(main)
        self.forge_palette_panel = ForgePalettePanel(left_tabs, on_spawn_item=self.on_forge_spawn_selected)
        self.outliner_panel = OutlinerPanel(
            left_tabs,
            on_select=self._on_outliner_picked,
            on_add_entity=self.on_add_selected_entity,
            on_focus_item=self._focus_camera_on,
        )
        left_tabs.add(self.forge_palette_panel, text="Halo 3 Forge Palette")
        left_tabs.add(self.outliner_panel, text="Radiant / Outliner")
        main.add(left_tabs, weight=1)

        self.view_host = ttk.Frame(main)
        self.view_host.columnconfigure(0, weight=1)
        self.view_host.columnconfigure(1, weight=1)
        self.view_host.rowconfigure(0, weight=1)
        self.view_host.rowconfigure(1, weight=1)

        self.viewport_3d = Viewport3DCanvas(
            self.view_host,
            camera=self.camera,
            on_click_select=self._on_3d_click_pos,
            on_look_delta=self._on_3d_look_delta,
            on_wheel_delta=lambda step: self._adjust_beam(step * 24.0),
        )
        self.canvas_3d = self.viewport_3d.canvas
        self.canvas_3d.bind("<Configure>", lambda _e: self.redraw_3d())

        self.pane_xy = OrthoPane(self.view_host, "xy", self._on_ortho_select, self._on_ortho_drag, self._on_ortho_resize)
        self.pane_xz = OrthoPane(self.view_host, "xz", self._on_ortho_select, self._on_ortho_drag, self._on_ortho_resize)
        self.pane_yz = OrthoPane(self.view_host, "yz", self._on_ortho_select, self._on_ortho_drag, self._on_ortho_resize)

        self.canvas_3d.grid(row=0, column=0, sticky="nsew", padx=2, pady=2)
        self.pane_xy.canvas.grid(row=0, column=1, sticky="nsew", padx=2, pady=2)
        self.pane_xz.canvas.grid(row=1, column=0, sticky="nsew", padx=2, pady=2)
        self.pane_yz.canvas.grid(row=1, column=1, sticky="nsew", padx=2, pady=2)
        main.add(self.view_host, weight=4)

        self.inspector_panel = MapInspectorPanel(
            main,
            on_apply_forge=self.on_apply_forge_inspector,
            on_apply_raw=self.on_apply_inspector,
            on_quick_action=self._handle_inspector_quick_action,
        )
        main.add(self.inspector_panel, weight=1)

        sbar = ttk.Frame(self, style="Status.TFrame", padding=(10, 4))
        sbar.pack(fill="x", side="bottom")
        ttk.Label(sbar, textvariable=self.var_status, style="Status.TLabel").pack(side="left")
        ttk.Label(sbar, textvariable=self.var_coords_status, style="Status.TLabel").pack(side="right")

    # -- View & Layout helpers -------------------------------------------------------------

    def on_show_help(self) -> None:
        HelpControlsDialog(self)

    def on_show_budget(self) -> None:
        ForgeBudgetDialog(self, self.rmap, self.forge)

    def _toggle_forge_mode(self) -> None:
        nxt = "Quad View" if self.var_view_mode.get() == "Halo 3 Forge" else "Halo 3 Forge"
        self.var_view_mode.set(nxt)
        self._apply_layout_mode()
        self.set_status(f"Switched to {nxt} mode.")

    def _apply_layout_mode(self) -> None:
        mode = self.var_view_mode.get()
        if mode in ("3D Only", "Halo 3 Forge"):
            self.pane_xy.canvas.grid_remove()
            self.pane_xz.canvas.grid_remove()
            self.pane_yz.canvas.grid_remove()
            self.canvas_3d.grid(row=0, column=0, rowspan=2, columnspan=2, sticky="nsew")
        else:
            self.canvas_3d.grid(row=0, column=0, rowspan=1, columnspan=1, sticky="nsew")
            self.pane_xy.canvas.grid()
            self.pane_xz.canvas.grid()
            self.pane_yz.canvas.grid()
        self.redraw_all()

    def _on_grid_changed(self) -> None:
        self.rmap.grid_size = int(self.var_grid.get())
        self.set_status(f"Grid snap set to {self.rmap.grid_size} units.")
        self.redraw_all()

    def _move_cam(self, f: float, s: float, c: float) -> None:
        self.ctrl.move_camera(f, s, c, forge_mode=(self.var_view_mode.get() == "Halo 3 Forge"))
        self.redraw_all()

    def _focus_camera_on(self, kind: str, obj_id: int) -> None:
        if self.ctrl.focus_on(kind, obj_id):
            self._sync_inspector()
            self.set_status(f"Focused camera on {kind} #{obj_id}.")
            self.redraw_all()

    def redraw_3d(self) -> None:
        self.viewport_3d.redraw(
            self.rmap, self.forge, self.sel_kind, self.sel_id,
            self.var_view_mode.get(), gametype_filter=self.var_gt_filter.get(),
        )

    def redraw_all(self) -> None:
        self.redraw_3d()
        self.pane_xy.redraw(self.rmap, self.sel_kind, self.sel_id)
        self.pane_xz.redraw(self.rmap, self.sel_kind, self.sel_id)
        self.pane_yz.redraw(self.rmap, self.sel_kind, self.sel_id)
        self.outliner_panel.refresh(self.rmap)
        self.forge_palette_panel.refresh(self.forge, len(self.rmap.brushes))
        rep = self.forge.compute_budget(extra_brush_count=len(self.rmap.brushes))
        self.var_budget_bar.set(
            f"Budget: ${rep.total_points}/{rep.max_points} | Ent: {rep.entity_count}/512 | "
            f"Phys: {self.forge.default_placement_physics.upper()}"
        )
        self.var_coords_status.set(
            f"Cam: ({self.camera.x:.0f}, {self.camera.y:.0f}, {self.camera.z:.0f}) | "
            f"Yaw: {self.camera.yaw_deg:.0f}° | Grid: {self.rmap.grid_size}"
        )

    def _sync_inspector(self) -> None:
        self.inspector_panel.sync_from_selection(self.rmap, self.forge, self.sel_kind, self.sel_id)

    # -- Delegated Action Handlers ---------------------------------------------------------

    def _handle_inspector_quick_action(self, action_id: str) -> None:
        if action_id == "drop_floor":
            self.on_forge_drop_now()
        elif action_id == "upright":
            self.on_forge_upright()
        elif action_id == "duplicate":
            self._duplicate_any_selected()
        elif action_id == "focus" and self.sel_kind is not None and self.sel_id is not None:
            self._focus_camera_on(self.sel_kind, self.sel_id)
        elif action_id in ("rot_-45", "rot_+45"):
            if self.sel_kind == "forge":
                self.on_forge_rotate(dyaw=-45.0 if action_id == "rot_-45" else 45.0)
            elif self.sel_kind == "brush":
                self.on_rotate_brush_z90()
        elif action_id.startswith("grow_"):
            axis_map = {"x": 0, "y": 1, "z": 2}
            parts = action_id.split("_")
            if self.ctrl.resize_selected_brush(axis_map.get(parts[1], 0), 1, 32.0 if parts[2] == "+" else -32.0):
                self._sync_inspector()
                self.redraw_all()
        else:
            vec_map = {
                "nudge_-x": (-1, 0, 0), "nudge_+x": (1, 0, 0),
                "nudge_-y": (0, -1, 0), "nudge_+y": (0, 1, 0),
                "nudge_-z": (0, 0, -1), "nudge_+z": (0, 0, 1),
            }
            if action_id in vec_map and self.ctrl.nudge_selected(vec_map[action_id]):
                self._sync_inspector()
                self.redraw_all()

    def _duplicate_any_selected(self) -> None:
        if self.sel_kind == "forge" or self.forge.held_object_id is not None:
            self.on_forge_clone()
            return
        if self.sel_kind == "brush":
            src = next((b for b in self.rmap.brushes if b.brush_id == self.sel_id), None)
            if src and src.bounds:
                self.history.push(self.rmap)
                bid = self.rmap.next_brush_id()
                step = float(max(32, self.rmap.grid_size))
                lo, hi = src.bounds
                self.rmap.brushes.append(MapBrush(bid, f"{src.name}_copy", src.material, bounds=((lo[0] + step, lo[1], lo[2]), (hi[0] + step, hi[1], hi[2]))))
                self.ctrl.sel_kind, self.ctrl.sel_id = "brush", bid
                self.set_status(f"Duplicated brush #{bid}.")
                self._sync_inspector()
                self.redraw_all()

    def on_forge_spawn_selected(self) -> None:
        pid = self.forge_palette_panel.selected_palette_id()
        try:
            obj = self.ctrl.spawn_forge_item(pid, grab=True)
        except ValueError as exc:
            messagebox.showwarning("Forge Budget Limit", str(exc), parent=self)
            return
        self.set_status(f"Spawned & holding '{pid}' — wheel/arrows move, [F] drops.")
        self._sync_inspector()
        self.redraw_all()

    def on_forge_spawn_tele_pair(self) -> None:
        try:
            _s, _r, ch = self.ctrl.spawn_teleporter_pair()
        except ValueError as exc:
            messagebox.showwarning("Forge Budget Limit", str(exc), parent=self)
            return
        self.set_status(f"Spawned linked Teleporter Pair on Channel {ch}.")
        self._sync_inspector()
        self.redraw_all()

    def on_forge_symmetry_mirror(self) -> None:
        try:
            res = self.ctrl.mirror_selected_symmetry()
        except ValueError as exc:
            messagebox.showwarning("Forge Budget Limit", str(exc), parent=self)
            return
        if res:
            self.set_status(f"Symmetry-mirrored {res[0]} across arena origin -> #{res[1]}.")
            self._sync_inspector()
            self.redraw_all()

    def on_forge_grab_or_drop(self) -> None:
        action, obj = self.ctrl.grab_or_drop()
        if action == "dropped" and obj:
            self.set_status(f"Released Forge #{obj.object_id} ({obj.physics_mode}).")
        elif action == "grabbed" and obj:
            self.set_status(f"Grabbed Forge #{obj.object_id} on Monitor beam.")
        else:
            self.set_status("Aim crosshair at a Forge object and press [F] to grab.")
        self._sync_inspector()
        self.redraw_all()

    def on_forge_rotate(self, dyaw: float = 45.0, dpitch: float = 0.0) -> None:
        if self.ctrl.rotate_forge(dyaw=dyaw, dpitch=dpitch):
            self._sync_inspector()
            self.redraw_all()

    def on_forge_clone(self) -> None:
        try:
            cl = self.ctrl.clone_forge()
        except ValueError as exc:
            messagebox.showwarning("Forge Clone Limit", str(exc), parent=self)
            return
        if cl:
            self.set_status(f"Cloned into Forge #{cl.object_id}.")
            self._sync_inspector()
            self.redraw_all()

    def on_forge_cycle_physics(self) -> None:
        nxt = self.forge.cycle_physics_mode()
        self.set_status(f"Forge physics mode: {nxt.upper()}.")
        self._sync_inspector()
        self.redraw_all()

    def on_forge_cycle_snap(self) -> None:
        ang = self.forge.cycle_angle_snap()
        self.set_status(f"Forge rotation snap: {'Free' if ang <= 0 else f'{ang:.0f}°'}.")
        self.redraw_all()

    def on_forge_toggle_precision(self) -> None:
        self.forge.precision_mode = not self.forge.precision_mode
        self.set_status(f"Precision 0.2x {'ON' if self.forge.precision_mode else 'OFF'}.")
        self.redraw_3d()

    def on_forge_toggle_magnets(self) -> None:
        self.forge.magnet_snap = not self.forge.magnet_snap
        self.set_status(f"Magnet snap {'ON' if self.forge.magnet_snap else 'OFF'}.")
        self.redraw_3d()

    def on_forge_drop_now(self) -> None:
        dropped = self.ctrl.drop_now()
        if dropped is not None:
            self.set_status(f"Dropped Forge #{dropped.object_id} onto surface.")
            self._sync_inspector()
            self.redraw_all()

    def on_forge_upright(self) -> None:
        if self.ctrl.upright() is not None:
            self.set_status("Reset Pitch/Roll upright (0°).")
            self._sync_inspector()
            self.redraw_all()

    def _adjust_beam(self, delta: float) -> None:
        if self.forge.held_object_id is not None:
            fwd, _, _ = self.camera.basis()
            dist = self.forge.adjust_carry_distance(delta, (self.camera.x, self.camera.y, self.camera.z), fwd)
            self.set_status(f"Monitor beam distance: {dist:.0f}")
            self._sync_inspector()
            self.redraw_all()
        else:
            self._move_cam(delta, 0.0, 0.0)

    def on_forge_delete_all_type(self) -> None:
        obj = self.forge.get_object(self.forge.held_object_id or self.forge.selected_object_id)
        if obj is None:
            return
        self.history.push(self.rmap)
        removed = self.forge.delete_all_of_palette(obj.palette_id)
        self.ctrl.sel_kind, self.ctrl.sel_id = None, None
        self.set_status(f"Deleted {removed} '{obj.palette_id}' item(s).")
        self._sync_inspector()
        self.redraw_all()

    def _on_outliner_picked(self, kind: str, obj_id: int) -> None:
        self.ctrl.sel_kind, self.ctrl.sel_id = kind, obj_id
        if kind == "forge":
            self.forge.selected_object_id = obj_id
        self._sync_inspector()
        self.redraw_all()

    def _on_ortho_select(self, axis_mode: Optional[str], wu: float, wv: float) -> None:
        if axis_mode is not None:
            self.ctrl.select_in_ortho(axis_mode, wu, wv, self.pane_xy.zoom)
            self._sync_inspector()
        self.redraw_all()

    def _on_ortho_drag(self, axis_mode: str, du: float, dv: float) -> None:
        if self.ctrl.drag_selection_in_ortho(axis_mode, du, dv):
            self._sync_inspector()
            self.redraw_all()

    def _on_ortho_resize(self, axis_mode: str, corner_tag: str, du: float, dv: float) -> None:
        if self.ctrl.resize_brush_in_ortho(axis_mode, corner_tag, du, dv):
            self.set_status(f"Resized brush #{self.sel_id} via 2D corner grip.")
            self._sync_inspector()
            self.redraw_all()

    def _on_3d_click_pos(self, px: int, py: int) -> None:
        self.canvas_3d.focus_set()
        if self.var_view_mode.get() == "Halo 3 Forge" and self.forge.held_object_id is not None:
            self.on_forge_grab_or_drop()
            return
        w = max(120, self.canvas_3d.winfo_width() or 480)
        h = max(120, self.canvas_3d.winfo_height() or 360)
        res = self.ctrl.select_in_3d(px, py, w, h)
        if res:
            self._sync_inspector()
            self.set_status(f"Selected {res[0]} #{res[1]}.")
            self.redraw_all()

    def _on_3d_look_delta(self, dx: float, dy: float) -> None:
        self.ctrl.look_delta(dx, dy, forge_mode=(self.var_view_mode.get() == "Halo 3 Forge"))
        self.redraw_all()

    def on_add_brush(self) -> None:
        b = self.ctrl.add_box()
        self.set_status(f"Added Box brush #{b.brush_id}.")
        self._sync_inspector()
        self.redraw_all()

    def on_add_wedge_ramp(self) -> None:
        b = self.ctrl.add_ramp()
        self.set_status(f"Added Sloped Ramp brush #{b.brush_id}.")
        self._sync_inspector()
        self.redraw_all()

    def on_add_pillar(self) -> None:
        b = self.ctrl.add_pillar()
        self.set_status(f"Added 8-sided Pillar brush #{b.brush_id}.")
        self._sync_inspector()
        self.redraw_all()

    def on_add_staircase(self) -> None:
        steps = self.ctrl.add_staircase()
        self.set_status(f"Added {len(steps)}-step Staircase prefab.")
        self._sync_inspector()
        self.redraw_all()

    def on_csg_hollow(self) -> None:
        try:
            self.ctrl.hollow_selected()
        except ValueError as exc:
            messagebox.showwarning("CSG Hollow", str(exc), parent=self)
            return
        self.set_status("Hollowed selected brush into 6 enclosing room walls.")
        self._sync_inspector()
        self.redraw_all()

    def on_csg_carve_doorway(self) -> None:
        pieces = self.ctrl.carve_doorway_selected()
        if not pieces:
            messagebox.showinfo("CSG Carve", "Select a wall/box brush first to punch a center doorway.", parent=self)
            return
        self.set_status(f"Carved doorway opening ({len(pieces)} solid pieces kept).")
        self._sync_inspector()
        self.redraw_all()

    def on_rotate_brush_z90(self) -> None:
        if self.ctrl.rotate_brush_90():
            self.set_status(f"Rotated brush #{self.sel_id} by 90°.")
            self._sync_inspector()
            self.redraw_all()

    def on_audit_map(self) -> None:
        rep = self.ctrl.audit()
        lines = [
            f"Playable In-Game: {'YES — Ready to Build & Deploy!' if rep.playable else 'NEEDS FIXES'}",
            f"Brushes: {rep.brush_count} | Forge Items: {rep.forge_count} | Total Entities: {rep.entity_count}",
        ]
        if rep.errors:
            lines.append("\nRequired Fixes:\n- " + "\n- ".join(rep.errors))
        if rep.warnings:
            lines.append("\nRecommendations:\n- " + "\n- ".join(rep.warnings))
        self.set_status("Audit finished: " + ("Playable!" if rep.playable else "Needs fixes."))
        messagebox.showinfo("Map Playability Audit", "\n".join(lines), parent=self)

    def on_add_selected_entity(self) -> None:
        cls_name = self.outliner_panel.selected_entity_class()
        ent = self.ctrl.add_entity(cls_name, ENTITY_TEMPLATES.get(cls_name))
        self.set_status(f"Placed '{cls_name}' entity #{ent.entity_id}.")
        self._sync_inspector()
        self.redraw_all()

    def on_delete_selected(self) -> None:
        if self.ctrl.delete_selected():
            self.set_status("Deleted selected item.")
            self._sync_inspector()
            self.redraw_all()

    def on_apply_forge_inspector(self) -> None:
        if self.sel_kind != "forge":
            return
        self.history.push(self.rmap)
        if self.inspector_panel.apply_forge_to_selected(self.forge, self.sel_id):
            self.set_status(f"Updated Forge options on #{self.sel_id}.")
            self.redraw_all()

    def on_apply_inspector(self) -> None:
        insp = self.inspector_panel
        if self.sel_kind == "forge":
            fobj = self.forge.get_object(self.sel_id)
            if fobj is None:
                return
            self.history.push(self.rmap)
            o = [float(x) for x in insp.var_origin.get().split()[:3]]
            a = [float(x) for x in insp.var_angles.get().split()[:3]]
            if len(o) == 3:
                fobj.origin = (o[0], o[1], o[2])
            if len(a) == 3:
                fobj.angles = (a[0], a[1], a[2])
            fobj.kv_overrides = {str(k): str(v) for k, v in json.loads(insp.var_kv.get() or "{}").items()}
        elif self.sel_kind == "brush":
            b = next((x for x in self.rmap.brushes if x.brush_id == self.sel_id), None)
            if b is None:
                return
            self.history.push(self.rmap)
            b.name = insp.var_class.get().strip() or b.name
            b.material = insp.var_material.get().strip() or b.material
            if b.bounds:
                p0 = [float(x) for x in insp.var_origin.get().split()[:3]]
                p1 = [float(x) for x in insp.var_angles.get().split()[:3]]
                if len(p0) == 3 and len(p1) == 3:
                    b.bounds = (
                        (min(p0[0], p1[0]), min(p0[1], p1[1]), min(p0[2], p1[2])),
                        (max(p0[0], p1[0]), max(p0[1], p1[1]), max(p0[2], p1[2])),
                    )
        elif self.sel_kind == "entity":
            e = next((x for x in self.rmap.entities if x.entity_id == self.sel_id), None)
            if e is None:
                return
            self.history.push(self.rmap)
            e.classname = insp.var_class.get().strip() or e.classname
            o = [float(x) for x in insp.var_origin.get().split()[:3]]
            a = [float(x) for x in insp.var_angles.get().split()[:3]]
            if len(o) == 3:
                e.origin = (o[0], o[1], o[2])
            if len(a) == 3:
                e.angles = (a[0], a[1], a[2])
            e.kv = {str(k): str(v) for k, v in json.loads(insp.var_kv.get() or "{}").items()}
        self.set_status("Applied property changes.")
        self.redraw_all()

    def on_undo(self) -> None:
        if self.ctrl.undo():
            self.set_status("Undid last edit.")
            self.redraw_all()

    def on_redo(self) -> None:
        if self.ctrl.redo():
            self.set_status("Redid edit.")
            self.redraw_all()

    def on_save(self, silent: bool = False) -> None:
        self.ctrl.save_map()
        msg = (
            f"Saved {self.map_path.name} ({len(self.rmap.brushes)} brushes, "
            f"{len(self.rmap.entities)} entities, {len(self.rmap.forge_objects)} Forge items)."
        )
        self.set_status(msg)
        if not silent:
            messagebox.showinfo("Saved", msg, parent=self)

    def on_save_as(self) -> None:
        self.on_save(silent=True)
        dlg = SaveAsMapDialog(self, self.workspace, self.project, self.rmap)
        self.wait_window(dlg)
        if dlg.result_project is not None:
            self.ctrl.load_project(dlg.result_project)
            self._update_window_title()
            self._sync_inspector()
            self.redraw_all()
            if self.on_saved_as is not None:
                self.on_saved_as(dlg.result_project)
            built_msg = (
                f"\nBuilt playable .cod: {dlg.result_report.cod_path.name}"
                if dlg.result_report is not None
                else ""
            )
            self.set_status(f"Saved separate map '{self.project.mod_id}'.")
            messagebox.showinfo(
                "Saved As Separate Map",
                f"Created independent playable map '{self.project.mod_id}' in {self.project.root}.{built_msg}",
                parent=self,
            )

    def on_import_map(self) -> None:
        chosen = filedialog.askopenfilename(title="Import classic .map", filetypes=[("Radiant Map", "*.map"), ("All", "*.*")], parent=self)
        if not chosen:
            return
        self.ctrl.import_quake_map_text(Path(chosen).read_text(encoding="utf-8"))
        self.set_status(f"Imported '{Path(chosen).name}'.")
        self.redraw_all()

    def on_export_map(self) -> None:
        chosen = filedialog.asksaveasfilename(title="Export classic .map", defaultextension=".map", filetypes=[("Radiant Map", "*.map")], parent=self)
        if not chosen:
            return
        Path(chosen).write_text(self.ctrl.export_quake_map_text(), encoding="utf-8")
        self.set_status(f"Exported '{Path(chosen).name}'.")

    def on_open_vk(self) -> None:
        self.on_save(silent=True)
        vk_bin = self.workspace.radiant_vk_binary
        if not vk_bin.is_file():
            messagebox.showinfo("Vulkan 3D Viewport", f"Optional Vulkan binary not built at {vk_bin}. Built-in 3D canvas remains active.", parent=self)
            return
        subprocess.Popen([str(vk_bin), str(self.map_path)], cwd=str(self.project.root))
        self.set_status("Launched optional Vulkan 3D viewport.")

    def on_build_link(self) -> None:
        self.on_save(silent=True)
        try:
            rep = link_project(self.project)
            self.set_status(f"Linked {rep.cod_path.name} ({rep.entities_count} entities, {rep.forge_objects_count} Forge objects).")
            messagebox.showinfo(
                "Map Linked",
                f"Built {rep.cod_path.name} ({rep.entities_count} entities, {rep.forge_objects_count} Forge objects).",
                parent=self,
            )
        except Exception as exc:
            messagebox.showerror("Build Failed", str(exc), parent=self)

    def on_deploy_to_game(self) -> None:
        chosen = filedialog.askdirectory(title="Select Built CoD3 Game Folder for In-Game Play", parent=self)
        if not chosen:
            return
        self.on_save(silent=True)
        gp = Path(chosen).resolve()
        try:
            rep = link_project(
                self.project,
                install_addons_dir=gp / "userdata" / "addons",
                install_user_textures_dir=gp / "userdata" / "user_textures",
            )
            self.set_status(f"Deployed '{self.project.mod_id}' to game userdata/addons.")
            messagebox.showinfo(
                "Deployed For In-Game Play",
                f"Installed '{self.project.mod_id}' to:\n{gp / 'userdata' / 'addons' / self.project.mod_id}\n"
                f"Mode: {self.rmap.mode.upper()}"
                + (f"\nBase Map Overlay: {self.rmap.base_map}" if self.rmap.base_map else "")
                + f"\nMP SHA-256: {rep.mp_compat_sha256[:16]}...",
                parent=self,
            )
        except Exception as exc:
            messagebox.showerror("Deploy Failed", str(exc), parent=self)


__all__ = [
    "Camera3D",
    "ENTITY_TEMPLATES",
    "MapEditHistory",
    "OrthoPane",
    "RadiantDocumentController",
    "RadiantWindow",
]
