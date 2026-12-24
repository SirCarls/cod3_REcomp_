# CoD3 Mod Tools — OOP Architecture & Claude Review Guide

This document explains the clean object-oriented structure of `tools/cod3_modtools/` so Claude and any contributor can read, extend, or integrate runtime hooks without touching existing setup-tool or recomp files.

## Safety & Ownership Boundary

- **Zero Harm to Existing Tools:** Nothing under `COD_3_WAW_Setup-tool/`, `tools/cod_convert/`, `tools/x360_family/`, `engine/`, or `ngl_vk/` is altered.
- **Staged C++ Hooks Only:** All C++ runtime code and patch proposals stay inside `tools/cod3_modtools/staged_recomp/` until Claude reviews and merges them.
- **Strictly Read-Only Stock Maps:** When starting a variant from a stock map (`mp_merv`, `ederdam`, etc.), built `.cod` archives inside `<game_dir>/{mp,sp}/...` and `<game_dir>/assets/{mp,sp}/...` are read-only sources. Modified levels always save under a **distinct separate map ID** (`<new_map_id>.cod`, `mp/dlmaps.txt`, `sp/custom_levels.json`, `overrides/<new_map_id>.ents`, `forge_layout.json`).
- **Portability (`docs/PORTABLE.md`):** Projects, GDTs, caches, and build artifacts stay inside `work/cod3_modtools/` (or `--workspace`). No Windows/Linux path hard-coding.

---

## Package & Class Map

### 1. Project & Path Safety (`tools/cod3_modtools/`)
- `ModWorkspacePaths` (`paths.py`): Portable workspace locator (`repo_root`, `workspace_root`, `mod_dir()`, `radiant_vk_binary`) with `safe_relpath()` and `resolve_under()` blocking path traversal.
- `ModProject` (`project.py`): Project manifest (`project.json`), merged GDT loader, portability/Win+Linux/1–4P split-screen/FPS-independence validation (`validate()`).
- `GdtAsset`, `GdtDatabase` (`gdt.py`): BO3-style GDT v1 text asset manager covering 11 CoD3 types (`weapon`, `vehicle`, `lochit`, `interaction`, `ximage`, `material`, `xmodel`, `soundbank`, `stringtable`, `scene`, `script`).

### 2. Halo 3-Style Forge Domain & Physics (`tools/cod3_modtools/forge/`)
- `Transform3D`, `ForgePlacementRules`, `ForgeObject` (`models.py`): Encapsulates world origin/Euler angles, gravity/physics mode (`normal`, `fixed`, `phased`), respawn timers, min/max runtime counts, symmetry, team ownership, gametypes, teleporter channels, and AABB bounds.
- `ForgeRaycaster`, `ForgePhysicsSolver`, `ForgeBudgetCalculator`, `ray_intersect_aabb` (`physics.py`): Single-responsibility OOP helpers for Monitor crosshair ray picking, `-Z` floor drop raycasts, flush axis magnet snapping, `$2500` budget points, 512 entity caps, 32 lights, 12 vehicles, and 64 triggers.
- `ForgeSession` (`engine.py`): Coordinates Monitor carry beam (`adjust_carry_distance`), `drop_selected_now`, `reset_selected_upright`, `pick_brush_under_ray`, `0.2x` precision scale, angle snapping, palette spawning, cloning, and delete-all-of-type.
- `ForgePaletteItem`, `ForgeBrushBox`, `ForgeBudgetLimits`, `ForgeBudgetReport` (`palette.py`): Categorized Forge catalog (`Structures` including `bunker_box`, `watchtower`, `platform_4x4`; `Weapons`, `Vehicles`, `Spawns & Objectives`, `Gadgets & FX`).
- `generate_forge_c3s` (`scriptgen.py`): Compiles teleporters, man-cannons (`launch_player`), kill/safe zones (`damage_player`), item respawn delays, and split-screen (`player_index` 0..3) rules into fixed-60Hz `.c3s` scripts.

### 3. Blank Maps & Base-Map Variants (`tools/cod3_modtools/maps/`)
- `BaseMapSource`, `StockMapCatalog` (`catalog.py`): Lists built-in blank canvases (`blank_mp`, `blank_sp`), curated CoD3 stock reference IDs (`mp_merv`, `ederdam`, `chambois`, etc. — metadata only), and discovers read-only `.cod` maps from extracted CoD3 disc/built/DLC folders (`mp/`, `sp/`, `assets/mp/`, `assets/sp/`, `userdata/addons/`, `userdata/.../00000002/`).
- `CodArchiveSceneExtractor` (`variant_builder.py`): Reads stock `.cod` KAPF/APKF archives (plus sibling `zn*.cod` zone archives) read-only, extracting `SCNB` entities (`classname`, `origin`, `angles`, KV tags), `MESH` bounding spheres (`0x20` `>4f`), `CFGS` config key counts, and world bounds.
- `MapBuilderFactory` (`variant_builder.py`): Pure factory constructing standalone blank maps (`build_blank_map`) or forked separate variants (`build_variant_from_base`, rejecting same-ID overwrites of `base_map_id`).
- `MapVariantService` (`variant_builder.py`): End-to-end service for `create_blank_project`, `create_variant_project`, and `save_as_separate_map(..., build_playable=True, install_game_dir=...)`.

### 4. Asset Compilers, CSG Tools & Linker (`tools/cod3_modtools/compilers/`)
- `RadiantMap` (`map_format.py`): Stores brushes, entities, `forge_objects`, `base_map`, and `mode` (`mp`/`sp`); serializes `.c3map` JSON, parses/exports classic `.map`, and compiles CSG + Forge prefabs into triangle surfaces (`compile_map_geometry`).
- `BrushFactory`, `BrushCsgOperations`, `MapAuditReport`, `MapPlayabilityAuditor` (`csg_tools.py`): OOP Radiant primitives (`make_box`, `make_wedge_ramp`, `make_cylinder_prism`, `make_staircase`), CSG transformations (`hollow_brush`, `carve_subtract`, `resize_brush`, `rotate_brush_z90`), and pre-compile playability auditing (SP `info_player_start`, MP gametype spawns/flags, teleporter pairing, budgets).
- Format builders: `cfgs.py`, `nslb_builder.py`, `tex_builder.py`, `mesh_builder.py`, `strt.py`, `scnb.py`.
- `link_project` (`linker.py`): Emits KAPF 2.06 `<map>.cod`, `overrides/<map>.ents`, `<map>.c3world`, `forge_layout.json` (`cod3_forge_layout_v1`), `scripts/*.c3sir`, `mp/dlmaps.txt` (with `Variant (<base_map>)`), `sp/custom_levels.json`, `sounds/*.wbk`, `mod.json`, and updates `userdata/mods_active.json` automatically on deploy.

### 5. Modular Radiant & Forge GUI (`tools/cod3_modtools/gui/`)
- `RadiantDocumentController`, `Camera3D`, `MapEditHistory` (`editor_controller.py`): Toolkit-agnostic MVC document controller owning `.c3map` state, undo/redo, CSG tools, 2D corner brush resizing, 3D ray picking, Halo 3 Forge Monitor controls, auto-paired Teleporters (`spawn_teleporter_pair`), and Symmetry Mirroring (`mirror_selected_symmetry`).
- `LauncherWindow` (`launcher_gui.py`): Guided workflow entry window (`1. Create Blank/Variant -> 2. Double-click map -> 3. Build & Deploy`) with hover tooltips (`attach_tooltip`), `+ Blank / Variant Map...` (auto-opening Halo 3 Forge), `+ New Mod`, Halo 3 Forge, CoD3 Radiant, APE, Vulkan Viewport, Validate, Build/Deploy, and `[F1]` Quick Guide.
- `RadiantWindow` (`radiant_gui.py`): Thin UI shell delegating cleanly to `RadiantDocumentController`, with Top Menu Bar (`File`, `Edit`, `Radiant CSG`, `Halo 3 Forge`, `Build & Play`, `Help`), compact grouped toolbars, live Status/Coordinates Bar (silent `[Ctrl+S]`), typing-safe hotkeys (`[Y]` Mirror, `+ Tele Pair`, Arrows look), `Audit`, `Deploy...`, and `Save As Separate Map...`:
  - `OrthoPane`, `Viewport3DCanvas` (`viewport3d.py`): 3D perspective/Monitor canvas with `Z=0` perspective ground grid, material-tinted faces (`_material_rgb`), XYZ + facing-arrow selection gizmos, gametype filter, color-coded `[N]`/`[F]`/`[P]` physics badges, tractor beam distance HUD, and 2D `XY`/`XZ`/`YZ` orthographic panes with draggable corner resize grips.
  - `ForgePalettePanel`, `OutlinerPanel`, `MapInspectorPanel` (`forge_panels.py`): Searchable Forge palette (`filter_palette_items`, `describe_palette_item`) with item preview cards, filterable Outliner (double-click to focus camera), and Inspector with clickable X/Y/Z nudge, rotation, floor-drop, upright, duplicate, material preset dropdown, and brush resize buttons.
  - `NewForgeMapDialog`, `SaveAsMapDialog`, `HelpControlsDialog`, `ForgeBudgetDialog` (`map_dialogs.py`): Live ID validation (`validate_map_id`), Blank Starter Arena preset, MP mode presets, base-map variants (`mp_merv`/`ederdam`), Save As separate playable map, Halo 3 Forge resource budget breakdown modal, and `[F1]` Controls modal.
- `ApeWindow` (`ape_gui.py`), `theme.py`: Dark Radiant APE 356-key weapon/asset editor + shared `ToolTip` / `attach_tooltip` and ttk dark styles.

### 6. Staged C++23 Runtime & Vulkan Viewport (`staged_recomp/`, `radiant_vk/`)
- `staged_recomp/`:
  - `mod_manifest.{h,cpp}`: Parses & path-validates `mod.json` including `playable_map_id`, `base_map`, `is_map_variant`, `map_mode`, `sp_levels`, `forge_objects_count`.
  - `mod_loader.{h,cpp}`: `ScanInstalledMods`, `ResolveOverlayFile`, `CollectCustomMaps`, `CollectSpCustomLevels`, and `FindPlayableMapVariant(map_id, game_root)` resolving overlay `.cod`/`.ents`/`.c3world`/`forge_layout.json` alongside read-only stock `base_cod_path`.
  - `mod_script_vm.{h,cpp}`: Fixed 60 Hz (`1/60s` accumulator) `.c3sir` VM isolated across `players[0..3]`.
  - `forge_session.{h,cpp}`: In-game Halo 3 Forge runtime supporting `AdjustCarryDistance`, `ResetSelectedUpright`, `LoadFromLayoutJson` / `LoadFromVariantDir`, `SaveVariantPackage`, fixed 60 Hz Monitor flight, respawn timers, and `.ents` export.
  - `f2_mods_tab.{h,cpp}`: `F2 > Mods` UI controller behind `ModsUiDrawer`.
  - `patches/0001..0003`: Non-applied patch briefs showing exact recomp/c3w hook sites for Claude.
- `radiant_vk/`: Optional standalone C++/Vulkan `.c3map` wireframe renderer.

---

## Separating Base Map vs Playable Variant Flow

```text
  Stock Game Folder (read-only)          Project Source (work/cod3_modtools/mods/<new_id>/)          Playable Output / Deploy (userdata/addons/<new_id>/)
  -----------------------------          --------------------------------------------------          ----------------------------------------------------
  mp/mp_merv/mp_merv.cod          --->   map_source/<new_id>.c3map (base_map="mp_merv")      --->    <new_id>.cod + forge_layout.json + mp/dlmaps.txt ("Variant (mp_merv)")
  mp/ederdam/ederdam.cod          --->   map_source/<new_id>.c3map (base_map="ederdam")      --->    <new_id>.cod + forge_layout.json + dlmaps.txt / custom_levels.json
  (none — blank forge canvas)     --->   map_source/<new_id>.c3map (base_map="")             --->    <new_id>.cod + forge_layout.json + overrides/<new_id>.ents + .c3world
```
