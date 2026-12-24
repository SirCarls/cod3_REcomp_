"""Modular OOP Panels for CoD3 Radiant & Forge (Searchable Palette, Outliner, and Nudge Inspector)."""
from __future__ import annotations

import json
import tkinter as tk
from tkinter import ttk
from typing import Callable, Dict, Optional

from .. import SUPPORTED_MP_GAMETYPES
from ..compilers.map_format import RadiantMap
from ..forge.engine import ForgeSession
from ..forge.models import ForgeObject
from ..forge.palette import (
    FORGE_CATEGORIES,
    PALETTE_BY_ID,
    PHYSICS_MODES,
    SYMMETRY_MODES,
    TEAM_MODES,
    get_palette_items,
)
from .theme import ACCENT, BG_DARK, BG_HEADER, BG_INPUT, FG_MUTED, FG_TEXT, attach_tooltip


ENTITY_TEMPLATES: Dict[str, Dict[str, str]] = {
    "info_player_start": {"splitscreen_slot": "0"},
    "spawn_dm": {"gametypes": "dm"},
    "spawn_tdm_allies": {"gametypes": "tdm war dom ctf hq"},
    "spawn_tdm_axis": {"gametypes": "tdm war dom ctf hq"},
    "war_flag": {"gametypes": "war", "script_label": "flag_1"},
    "ctf_flag_allies": {"gametypes": "ctf"},
    "ctf_flag_axis": {"gametypes": "ctf"},
    "hq_point": {"gametypes": "hq", "radius": "128"},
    "dom_flag": {"gametypes": "dom", "label": "B"},
    "script_vehicle": {"vehicletype": "v_jeep", "gametypes": "war ctf"},
    "trigger_multiple": {"targetname": "mod_trigger", "radius": "96", "wait": "1.0"},
    "light": {"light": "350", "color": "1.0 0.92 0.80"},
}


def filter_palette_items(category: str, query: str) -> list:
    """Pure filter helper returning palette specs matching category and search query."""
    items = get_palette_items(category)
    q = query.strip().lower()
    if not q:
        return items
    return [it for it in items if q in it.display_name.lower() or q in it.item_id.lower() or q in it.category.lower()]


def describe_palette_item(item_id: str) -> str:
    """Human-readable helper text explaining how a selected Forge item works in-game."""
    spec = PALETTE_BY_ID.get(item_id)
    if spec is None:
        return "Select any Halo 3 Forge item above to preview its cost, cap, and placement mode."
    extra = ""
    if spec.classname == "forge_teleporter":
        extra = "Tip: Match Teleporter Channel (1-15) between Sender and Receiver."
    elif spec.classname == "forge_launch_pad":
        extra = "Tip: Rotated yaw controls launch direction in CoD3."
    elif spec.is_structural:
        extra = "Compiles into solid collision + Radiant triangles (Magnets [G] snap edges flush)."
    elif spec.classname == "forge_weapon_spawn":
        extra = "Respawns on fixed 60 Hz timer cleanly across all frame rates."
    return (
        f"{spec.display_name} ({spec.category})\n"
        f"Cost: ${spec.cost} | Max Allowed: {spec.max_allowed} | Physics: {spec.default_physics.upper()}\n"
        f"{extra}"
    )


class ForgePalettePanel(ttk.Frame):
    """Searchable browser panel listing Halo 3 Forge items, descriptions, costs, and 1-click spawn."""

    def __init__(self, master: tk.Misc, on_spawn_item: Callable[[], None]) -> None:
        super().__init__(master, padding=6)
        self.var_category = tk.StringVar(value="All")
        self.var_search = tk.StringVar(value="")
        self.var_card_desc = tk.StringVar(value=describe_palette_item("block_1x1"))
        self._last_forge: Optional[ForgeSession] = None
        self._last_brushes: int = 0

        ttk.Label(self, text="Category & Search Filter", style="Muted.TLabel").pack(anchor="w")
        cat_cb = ttk.Combobox(self, textvariable=self.var_category, values=("All",) + FORGE_CATEGORIES, state="readonly")
        cat_cb.pack(fill="x", pady=(2, 4))
        cat_cb.bind("<<ComboboxSelected>>", lambda _e: self._refilter())
        attach_tooltip(cat_cb, "Filter Halo 3 Forge objects by role (Structures, Weapons, Vehicles, Spawns, Gadgets).")

        search_row = ttk.Frame(self)
        search_row.pack(fill="x", pady=(0, 6))
        ent_s = ttk.Entry(search_row, textvariable=self.var_search)
        ent_s.pack(side="left", fill="x", expand=True)
        btn_clr = ttk.Button(search_row, text="X", width=2, command=lambda: self.var_search.set(""))
        btn_clr.pack(side="left", padx=(4, 0))
        attach_tooltip(ent_s, "Type to search items (e.g. garand, teleporter, tank, bunker).")
        self.var_search.trace_add("write", lambda *_: self._refilter())

        self.tree = ttk.Treeview(self, columns=("cost", "cnt"), show="tree headings", selectmode="browse")
        self.tree.heading("#0", text="Forge Item")
        self.tree.heading("cost", text="$")
        self.tree.heading("cnt", text="Cap")
        self.tree.column("#0", width=165)
        self.tree.column("cost", width=36, anchor="e")
        self.tree.column("cnt", width=48, anchor="e")
        self.tree.pack(fill="both", expand=True)
        self.tree.bind("<<TreeviewSelect>>", self._on_pick)
        self.tree.bind("<Double-1>", lambda _e: on_spawn_item())

        card = ttk.LabelFrame(self, text="Item Preview", padding=6)
        card.pack(fill="x", pady=(6, 4))
        ttk.Label(card, textvariable=self.var_card_desc, wraplength=245, justify="left").pack(anchor="w")

        btn_spawn = ttk.Button(self, text="+ Spawn Into Map [Space]", style="Accent.TButton", command=on_spawn_item)
        btn_spawn.pack(fill="x", pady=(2, 0))
        attach_tooltip(btn_spawn, "Spawn this item in front of the 3D Monitor camera and hold it immediately.")

    def _on_pick(self, _evt=None) -> None:
        self.var_card_desc.set(describe_palette_item(self.selected_palette_id()))

    def _refilter(self) -> None:
        if self._last_forge is not None:
            self.refresh(self._last_forge, self._last_brushes)

    def selected_palette_id(self) -> str:
        sel = self.tree.selection()
        return sel[0] if sel else "block_1x1"

    def refresh(self, forge: ForgeSession, brush_count: int) -> None:
        self._last_forge = forge
        self._last_brushes = brush_count
        prev_sel = self.selected_palette_id() if self.tree.selection() else None
        self.tree.delete(*self.tree.get_children())
        rep = forge.compute_budget(extra_brush_count=brush_count)
        items = filter_palette_items(self.var_category.get(), self.var_search.get())
        for item in items:
            cnt = rep.per_item_counts.get(item.item_id, 0)
            self.tree.insert("", "end", iid=item.item_id, text=item.display_name, values=(f"${item.cost}", f"{cnt}/{item.max_allowed}"))
        if prev_sel and self.tree.exists(prev_sel):
            self.tree.selection_set(prev_sel)
        elif items:
            self.tree.selection_set(items[0].item_id)
            self.var_card_desc.set(describe_palette_item(items[0].item_id))


class OutlinerPanel(ttk.Frame):
    """Radiant entity template palette + live filterable scene outliner tree."""

    def __init__(
        self,
        master: tk.Misc,
        on_select: Callable[[str, int], None],
        on_add_entity: Optional[Callable[[], None]] = None,
        on_focus_item: Optional[Callable[[str, int], None]] = None,
    ) -> None:
        super().__init__(master, padding=6)
        self._on_select = on_select
        self._on_focus = on_focus_item
        self.var_kind_filter = tk.StringVar(value="All")
        self._last_rmap: Optional[RadiantMap] = None

        ttk.Label(self, text="Entity Classes", style="Header.TLabel").pack(anchor="w")
        self.ent_palette = tk.Listbox(
            self, height=8, bg=BG_DARK, fg=FG_TEXT, selectbackground=ACCENT, selectforeground="#111111", relief="flat"
        )
        for cls_name in sorted(ENTITY_TEMPLATES.keys()):
            self.ent_palette.insert("end", cls_name)
        self.ent_palette.selection_set(0)
        self.ent_palette.pack(fill="x", pady=(2, 4))
        if on_add_entity is not None:
            btn_add_ent = ttk.Button(self, text="+ Place Entity At Camera", command=on_add_entity)
            btn_add_ent.pack(fill="x", pady=(0, 6))
            attach_tooltip(btn_add_ent, "Place the selected CoD3 entity (spawn, flag, light, vehicle) in front of the camera.")

        hdr = ttk.Frame(self)
        hdr.pack(fill="x", pady=(2, 2))
        ttk.Label(hdr, text="Scene Outliner", style="Header.TLabel").pack(side="left")
        flt = ttk.Combobox(hdr, textvariable=self.var_kind_filter, values=("All", "Forge", "Brushes", "Entities"), state="readonly", width=9)
        flt.pack(side="right")
        flt.bind("<<ComboboxSelected>>", lambda _e: self._last_rmap and self.refresh(self._last_rmap))

        self.outliner = ttk.Treeview(self, columns=("kind",), show="tree headings", selectmode="browse")
        self.outliner.heading("#0", text="Name / Class")
        self.outliner.heading("kind", text="Type")
        self.outliner.column("#0", width=155)
        self.outliner.column("kind", width=55)
        self.outliner.pack(fill="both", expand=True)
        self.outliner.bind("<<TreeviewSelect>>", self._handle_select)
        self.outliner.bind("<Double-1>", self._handle_double_click)
        attach_tooltip(self.outliner, "Click to select in 3D/2D. Double-click to fly camera directly to item.")

    def selected_entity_class(self) -> str:
        sel = self.ent_palette.curselection()
        return str(self.ent_palette.get(sel[0])) if sel else "spawn_dm"

    def _parse_sel_iid(self) -> Optional[tuple]:
        sel = self.outliner.selection()
        if not sel:
            return None
        kind_tag, raw_id = sel[0].split(":", 1)
        kind = "forge" if kind_tag == "f" else ("brush" if kind_tag == "b" else "entity")
        return kind, int(raw_id)

    def _handle_select(self, _evt=None) -> None:
        parsed = self._parse_sel_iid()
        if parsed is not None:
            self._on_select(*parsed)

    def _handle_double_click(self, _evt=None) -> None:
        parsed = self._parse_sel_iid()
        if parsed is not None and self._on_focus is not None:
            self._on_focus(*parsed)

    def refresh(self, rmap: RadiantMap) -> None:
        self._last_rmap = rmap
        flt = self.var_kind_filter.get()
        self.outliner.delete(*self.outliner.get_children())
        if flt in ("All", "Forge"):
            for fobj in rmap.forge_objects:
                spec = PALETTE_BY_ID.get(fobj.palette_id)
                self.outliner.insert("", "end", iid=f"f:{fobj.object_id}", text=spec.display_name if spec else fobj.palette_id, values=("forge",))
        if flt in ("All", "Brushes"):
            for b in rmap.brushes:
                self.outliner.insert("", "end", iid=f"b:{b.brush_id}", text=b.name, values=("brush",))
        if flt in ("All", "Entities"):
            for e in rmap.entities:
                self.outliner.insert("", "end", iid=f"e:{e.entity_id}", text=e.classname, values=("entity",))


class MapInspectorPanel(ttk.Frame):
    """User-friendly Right Inspector with clickable Quick Transform nudges, Forge Options, and Raw/CSG tabs."""

    def __init__(
        self,
        master: tk.Misc,
        on_apply_forge: Callable[[], None],
        on_apply_raw: Callable[[], None],
        on_quick_action: Optional[Callable[[str], None]] = None,
    ) -> None:
        super().__init__(master, padding=6)
        self.var_sel_info = tk.StringVar(value="Nothing selected — click in 3D/2D or Outliner")
        self._quick = on_quick_action

        # Raw variables
        self.var_class = tk.StringVar()
        self.var_origin = tk.StringVar()
        self.var_angles = tk.StringVar()
        self.var_material = tk.StringVar()
        self.var_kv = tk.StringVar()

        # Forge variables
        self.var_physics = tk.StringVar(value="normal")
        self.var_respawn = tk.IntVar(value=30)
        self.var_place_start = tk.BooleanVar(value=True)
        self.var_min = tk.IntVar(value=0)
        self.var_max = tk.IntVar(value=16)
        self.var_team = tk.StringVar(value="neutral")
        self.var_sym = tk.StringVar(value="both")
        self.var_channel = tk.IntVar(value=1)
        self.var_gametypes = tk.StringVar(value="dm tdm dom ctf hq war")

        ttk.Label(self, textvariable=self.var_sel_info, style="Header.TLabel", wraplength=240).pack(anchor="w", pady=(0, 4))

        # Quick visual transform & action buttons so beginners never have to type raw XYZ strings
        nudge_box = ttk.LabelFrame(self, text="Quick Move & Rotate", padding=5)
        nudge_box.pack(fill="x", pady=(0, 6))
        grid_actions = (
            (("-X", "nudge_-x", "Move Left along -X by 1 Grid step"),
             ("+X", "nudge_+x", "Move Right along +X by 1 Grid step"),
             ("-Y", "nudge_-y", "Move Back along -Y by 1 Grid step"),
             ("+Y", "nudge_+y", "Move Forward along +Y by 1 Grid step")),
            (("Down", "nudge_-z", "Move Down along -Z by 1 Grid step"),
             ("Up", "nudge_+z", "Move Up along +Z by 1 Grid step"),
             ("Rot -45", "rot_-45", "Rotate Yaw -45 degrees"),
             ("Rot +45", "rot_+45", "Rotate Yaw +45 degrees")),
            (("Floor [V]", "drop_floor", "Snap object cleanly down to the floor/brush below"),
             ("Upright [U]", "upright", "Level Pitch & Roll to 0"),
             ("Dup [C]", "duplicate", "Duplicate selected brush or Forge object"),
             ("Focus", "focus", "Fly 3D camera directly to this selection")),
        )
        for r_idx, row in enumerate(grid_actions):
            rf = ttk.Frame(nudge_box)
            rf.pack(fill="x", pady=1)
            for label, cmd_id, tip in row:
                b = ttk.Button(rf, text=label, width=7, command=lambda cid=cmd_id: self._emit_quick(cid))
                b.pack(side="left", expand=True, fill="x", padx=1)
                attach_tooltip(b, tip)

        tabs = ttk.Notebook(self)
        tabs.pack(fill="both", expand=True)

        tab_forge = ttk.Frame(insp_tabs := tabs, padding=8)
        tab_raw = ttk.Frame(insp_tabs, padding=8)
        insp_tabs.add(tab_forge, text="Forge Options")
        insp_tabs.add(tab_raw, text="Raw / CSG")

        for lbl, tip, wfn in (
            ("Physics Mode:", "Normal falls under gravity; Fixed stays frozen; Phased clips cleanly.", lambda p: ttk.Combobox(p, textvariable=self.var_physics, values=PHYSICS_MODES, state="readonly")),
            ("Respawn Time (s):", "Seconds before destroyed/picked-up items respawn (60 Hz accurate).", lambda p: ttk.Entry(p, textvariable=self.var_respawn)),
            ("Run-Time Min:", "Minimum count forced into match budget.", lambda p: ttk.Entry(p, textvariable=self.var_min)),
            ("Run-Time Max:", "Maximum count allowed active simultaneously.", lambda p: ttk.Entry(p, textvariable=self.var_max)),
            ("Team Ownership:", "Assign spawn/flag/turret team affinity.", lambda p: ttk.Combobox(p, textvariable=self.var_team, values=TEAM_MODES, state="readonly")),
            ("Symmetry Flag:", "Control Symmetrical vs Asymmetrical round filtering.", lambda p: ttk.Combobox(p, textvariable=self.var_sym, values=SYMMETRY_MODES, state="readonly")),
            ("Teleporter Channel:", "Match Channel 1..15 to link Teleporter Sender & Receiver.", lambda p: ttk.Entry(p, textvariable=self.var_channel)),
            ("Gametypes:", "Space-separated: dm tdm dom ctf hq war.", lambda p: ttk.Entry(p, textvariable=self.var_gametypes)),
        ):
            ttk.Label(tab_forge, text=lbl).pack(anchor="w", pady=(3, 1))
            w = wfn(tab_forge)
            w.pack(fill="x")
            attach_tooltip(w, tip)
        ttk.Checkbutton(tab_forge, text="Place At Start", variable=self.var_place_start).pack(anchor="w", pady=5)
        ttk.Button(tab_forge, text="Apply Forge Options", style="Accent.TButton", command=on_apply_forge).pack(fill="x", pady=4)

        # CSG Brush Quick Sizing inside Raw/CSG tab
        sz_frame = ttk.LabelFrame(tab_raw, text="Resize Brush Box", padding=4)
        sz_frame.pack(fill="x", pady=(0, 6))
        for axis_lbl, minus_cmd, plus_cmd in (
            ("Width (X):", "grow_x_-", "grow_x_+"),
            ("Depth (Y):", "grow_y_-", "grow_y_+"),
            ("Height (Z):", "grow_z_-", "grow_z_+"),
        ):
            sr = ttk.Frame(sz_frame)
            sr.pack(fill="x", pady=1)
            ttk.Label(sr, text=axis_lbl, width=10).pack(side="left")
            ttk.Button(sr, text="-32", width=4, command=lambda c=minus_cmd: self._emit_quick(c)).pack(side="left", padx=2)
            ttk.Button(sr, text="+32", width=4, command=lambda c=plus_cmd: self._emit_quick(c)).pack(side="left", padx=2)

        mat_presets = (
            "forge_concrete_mat",
            "forge_metal_mat",
            "forge_wood_mat",
            "forge_sandbag_mat",
            "floor_mat",
            "wall_mat",
        )
        for lbl, var in (
            ("Class / Name:", self.var_class),
            ("Origin / Bounds Min:", self.var_origin),
            ("Angles / Bounds Max:", self.var_angles),
        ):
            ttk.Label(tab_raw, text=lbl).pack(anchor="w", pady=(3, 1))
            ttk.Entry(tab_raw, textvariable=var, width=26).pack(fill="x")
        ttk.Label(tab_raw, text="Material (type or pick):").pack(anchor="w", pady=(3, 1))
        cb_mat = ttk.Combobox(tab_raw, textvariable=self.var_material, values=mat_presets, width=24)
        cb_mat.pack(fill="x")
        attach_tooltip(cb_mat, "Choose wood, concrete, metal, sandbag, or type your own GDT material.")
        ttk.Label(tab_raw, text="Key/Value JSON:").pack(anchor="w", pady=(3, 1))
        ttk.Entry(tab_raw, textvariable=self.var_kv, width=26).pack(fill="x")
        ttk.Button(tab_raw, text="Apply Properties", style="Accent.TButton", command=on_apply_raw).pack(fill="x", pady=8)

    def _emit_quick(self, action_id: str) -> None:
        if self._quick is not None:
            self._quick(action_id)

    def sync_from_selection(self, rmap: RadiantMap, forge: ForgeSession, sel_kind: Optional[str], sel_id: Optional[int]) -> None:
        if sel_kind == "forge":
            fobj = forge.get_object(sel_id)
            if fobj is not None:
                spec = fobj.palette_spec()
                self.var_sel_info.set(f"Forge #{fobj.object_id}: {spec.display_name if spec else fobj.palette_id}")
                self.var_class.set(fobj.palette_id)
                self.var_origin.set(" ".join(f"{x:.1f}" for x in fobj.origin))
                self.var_angles.set(" ".join(f"{x:.1f}" for x in fobj.angles))
                self.var_material.set("")
                self.var_kv.set(json.dumps(fobj.kv_overrides))
                self.var_physics.set(fobj.physics_mode)
                self.var_respawn.set(fobj.respawn_time)
                self.var_place_start.set(fobj.place_at_start)
                self.var_min.set(fobj.run_time_min)
                self.var_max.set(fobj.run_time_max)
                self.var_team.set(fobj.team)
                self.var_sym.set(fobj.symmetrical)
                self.var_channel.set(fobj.channel)
                self.var_gametypes.set(" ".join(fobj.gametypes))
                return
        elif sel_kind == "brush":
            b = next((x for x in rmap.brushes if x.brush_id == sel_id), None)
            if b is not None:
                self.var_sel_info.set(f"Brush #{b.brush_id}: {b.name}")
                self.var_class.set(b.name)
                if b.bounds:
                    self.var_origin.set(" ".join(f"{x:.1f}" for x in b.bounds[0]))
                    self.var_angles.set(" ".join(f"{x:.1f}" for x in b.bounds[1]))
                else:
                    self.var_origin.set("convex_planes")
                    self.var_angles.set(f"{len(b.planes)} planes")
                self.var_material.set(b.material)
                self.var_kv.set("{}")
                return
        elif sel_kind == "entity":
            e = next((x for x in rmap.entities if x.entity_id == sel_id), None)
            if e is not None:
                self.var_sel_info.set(f"Entity #{e.entity_id}: {e.classname}")
                self.var_class.set(e.classname)
                self.var_origin.set(" ".join(f"{x:.1f}" for x in e.origin))
                self.var_angles.set(" ".join(f"{x:.1f}" for x in e.angles))
                self.var_material.set("")
                self.var_kv.set(json.dumps(e.kv))
                return
        self.var_sel_info.set("Nothing selected — click in 3D/2D or Outliner")

    def apply_forge_to_selected(self, forge: ForgeSession, sel_id: Optional[int]) -> bool:
        fobj = forge.get_object(sel_id)
        if fobj is None:
            return False
        fobj.physics_mode = self.var_physics.get()
        fobj.respawn_time = max(0, min(600, int(self.var_respawn.get())))
        fobj.place_at_start = bool(self.var_place_start.get())
        fobj.run_time_min = max(0, int(self.var_min.get()))
        fobj.run_time_max = max(fobj.run_time_min, int(self.var_max.get()))
        fobj.team = self.var_team.get()
        fobj.symmetrical = self.var_sym.get()
        fobj.channel = max(0, min(15, int(self.var_channel.get())))
        gts = [g for g in self.var_gametypes.get().lower().split() if g in SUPPORTED_MP_GAMETYPES]
        if gts:
            fobj.gametypes = gts
        return True
