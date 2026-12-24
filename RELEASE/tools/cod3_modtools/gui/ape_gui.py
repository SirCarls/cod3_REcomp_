"""CoD3 Asset Property Editor (APE): BO3-style GDT browser, 356-key CFGS editor & previewer."""
from __future__ import annotations

import tkinter as tk
from pathlib import Path
from tkinter import filedialog, messagebox, simpledialog, ttk
from typing import Any, Dict, Optional

from ..compilers.cfgs import parse_cfgs
from ..compilers.mesh_builder import ModelGeometry, parse_obj
from ..compilers.tex_builder import read_image_rgba
from ..gdt import ASSET_TYPES, SCHEMA_DEFS, GdtAsset, GdtDatabase
from ..project import ModProject
from .theme import ACCENT, BG_DARK, BG_PANEL, FG_TEXT, VIEWPORT_BG, apply_dark_theme


class ApeWindow(tk.Toplevel):
    """Asset Property Editor window bound to a CoD3 mod project's GDT database."""

    def __init__(self, master: Optional[tk.Misc], project: ModProject) -> None:
        super().__init__(master)
        self.project = project
        self.gdt_path = project.root / project.gdt_files[0]
        self.db = GdtDatabase.load(self.gdt_path) if self.gdt_path.is_file() else GdtDatabase(project.mod_id)
        self.current_asset: Optional[GdtAsset] = None
        self.field_vars: Dict[str, tk.StringVar] = {}

        self.title(f"CoD3 APE — {project.display_name} ({self.gdt_path.name})")
        self.geometry("1120x700")
        apply_dark_theme(self)

        self.var_search = tk.StringVar()
        self.var_type_filter = tk.StringVar(value="all")
        self._build_ui()
        self.refresh_tree()

    def _build_ui(self) -> None:
        bar = ttk.Frame(self, padding=(10, 6))
        bar.pack(fill="x")
        ttk.Button(bar, text="+ New Asset", style="Accent.TButton", command=self.on_new_asset).pack(side="left")
        ttk.Button(bar, text="Import .cfgstrb...", command=self.on_import_cfgs).pack(side="left", padx=4)
        ttk.Button(bar, text="Sync SP -> MP Keys", command=self.on_sync_mp).pack(side="left", padx=4)
        ttk.Button(bar, text="Validate GDT", command=self.on_validate).pack(side="left", padx=4)
        ttk.Button(bar, text="Save GDT", style="Accent.TButton", command=self.on_save).pack(side="right")

        main = ttk.PanedWindow(self, orient="horizontal")
        main.pack(fill="both", expand=True, padx=10, pady=6)

        # Left browser pane
        left = ttk.Frame(main, padding=6)
        flt = ttk.Frame(left)
        flt.pack(fill="x", pady=(0, 6))
        ttk.Entry(flt, textvariable=self.var_search).pack(side="left", fill="x", expand=True)
        self.var_search.trace_add("write", lambda *_: self.refresh_tree())
        cb = ttk.Combobox(flt, textvariable=self.var_type_filter, values=("all",) + ASSET_TYPES, state="readonly", width=13)
        cb.pack(side="left", padx=(6, 0))
        cb.bind("<<ComboboxSelected>>", lambda *_: self.refresh_tree())

        self.tree = ttk.Treeview(left, columns=("type",), show="tree headings", selectmode="browse")
        self.tree.heading("#0", text="Asset Name")
        self.tree.heading("type", text="Type")
        self.tree.column("#0", width=210)
        self.tree.column("type", width=85)
        self.tree.pack(fill="both", expand=True)
        self.tree.bind("<<TreeviewSelect>>", self._on_select_asset)
        main.add(left, weight=1)

        # Right inspector + preview split
        right_split = ttk.PanedWindow(main, orient="vertical")
        main.add(right_split, weight=3)

        self.prop_notebook = ttk.Notebook(right_split)
        right_split.add(self.prop_notebook, weight=3)

        prev_frame = ttk.LabelFrame(right_split, text="Asset Preview", padding=4)
        self.preview_canvas = tk.Canvas(prev_frame, height=190, bg=VIEWPORT_BG, highlightthickness=0)
        self.preview_canvas.pack(fill="both", expand=True)
        right_split.add(prev_frame, weight=1)

    def refresh_tree(self) -> None:
        self.tree.delete(*self.tree.get_children())
        tf = self.var_type_filter.get()
        items = self.db.search(self.var_search.get(), None if tf == "all" else tf)
        for a in items:
            self.tree.insert("", "end", iid=a.name.lower(), text=a.name, values=(a.asset_type,))

    def _on_select_asset(self, _evt=None) -> None:
        self._commit_current_fields()
        sel = self.tree.selection()
        if not sel:
            return
        self.current_asset = self.db.get(sel[0])
        self._rebuild_inspector()
        self._render_preview()

    def _commit_current_fields(self) -> None:
        if self.current_asset is None:
            return
        schema = SCHEMA_DEFS.get(self.current_asset.asset_type, {}).get("groups", {})
        type_map: Dict[str, str] = {}
        for grp in schema.values():
            for k, meta in grp.items():
                type_map[k] = str(meta.get("type", "str"))
        for key, var in self.field_vars.items():
            raw = var.get()
            t = type_map.get(key, "str")
            if t == "int":
                try:
                    self.current_asset.properties[key] = int(float(raw))
                except ValueError:
                    self.current_asset.properties[key] = raw
            elif t == "float":
                try:
                    self.current_asset.properties[key] = float(raw)
                except ValueError:
                    self.current_asset.properties[key] = raw
            elif t == "bool":
                self.current_asset.properties[key] = raw.strip().lower() in ("1", "true", "yes", "on")
            else:
                self.current_asset.properties[key] = raw

    def _rebuild_inspector(self) -> None:
        for tab in self.prop_notebook.tabs():
            self.prop_notebook.forget(tab)
        self.field_vars.clear()
        asset = self.current_asset
        if asset is None:
            return

        groups = SCHEMA_DEFS.get(asset.asset_type, {}).get("groups", {})
        shown_keys: set[str] = set()
        for grp_name, fields in groups.items():
            tab = ttk.Frame(self.prop_notebook, padding=10)
            self.prop_notebook.add(tab, text=grp_name)
            for r, (key, meta) in enumerate(fields.items()):
                shown_keys.add(key)
                ttk.Label(tab, text=key).grid(row=r, column=0, sticky="w", padx=(0, 12), pady=3)
                var = tk.StringVar(value=str(asset.properties.get(key, meta.get("default", ""))))
                self.field_vars[key] = var
                if meta.get("type") == "enum":
                    w = ttk.Combobox(tab, textvariable=var, values=meta.get("choices", ()), width=36)
                else:
                    w = ttk.Entry(tab, textvariable=var, width=38)
                w.grid(row=r, column=1, sticky="ew", pady=3)
            tab.columnconfigure(1, weight=1)

        extra_keys = sorted(k for k in asset.properties.keys() if k not in shown_keys)
        if extra_keys or asset.asset_type == "weapon":
            tab = ttk.Frame(self.prop_notebook, padding=10)
            self.prop_notebook.add(tab, text=f"All/Extra Keys ({len(extra_keys)})")
            for r, key in enumerate(extra_keys[:40]):
                ttk.Label(tab, text=key).grid(row=r, column=0, sticky="w", padx=(0, 12), pady=2)
                var = tk.StringVar(value=str(asset.properties[key]))
                self.field_vars[key] = var
                ttk.Entry(tab, textvariable=var, width=38).grid(row=r, column=1, sticky="ew", pady=2)
            tab.columnconfigure(1, weight=1)

    def _render_preview(self) -> None:
        c = self.preview_canvas
        c.delete("all")
        asset = self.current_asset
        if asset is None:
            return
        w = max(240, c.winfo_width() or 600)
        h = max(140, c.winfo_height() or 180)
        c.create_text(14, 14, anchor="nw", fill=ACCENT, text=f"{asset.name} [{asset.asset_type}]")
        if asset.asset_type == "ximage":
            rel = asset.get_str("source_file")
            if rel and (self.project.root / rel).is_file():
                try:
                    iw, ih, rgba = read_image_rgba(self.project.root / rel)
                    c.create_text(14, 34, anchor="nw", fill=FG_TEXT, text=f"Resolution: {iw}x{ih} | Format: {asset.get_str('format')}")
                    step = max(1, min(iw, ih) // 32)
                    ox, oy, sz = 14, 56, 3
                    for y in range(0, min(ih, 32 * step), step):
                        for x in range(0, min(iw, 32 * step), step):
                            o = (y * iw + x) * 4
                            hx = f"#{rgba[o]:02x}{rgba[o+1]:02x}{rgba[o+2]:02x}"
                            c.create_rectangle(ox + (x // step) * sz, oy + (y // step) * sz, ox + (x // step + 1) * sz, oy + (y // step + 1) * sz, fill=hx, outline="")
                except Exception as exc:
                    c.create_text(14, 34, anchor="nw", fill="#FF7777", text=str(exc))
        elif asset.asset_type == "xmodel":
            rel = asset.get_str("source_file")
            if rel and rel.endswith(".obj") and (self.project.root / rel).is_file():
                try:
                    geom: ModelGeometry = parse_obj((self.project.root / rel).read_text(encoding="utf-8"), asset.name)
                    total_tris = sum(len(s.indices) // 3 for s in geom.surfaces)
                    c.create_text(14, 34, anchor="nw", fill=FG_TEXT, text=f"Surfaces: {len(geom.surfaces)} | Triangles: {total_tris}")
                    for s in geom.surfaces:
                        for i in range(0, len(s.indices), 3):
                            pts = []
                            for idx in s.indices[i:i + 3]:
                                px, py, pz = s.positions[idx]
                                sx = w * 0.55 + (px - py) * 1.4
                                sy = h * 0.65 - pz * 1.4 + (px + py) * 0.4
                                pts.extend((sx, sy))
                            c.create_polygon(pts, fill="", outline="#8FB3D9")
                except Exception as exc:
                    c.create_text(14, 34, anchor="nw", fill="#FF7777", text=str(exc))
        elif asset.asset_type == "weapon":
            summary = (
                f"Damage: {asset.get_str('damage')} (MP {asset.get_str('damageMP')}) | "
                f"FireTime: {asset.get_str('fireTime')}s | Clip: {asset.get_str('clipSize')} | "
                f"GunModel: {asset.get_str('gunModel')}"
            )
            c.create_text(14, 40, anchor="nw", fill=FG_TEXT, text=summary)

    def on_new_asset(self) -> None:
        atype = simpledialog.askstring("New Asset Type", f"Enter type ({', '.join(ASSET_TYPES)}):", parent=self, initialvalue="weapon")
        if not atype or atype not in ASSET_TYPES:
            return
        name = simpledialog.askstring("New Asset Name", "Enter unique asset name:", parent=self)
        if not name:
            return
        try:
            self.db.add_asset(name.strip(), atype)
            self.refresh_tree()
            self.tree.selection_set(name.strip().lower())
            self._on_select_asset()
        except Exception as exc:
            messagebox.showerror("Add Asset Error", str(exc), parent=self)

    def on_import_cfgs(self) -> None:
        chosen = filedialog.askopenfilename(title="Select CoD3 .cfgstrb binary file", filetypes=[("ConfigStringBank", "*.cfgstrb *.bin"), ("All", "*.*")], parent=self)
        if not chosen:
            return
        try:
            bank = parse_cfgs(Path(chosen).read_bytes())
            imported = 0
            for cf in bank.files:
                if ":" in cf.name:
                    prefix, aname = cf.name.split(":", 1)
                else:
                    prefix, aname = "WEAPONFILE", cf.name
                kind_map = {
                    "WEAPONFILE": "weapon",
                    "VEHICLEFILE": "vehicle",
                    "VEHICLEPHYSICSFILE": "vehicle",
                    "MPLOCDMGTABLE": "lochit",
                    "LOCDMGTABLE": "lochit",
                    "INTERACTIONFILE": "interaction",
                    "INTERACTSTATEFILE": "interaction",
                }
                atype = kind_map.get(prefix.upper(), "interaction")
                self.db.add_asset(aname, atype, properties=dict(cf.kv), notes=f"Imported from {cf.name}", overwrite=True)
                imported += 1
            self.refresh_tree()
            messagebox.showinfo("CFGS Imported", f"Imported {imported} entries from {Path(chosen).name}.", parent=self)
        except Exception as exc:
            messagebox.showerror("CFGS Import Error", str(exc), parent=self)

    def on_sync_mp(self) -> None:
        self._commit_current_fields()
        if self.current_asset is None:
            return
        n = self.current_asset.sync_mp_twins()
        self._rebuild_inspector()
        messagebox.showinfo("Synced MP Twins", f"Updated {n} MP twin key(s) on {self.current_asset.name}.", parent=self)

    def on_validate(self) -> None:
        self._commit_current_fields()
        issues = self.db.validate()
        if not issues:
            messagebox.showinfo("GDT Valid", "All GDT assets passed validation.", parent=self)
        else:
            messagebox.showwarning("GDT Validation Issues", "\n".join(issues[:20]), parent=self)

    def on_save(self) -> None:
        self._commit_current_fields()
        self.db.save(self.gdt_path)
        messagebox.showinfo("GDT Saved", f"Saved {len(self.db.assets)} assets to {self.gdt_path.name}.", parent=self)
