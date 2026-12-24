"""CoD3 Mod Tools Launcher (BO3 Mod Tools style): project manager, compiler/linker & tool hub."""
from __future__ import annotations

import json
import subprocess
import sys
import threading
import tkinter as tk
from pathlib import Path
from tkinter import filedialog, messagebox, scrolledtext, ttk
from typing import Optional

from .. import SUPPORTED_MP_GAMETYPES, TOOL_NAME, TOOL_VERSION
from ..compilers.linker import link_project
from ..paths import ModWorkspacePaths
from ..project import PROJECT_KINDS, ModProject, create_project, list_projects
from .ape_gui import ApeWindow
from .map_dialogs import HelpControlsDialog, NewForgeMapDialog
from .radiant_gui import RadiantWindow
from .theme import ACCENT, BG_DARK, BG_HEADER, BG_PANEL, FG_TEXT, apply_dark_theme, attach_tooltip


class NewProjectDialog(tk.Toplevel):
    """Modal wizard to create a new portable CoD3 mod, custom MP map, or SP level."""

    def __init__(self, master: tk.Misc, workspace: ModWorkspacePaths) -> None:
        super().__init__(master)
        self.title("Create New CoD3 Mod / Custom Map")
        self.configure(background=BG_PANEL)
        self.resizable(False, False)
        self.workspace = workspace
        self.created: Optional[ModProject] = None

        self.var_id = tk.StringVar(value="mp_my_arena")
        self.var_name = tk.StringVar(value="My Custom Arena")
        self.var_kind = tk.StringVar(value="mp_map")
        self.var_author = tk.StringVar(value="Modder")
        self.gt_vars = {gt: tk.BooleanVar(value=True) for gt in SUPPORTED_MP_GAMETYPES}

        frm = ttk.Frame(self, padding=14)
        frm.pack(fill="both", expand=True)
        for row_idx, (label, widget_fn) in enumerate((
            ("Project ID (folder/map name):", lambda p: ttk.Entry(p, textvariable=self.var_id, width=32)),
            ("Display Name:", lambda p: ttk.Entry(p, textvariable=self.var_name, width=32)),
            ("Project Kind:", lambda p: ttk.Combobox(p, textvariable=self.var_kind, values=PROJECT_KINDS, state="readonly", width=29)),
            ("Author:", lambda p: ttk.Entry(p, textvariable=self.var_author, width=32)),
        )):
            ttk.Label(frm, text=label).grid(row=row_idx, column=0, sticky="w", pady=4, padx=(0, 10))
            widget_fn(frm).grid(row=row_idx, column=1, sticky="ew", pady=4)

        gt_box = ttk.LabelFrame(frm, text="MP Gametypes", padding=8)
        gt_box.grid(row=4, column=0, columnspan=2, sticky="ew", pady=8)
        for idx, gt in enumerate(SUPPORTED_MP_GAMETYPES):
            ttk.Checkbutton(gt_box, text=gt.upper(), variable=self.gt_vars[gt]).grid(row=0, column=idx, padx=6)

        btns = ttk.Frame(frm)
        btns.grid(row=5, column=0, columnspan=2, sticky="e", pady=(8, 0))
        ttk.Button(btns, text="Cancel", command=self.destroy).pack(side="right", padx=(6, 0))
        ttk.Button(btns, text="Create Project", style="Accent.TButton", command=self._on_create).pack(side="right")

        self.transient(master)
        self.grab_set()

    def _on_create(self) -> None:
        gts = [gt for gt, var in self.gt_vars.items() if var.get()]
        try:
            self.created = create_project(
                self.workspace,
                mod_id=self.var_id.get().strip(),
                display_name=self.var_name.get().strip(),
                kind=self.var_kind.get(),
                author=self.var_author.get().strip(),
                gametypes=gts or ["dm", "tdm"],
            )
            self.destroy()
        except Exception as exc:
            messagebox.showerror("Create Project Error", str(exc), parent=self)


class LauncherWindow(tk.Tk):
    """Main BO3-style Launcher window coordinating CoD3 Radiant, APE, and cod3_linker."""

    def __init__(self, workspace: Optional[ModWorkspacePaths] = None) -> None:
        super().__init__()
        self.workspace = workspace or ModWorkspacePaths.default()
        self.workspace.ensure_dirs()
        self.title(f"{TOOL_NAME} v{TOOL_VERSION} — Launcher")
        self.geometry("1040x680")
        apply_dark_theme(self)

        self.projects: list[ModProject] = []
        self.selected_project: Optional[ModProject] = None
        self.var_game_dir = tk.StringVar(value=self._load_saved_game_dir())

        self._build_ui()
        self.refresh_projects()

    def _ui_state_path(self) -> Path:
        return self.workspace.workspace_root / "ui_state.json"

    def _load_saved_game_dir(self) -> str:
        p = self._ui_state_path()
        if p.is_file():
            try:
                data = json.loads(p.read_text(encoding="utf-8"))
                return str(data.get("game_dir", ""))
            except Exception:
                return ""
        return ""

    def _save_ui_state(self) -> None:
        try:
            self._ui_state_path().write_text(
                json.dumps({"game_dir": self.var_game_dir.get()}, indent=2) + "\n", encoding="utf-8"
            )
        except OSError:
            pass

    def _build_ui(self) -> None:
        hdr = ttk.Frame(self, style="Header.TFrame", padding=(12, 8))
        hdr.pack(fill="x")
        ttk.Label(hdr, text=f"{TOOL_NAME} Launcher", style="Header.TLabel").pack(side="left")
        ttk.Label(hdr, text=f"Workspace: {self.workspace.workspace_root}", style="Muted.TLabel").pack(side="right")

        guide_strip = ttk.Frame(self, padding=(12, 6))
        guide_strip.pack(fill="x")
        ttk.Label(
            guide_strip,
            text="Quick Workflow:   1. Create Blank Map or Variant (mp_merv / ederdam)   ->   2. Double-click map to edit in Halo 3 Forge / Radiant   ->   3. Build & Deploy to Game Folder!",
            style="Muted.TLabel",
        ).pack(side="left")

        top_bar = ttk.Frame(self, padding=(12, 6))
        top_bar.pack(fill="x")
        buttons = (
            ("+ Blank / Variant Map...", self.on_new_forge_map, "Start a Blank Forge canvas or modify mp_merv / ederdam safely.", True),
            ("+ New Mod", self.on_new_project, "Create a general CoD3 mod, SP level, or asset pack.", False),
            ("Refresh", self.refresh_projects, "Reload projects in workspace.", False),
        )
        for text, cmd, tip, accent in buttons:
            b = ttk.Button(top_bar, text=text, style="Accent.TButton" if accent else "TButton", command=cmd)
            b.pack(side="left", padx=(0, 5))
            attach_tooltip(b, tip)

        ttk.Separator(top_bar, orient="vertical").pack(side="left", fill="y", padx=6)
        edit_buttons = (
            ("Halo 3 Forge Mode", self.on_open_forge, "Open 3D Monitor mode with tractor beam, gravity drop, magnets & $2500 budget.", True),
            ("CoD3 Radiant (Quad)", self.on_open_radiant, "Open 4-pane 3D + XY/XZ/YZ CSG Brush & Entity editor.", False),
            ("APE Assets", self.on_open_ape, "Edit 356 weapon keys, textures, meshes, sounds & localized strings.", False),
            ("Vulkan 3D", self.on_open_vulkan_viewport, "Open optional external Vulkan wireframe viewport if built.", False),
        )
        for text, cmd, tip, accent in edit_buttons:
            b = ttk.Button(top_bar, text=text, style="Accent.TButton" if accent else "TButton", command=cmd)
            b.pack(side="left", padx=3)
            attach_tooltip(b, tip)

        ttk.Separator(top_bar, orient="vertical").pack(side="left", fill="y", padx=6)
        build_buttons = (
            ("Validate", self.on_validate, "Check paths, Win/Linux support, 1-4P split-screen, and GDT completeness.", False),
            ("Build (.cod)", self.on_build_link, "Compile & package into .cod / dlmaps.txt / forge_layout.json.", True),
            ("? Guide", lambda: HelpControlsDialog(self), "Show controls & Forge shortcuts [F1].", False),
        )
        for text, cmd, tip, accent in build_buttons:
            b = ttk.Button(top_bar, text=text, style="Accent.TButton" if accent else "TButton", command=cmd)
            b.pack(side="left", padx=3)
            attach_tooltip(b, tip)

        self.bind("<F1>", lambda _e: HelpControlsDialog(self))

        deploy_row = ttk.Frame(self, padding=(12, 2))
        deploy_row.pack(fill="x")
        ttk.Label(deploy_row, text="Optional Deploy Game Folder (userdata/addons & user_textures):").pack(side="left")
        ttk.Entry(deploy_row, textvariable=self.var_game_dir, width=48).pack(side="left", padx=8, fill="x", expand=True)
        ttk.Button(deploy_row, text="Browse...", command=self._browse_game_dir).pack(side="left", padx=4)
        ttk.Button(deploy_row, text="Deploy Package", command=lambda: self.on_build_link(deploy=True)).pack(side="left", padx=4)

        split = ttk.PanedWindow(self, orient="vertical")
        split.pack(fill="both", expand=True, padx=12, pady=8)

        list_frame = ttk.Frame(split, padding=4)
        cols = ("id", "kind", "display", "modes", "players", "platforms")
        self.tree = ttk.Treeview(list_frame, columns=cols, show="headings", selectmode="browse")
        for cid, title, width in (
            ("id", "Project ID", 170),
            ("kind", "Kind", 90),
            ("display", "Display Name", 230),
            ("modes", "Modes / Gametypes", 240),
            ("players", "Split-Screen", 100),
            ("platforms", "Platforms", 140),
        ):
            self.tree.heading(cid, text=title)
            self.tree.column(cid, width=width, anchor="w")
        self.tree.pack(fill="both", expand=True)
        self.tree.bind("<<TreeviewSelect>>", self._on_select)
        self.tree.bind("<Double-1>", lambda _e: self.on_open_forge())
        attach_tooltip(self.tree, "Select a project, or double-click any map row to launch Halo 3 Forge Mode immediately.")
        split.add(list_frame, weight=3)

        log_frame = ttk.LabelFrame(split, text="Linker / Validation Console", padding=6)
        self.log_text = scrolledtext.ScrolledText(
            log_frame, height=11, bg=BG_DARK, fg=FG_TEXT, insertbackground=ACCENT, relief="flat"
        )
        self.log_text.pack(fill="both", expand=True)
        split.add(log_frame, weight=2)

        self.log(f"{TOOL_NAME} {TOOL_VERSION} ready. Zero-harm standalone mode active (stock assets untouched).")

    def log(self, msg: str) -> None:
        self.log_text.insert("end", msg + "\n")
        self.log_text.see("end")

    def _browse_game_dir(self) -> None:
        chosen = filedialog.askdirectory(title="Select Built CoD3 Game Folder (optional)")
        if chosen:
            self.var_game_dir.set(chosen)
            self._save_ui_state()

    def refresh_projects(self) -> None:
        self.tree.delete(*self.tree.get_children())
        self.projects = list_projects(self.workspace)
        for p in self.projects:
            modes = ("SP " if p.supports_sp else "") + ("MP(" + ",".join(p.gametypes) + ")" if p.supports_mp else "")
            self.tree.insert("", "end", iid=p.mod_id, values=(
                p.mod_id,
                p.kind,
                p.display_name,
                modes,
                f"1-{p.max_local_players}P",
                "/".join(p.platforms),
            ))
        if self.projects:
            first_id = self.projects[0].mod_id
            self.tree.selection_set(first_id)
            self.selected_project = self.projects[0]

    def _on_select(self, _evt=None) -> None:
        sel = self.tree.selection()
        if not sel:
            self.selected_project = None
            return
        mid = sel[0]
        self.selected_project = next((p for p in self.projects if p.mod_id == mid), None)

    def _require_project(self) -> Optional[ModProject]:
        if self.selected_project is None:
            messagebox.showinfo("No Project Selected", "Create or select a mod project first.", parent=self)
            return None
        return self.selected_project

    def _select_created_project(self, proj: ModProject, label: str) -> None:
        self.log(f"{label} '{proj.mod_id}' in {proj.root}")
        self.refresh_projects()
        self.tree.selection_set(proj.mod_id)
        self._on_select()

    def on_new_project(self) -> None:
        dlg = NewProjectDialog(self, self.workspace)
        self.wait_window(dlg)
        if dlg.created is not None:
            self._select_created_project(dlg.created, f"Created new {dlg.created.kind} project")

    def on_new_forge_map(self) -> None:
        gd_str = self.var_game_dir.get().strip()
        gd = Path(gd_str).resolve() if gd_str else None
        dlg = NewForgeMapDialog(self, self.workspace, game_dir=gd)
        self.wait_window(dlg)
        if dlg.created is not None:
            self._select_created_project(dlg.created, "Created playable Forge/Radiant map")
            if getattr(dlg, "open_in_forge_immediately", False):
                self.on_open_forge()

    def on_open_radiant(self) -> None:
        proj = self._require_project()
        if proj is None:
            return
        RadiantWindow(
            self,
            project=proj,
            workspace=self.workspace,
            start_in_forge=False,
            on_saved_as=lambda p: self._select_created_project(p, "Saved separate map"),
        )

    def on_open_forge(self) -> None:
        proj = self._require_project()
        if proj is None:
            return
        RadiantWindow(
            self,
            project=proj,
            workspace=self.workspace,
            start_in_forge=True,
            on_saved_as=lambda p: self._select_created_project(p, "Saved separate map"),
        )

    def on_open_ape(self) -> None:
        proj = self._require_project()
        if proj is None:
            return
        ApeWindow(self, project=proj)

    def on_open_vulkan_viewport(self) -> None:
        proj = self._require_project()
        if proj is None:
            return
        vk_bin = self.workspace.radiant_vk_binary
        map_path = proj.root / "map_source" / f"{proj.mod_id}.c3map"
        if not vk_bin.is_file():
            messagebox.showinfo(
                "Vulkan 3D Viewport Not Built Yet",
                f"Optional native Vulkan viewport binary not found at:\n{vk_bin}\n\n"
                "Use the built-in 3D Radiant viewport directly, or build tools/cod3_modtools/radiant_vk with CMake.",
                parent=self,
            )
            return
        cmd = [str(vk_bin)]
        if map_path.is_file():
            cmd.append(str(map_path))
        subprocess.Popen(cmd, cwd=str(proj.root))
        self.log(f"Launched native Vulkan 3D viewport: {' '.join(cmd)}")

    def on_validate(self) -> None:
        proj = self._require_project()
        if proj is None:
            return
        issues = proj.validate()
        if not issues:
            self.log(f"[OK] Project '{proj.mod_id}' passed portability, Win+Linux, GDT, and 1-4P split-screen checks.")
        else:
            for item in issues:
                self.log(f"[ERROR] {item}")

    def on_build_link(self, deploy: bool = False) -> None:
        proj = self._require_project()
        if proj is None:
            return
        addons_dir = None
        utex_dir = None
        if deploy:
            gd = self.var_game_dir.get().strip()
            if not gd:
                messagebox.showwarning("Deploy Folder Needed", "Select a game folder first before deploying.", parent=self)
                return
            self._save_ui_state()
            gp = Path(gd).resolve()
            addons_dir = gp / "userdata" / "addons"
            utex_dir = gp / "userdata" / "user_textures"

        self.log(f"--- Linking '{proj.mod_id}' ---")

        def work() -> None:
            try:
                rep = link_project(proj, install_addons_dir=addons_dir, install_user_textures_dir=utex_dir)
                self.after(0, lambda: self.log(
                    f"[SUCCESS] Built {rep.cod_path.name} | tex={rep.textures_count} mat={rep.materials_count} "
                    f"models={rep.models_count} weapons={rep.weapons_count} waves={rep.waves_count} "
                    f"entities={rep.entities_count}\n  MP SHA-256: {rep.mp_compat_sha256}"
                    + (f"\n  Deployed to {addons_dir / proj.mod_id}" if addons_dir else "")
                ))
            except Exception as exc:
                self.after(0, lambda err=exc: self.log(f"[FAILED] {err}"))

        threading.Thread(target=work, daemon=True).start()


def launch_launcher(workspace: Optional[ModWorkspacePaths] = None) -> int:
    app = LauncherWindow(workspace=workspace)
    app.mainloop()
    return 0
