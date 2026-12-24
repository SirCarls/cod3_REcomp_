"""CLI and GUI entrypoint for Call of Duty 3 Mod Tools."""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path
from typing import Optional, Sequence

from . import TOOL_NAME, TOOL_VERSION
from .compilers.cfgs import parse_cfgs
from .compilers.linker import link_project
from .compilers.map_format import RadiantMap, export_quake_cod_map, parse_quake_cod_map
from .paths import ModWorkspacePaths
from .project import PROJECT_KINDS, ModProject, create_project
from .script_lang import compile_c3s_file


def main(argv: Optional[Sequence[str]] = None) -> int:
    parser = argparse.ArgumentParser(prog="cod3_modtools", description=f"{TOOL_NAME} v{TOOL_VERSION}")
    parser.add_argument("--workspace", type=Path, default=None, help="Custom portable mod workspace directory")
    sub = parser.add_subparsers(dest="cmd")

    sub.add_parser("launcher", help="Open CoD3 Mod Tools Launcher GUI (default)")

    p_rad = sub.add_parser("radiant", help="Open CoD3 Radiant Level & Scene Editor GUI")
    p_rad.add_argument("project", type=Path, help="Mod project directory")

    p_forge = sub.add_parser("forge", help="Open CoD3 Radiant directly in Halo 3 Forge Mode")
    p_forge.add_argument("project", type=Path, help="Mod project directory")

    p_fbud = sub.add_parser("forge-budget", help="Print Halo 3 Forge budget report for a .c3map")
    p_fbud.add_argument("c3map", type=Path, help="Path to .c3map file")

    p_ape = sub.add_parser("ape", help="Open CoD3 Asset Property Editor (APE) GUI")
    p_ape.add_argument("project", type=Path, help="Mod project directory")

    p_new = sub.add_parser("new", help="Create a new mod/map project")
    p_new.add_argument("mod_id", help="Folder / map ID")
    p_new.add_argument("--name", default="Custom CoD3 Mod", help="Display title")
    p_new.add_argument("--kind", choices=PROJECT_KINDS, default="mp_map")
    p_new.add_argument("--author", default="Modder")

    p_blank = sub.add_parser("new-blank", help="Create a clean blank Forge map project")
    p_blank.add_argument("map_id", help="Unique map ID")
    p_blank.add_argument("--name", default="Blank Forge Arena", help="Display title")
    p_blank.add_argument("--mode", choices=("mp", "sp"), default="mp")
    p_blank.add_argument("--author", default="Modder")

    p_var = sub.add_parser("new-variant", help="Start a separate map from an existing map (e.g. mp_merv or ederdam)")
    p_var.add_argument("new_map_id", help="Separate output map ID")
    p_var.add_argument("--base", required=True, help="Base map ID (e.g. mp_merv, ederdam)")
    p_var.add_argument("--name", required=True, help="Display title for separate variant")
    p_var.add_argument("--mode", choices=("mp", "sp"), default="mp")
    p_var.add_argument("--game-dir", type=Path, default=None, help="Optional game folder to inspect base .cod read-only")
    p_var.add_argument("--author", default="Modder")

    p_saveas = sub.add_parser("save-as", help="Save an existing project/map as a separate playable map")
    p_saveas.add_argument("project", type=Path, help="Source mod project directory")
    p_saveas.add_argument("new_map_id", help="New separate map ID")
    p_saveas.add_argument("--name", required=True, help="New map display title")
    p_saveas.add_argument("--build", action="store_true", help="Compile playable .cod/.ents/.wbk package right away")
    p_saveas.add_argument("--game-dir", type=Path, default=None, help="Optional game dir to deploy package")

    p_base = sub.add_parser("list-base-maps", help="List built-in templates and discovered read-only .cod base maps")
    p_base.add_argument("--game-dir", type=Path, default=None)

    p_val = sub.add_parser("validate", help="Validate project structure, platforms, and split-screen metadata")
    p_val.add_argument("project", type=Path)

    p_link = sub.add_parser("link", help="Compile and link a mod project into .cod / .wbk / .c3sir package")
    p_link.add_argument("project", type=Path)
    p_link.add_argument("--out", type=Path, default=None, help="Optional output package folder")

    p_cfgs = sub.add_parser("inspect-cfgs", help="Dump JSON contents of a CoD3 .cfgstrb bank")
    p_cfgs.add_argument("file", type=Path)

    p_c3s = sub.add_parser("compile-c3s", help="Compile a .c3s script into .c3sir")
    p_c3s.add_argument("src", type=Path)
    p_c3s.add_argument("--out", type=Path, default=None)

    p_map = sub.add_parser("convert-map", help="Convert classic .map <-> .c3map")
    p_map.add_argument("src", type=Path)
    p_map.add_argument("dst", type=Path)

    args = parser.parse_args(list(argv) if argv is not None else None)
    ws = ModWorkspacePaths(repo_root=ModWorkspacePaths.default().repo_root, workspace_root=args.workspace.resolve()) if args.workspace else ModWorkspacePaths.default()
    cmd = args.cmd or "launcher"

    if cmd == "launcher":
        from .gui.launcher_gui import launch_launcher
        return launch_launcher(workspace=ws)

    if cmd in ("radiant", "forge"):
        import tkinter as tk
        from .gui.radiant_gui import RadiantWindow
        proj = ModProject.load(args.project)
        root = tk.Tk()
        root.withdraw()
        win = RadiantWindow(root, proj, workspace=ws, start_in_forge=(cmd == "forge"))
        win.protocol("WM_DELETE_WINDOW", root.destroy)
        root.mainloop()
        return 0

    if cmd == "forge-budget":
        from .forge.engine import ForgeSession
        rmap = RadiantMap.load_c3map(args.c3map)
        fsess = ForgeSession()
        fsess.objects = rmap.forge_objects
        rep = fsess.compute_budget(extra_brush_count=len(rmap.brushes))
        print(json.dumps({
            "map": rmap.name,
            "total_points": rep.total_points,
            "max_points": rep.max_points,
            "entity_count": rep.entity_count,
            "light_count": rep.light_count,
            "vehicle_count": rep.vehicle_count,
            "trigger_count": rep.trigger_count,
            "over_budget": rep.over_budget,
            "warnings": rep.warnings,
        }, indent=2))
        return 0

    if cmd == "ape":
        import tkinter as tk
        from .gui.ape_gui import ApeWindow
        proj = ModProject.load(args.project)
        root = tk.Tk()
        root.withdraw()
        win = ApeWindow(root, proj)
        win.protocol("WM_DELETE_WINDOW", root.destroy)
        root.mainloop()
        return 0

    if cmd == "new":
        proj = create_project(ws, mod_id=args.mod_id, display_name=args.name, kind=args.kind, author=args.author)
        print(f"Created project {proj.mod_id} at {proj.root}")
        return 0

    if cmd == "new-blank":
        from .maps.variant_builder import MapVariantService
        proj = MapVariantService.create_blank_project(ws, map_id=args.map_id, display_name=args.name, mode=args.mode, author=args.author)
        print(f"Created blank Forge map {proj.mod_id} at {proj.root}")
        return 0

    if cmd == "new-variant":
        from .maps.variant_builder import MapVariantService
        proj = MapVariantService.create_variant_project(
            ws,
            new_map_id=args.new_map_id,
            display_name=args.name,
            base_map_id=args.base,
            mode=args.mode,
            game_dir=args.game_dir,
            author=args.author,
        )
        print(f"Created separate map variant {proj.mod_id} (base={args.base}) at {proj.root}")
        return 0

    if cmd == "save-as":
        from .maps.variant_builder import MapVariantService
        src_proj = ModProject.load(args.project)
        gdt = src_proj.load_merged_gdt()
        scenes = gdt.by_type("scene")
        src_map_path = (src_proj.root / scenes[0].get_str("source_map")) if scenes else (src_proj.root / "map_source" / f"{src_proj.mod_id}.c3map")
        rmap = RadiantMap.load_c3map(src_map_path)
        new_proj, rep = MapVariantService.save_as_separate_map(
            ws,
            src_proj,
            rmap,
            new_map_id=args.new_map_id,
            new_display_name=args.name,
            build_playable=bool(args.build),
            install_game_dir=args.game_dir,
        )
        print(json.dumps({
            "saved_map_id": new_proj.mod_id,
            "project_dir": str(new_proj.root),
            "base_map": rmap.base_map,
            "cod_path": str(rep.cod_path) if rep else None,
        }, indent=2))
        return 0

    if cmd == "list-base-maps":
        from .maps.catalog import StockMapCatalog
        items = StockMapCatalog.builtin_templates() + StockMapCatalog.discover_from_game_dir(args.game_dir)
        print(json.dumps([
            {"map_id": it.map_id, "mode": it.mode, "source_kind": it.source_kind, "display_name": it.display_name}
            for it in items
        ], indent=2))
        return 0

    if cmd == "validate":
        proj = ModProject.load(args.project)
        issues = proj.validate()
        if issues:
            for it in issues:
                print(f"ERROR: {it}")
            return 1
        print(f"OK: {proj.mod_id} passed validation")
        return 0

    if cmd == "link":
        proj = ModProject.load(args.project)
        rep = link_project(proj, output_root=args.out)
        print(json.dumps({
            "mod_id": rep.mod_id,
            "cod_path": str(rep.cod_path),
            "mp_compat_sha256": rep.mp_compat_sha256,
            "files_built": rep.files_built,
        }, indent=2))
        return 0

    if cmd == "inspect-cfgs":
        bank = parse_cfgs(args.file.read_bytes())
        print(json.dumps([{"name": f.name, "kv": f.kv} for f in bank.files], indent=2))
        return 0

    if cmd == "compile-c3s":
        ir = compile_c3s_file(args.src, out_path=args.out)
        if args.out is None:
            print(json.dumps(ir, indent=2))
        return 0

    if cmd == "convert-map":
        if args.src.suffix.lower() == ".map":
            rmap = parse_quake_cod_map(args.src.read_text(encoding="utf-8"), name=args.src.stem)
            rmap.save_c3map(args.dst)
        else:
            rmap = RadiantMap.load_c3map(args.src)
            args.dst.write_text(export_quake_cod_map(rmap), encoding="utf-8")
        print(f"Converted {args.src} -> {args.dst}")
        return 0

    return 2


if __name__ == "__main__":
    raise SystemExit(main())
