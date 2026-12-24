# Call of Duty 3 Mod Tools (`cod3_modtools`)

Modular OOP BO3-Radiant + Halo 3 Forge modding suite for **Call of Duty 3** (SP & MP, Linux & Windows, 1–4 split-screen players, FPS-independent).
See [ARCHITECTURE.md](ARCHITECTURE.md) for the full OOP class map and [staged_recomp/CLAUDE-REVIEW.md](staged_recomp/CLAUDE-REVIEW.md) for Claude's integration review notes.

## Safety & Isolation Model
- **Zero Harm to Existing Tools:** All code lives cleanly inside `tools/cod3_modtools/`. Existing setup-tool, decomp, converter, and recomp files remain untouched.
- **Portable Workspace (`docs/PORTABLE.md`):** Projects, GDTs, intermediate build outputs, and compiled addons live inside `work/cod3_modtools/` (or `--workspace DIR`), never touching `~/.config`, `%APPDATA%`, or stock retail archives.
- **Read-Only Converter Reuse:** Imports `tools/cod_convert/{kapf,apkf,xtex}.py` and `tools/x360_family/nslb.py` without modifying them.
- **Staged Runtime Hooks:** C++23 runtime mod support (`ModManifest`, `ModLoader`, `FindPlayableMapVariant`, `ModScriptVm`, `ForgeSession`, `F2ModsTab`) and integration `.patch` diffs stay staged in `tools/cod3_modtools/staged_recomp/` so Claude gets final say before merging.

## Suite Components

1. **Launcher** (`gui/launcher_gui.py`, `./CoD3ModTools.sh` / `CoD3ModTools.bat`)
   - Create `mp_map`, `mod`, `sp_level`, `asset_pack`, **Blank Forge Canvas**, or **Base-Map Variants** (`mp_merv`, `ederdam`, or any built game `.cod`).
   - Launch **CoD3 Radiant**, **CoD3 APE**, optional native **Vulkan 3D Viewport (`radiant_vk`)**, or `cod3_linker`.
2. **CoD3 Radiant + Halo 3 Forge Mode** (`gui/{editor_controller,radiant_gui,viewport3d,forge_panels,map_dialogs}.py`, `forge/`, `maps/`, `compilers/{map_format,csg_tools}.py`, `radiant_vk/`)
   - Toggle (`Tab`) between **Classic Radiant (Quad XY/XZ/YZ + 3D)** and **Halo 3 Forge Mode (3D Monitor)**.
   - **Radiant CSG & Auditing (`compilers/csg_tools.py`, `editor_controller.py`)**: Primitives (`+ Box`, `+ Ramp`, `+ Pillar`, `+ Stairs`), `Hollow` (6-wall room), `Carve Door` (3D CSG subtraction), `Rot 90`, draggable 2D corner resize handles, 3D raycast brush picking, and pre-build `MapPlayabilityAuditor`.
   - **Blank Maps & Variants (`maps/`)**: Start from an empty `2048x2048` (or starter-arena) canvas or inspect stock `mp/`, `sp/`, `assets/{mp,sp}/`, `userdata/addons/`, DLC packs, and sibling `zn*.cod` zones read-only (`CodArchiveSceneExtractor`), place Forge objects/brushes/spawns, and **Save As Separate Map...** or **Deploy...** under an independent playable map ID.
   - **Halo 3 Forge Features (`forge/`)**: `ForgeObject` transforms & spawn rules, `ForgeRaycaster`, `ForgePhysicsSolver`, `ForgeBudgetCalculator` + visual `ForgeBudgetDialog` (`$2500` / 512 entities / 32 lights / 12 vehicles / 64 triggers), Monitor tractor Grab/Drop (`F`), Carry Distance (`[ ]` / MouseWheel), Floor Drop (`V`), Upright Reset (`U`), Auto-Paired Teleporters (`+ Tele Pair`), Symmetry Mirror (`Y`), Precision Mode `0.2x` (`P`), Angle Snapping (`R`), Clone (`C`), Physics cycle (`M`), and auto-compiled 60 Hz `.c3sir` Forge scripts.
3. **CoD3 APE — Asset Property Editor** (`gui/ape_gui.py`, `gdt.py`)
   - Manages 11 CoD3 asset types, imports `.cfgstrb` banks, edits 356 CoD3 weapon keys, syncs SP -> MP twin keys, and previews textures/meshes.
4. **Asset Compilers & `cod3_linker`** (`compilers/`)
   - Emits KAPF 2.06 `.cod`, `overrides/<map>.ents`, `<map>.c3world`, `forge_layout.json` (`cod3_forge_layout_v1`), `mp/dlmaps.txt`, `sp/custom_levels.json`, PCM16 `.wbk`, `.c3sir` scripts, HD `user_textures/*.dds`, and `mod.json` (including `playable_map_id`, `base_map`, `is_map_variant`, `map_mode`).

## Quick CLI Usage
```bash
# Discover built stock maps (read-only) & templates
python3 -m tools.cod3_modtools list-base-maps --game-dir <built_game_dir>

# Create a Blank Forge MP map OR fork an existing map (e.g. mp_merv or ederdam)
python3 -m tools.cod3_modtools new-blank mp_blank_arena --name "Blank Arena" --mode mp
python3 -m tools.cod3_modtools new-variant mp_merv_forged --base mp_merv --name "Merville Forged" --mode mp --game-dir <built_game_dir>
python3 -m tools.cod3_modtools new-variant ederdam_forged --base ederdam --name "Eder Dam Forged" --mode sp --game-dir <built_game_dir>

# Save As a separate playable map & build .cod + dlmaps.txt / sp/custom_levels.json
python3 -m tools.cod3_modtools save-as work/cod3_modtools/mods/mp_merv_forged mp_merv_v2 --name "Merville V2" --build

# Validate, link, and convert maps directly
python3 -m tools.cod3_modtools validate work/cod3_modtools/mods/mp_merv_forged
python3 -m tools.cod3_modtools link work/cod3_modtools/mods/mp_merv_forged
python3 -m tools.cod3_modtools convert-map in.map out.c3map
```

## Sources & References
Format layouts follow `docs/formats/cod3.md`, `docs/COD3_AUDIO.md`, `docs/SOURCES.md`, `engine/crates/cod3_{mesh,assets}`, and `COD_3_WAW_Setup-tool/c3w/addons.py`. MIT-compatible clean-room implementation.
