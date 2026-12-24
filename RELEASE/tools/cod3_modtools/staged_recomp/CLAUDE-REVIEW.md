# CoD3 Mod Tools — Staged Runtime Integration Brief for Claude

## Safety Guarantee (Zero Harm to Existing Tools)
Nothing in `COD_3_WAW_Setup-tool/`, `tools/cod_convert/`, `engine/`, `ngl_vk/`, or active claimed files was modified.
Everything in `tools/cod3_modtools/` is modular, OOP, portable, and self-contained so you have final say before landing hooks into `recomp/` or `c3w/`.
See [../ARCHITECTURE.md](../ARCHITECTURE.md) for the complete Python + C++ class map.

## Staged C++23 Runtime Modules (`tools/cod3_modtools/staged_recomp/`)
- `mod_manifest.{h,cpp}`: Validates `mod.json` manifests (blocks `..`, drive letters, absolute paths, NUL bytes, JSON `null` values on optional keys like `"dlmaps": null`), parses `playable_map_id`, `base_map`, `is_map_variant`, `map_mode`, `sp_levels`, `forge_objects_count`, and computes SHA-256 parity digests cleanly without external dependencies.
- `mod_loader.{h,cpp}`: Scans `userdata/addons/*/mod.json`, manages enable/disable & load-order rank (`userdata/mods_active.json`), resolves last-wins overlay assets, merges 7-column MP `mp/dlmaps.txt` rows, parses `sp/custom_levels.json` via `CollectSpCustomLevels()`, resolves Blank & Base-Map Variants (`mp_merv`, `ederdam`, etc.) via `FindPlayableMapVariant(map_id, assets_root)` while keeping stock `base_cod_path` read-only, and produces deterministic multiplayer lobby handshake hashes.
- `mod_script_vm.{h,cpp}`: Fixed 60 Hz (`1/60s` accumulator, capped `dt`) `.c3sir` mod script VM guaranteeing identical execution across 20/30/60/144/uncapped FPS, with explicit per-player `SplitScreenPlayerModState players[4]` isolation for 1–4 local split-screen players.
- `forge_session.{h,cpp}`: Halo 3-style in-game Forge Mode runtime (`Monitor` toggle per split-screen player 0..3, fixed 60 Hz Monitor flight, `AdjustCarryDistance`, `ResetSelectedUpright`, `LoadFromLayoutJson` / `LoadFromVariantDir` reading `forge_layout.json` emitted by `cod3_linker`, `SaveVariantPackage` writing `overrides/<map>.ents` + `forge_layout.json`, Precision 0.2x, Physics modes Normal/Fixed/Phased, `$2500` / 512 entity budgets, FPS-independent weapon/vehicle respawn timers).
- `f2_mods_tab.{h,cpp}`: UI controller for `F2 > Mods` showing installed mods, load order, lobby compatibility SHA-256, and Players 1–4 HUD script status behind a clean `ModsUiDrawer` interface.

## Suggested Landing Order (When You Choose to Merge)
1. Compile & run `test_mod_runtime` standalone via `runq.sh` (covers `ModManifest`, `ModLoader`, `FindPlayableMapVariant`, `CollectSpCustomLevels`, 30/60/144/200 FPS VM parity, 1–4P split-screen, and Halo 3 Forge runtime).
2. Review `patches/0002-c3w-addons-mod-install.patch` to wire `mod` packages into `c3w/addons.py` (`KINDS = ("map_pack", "mod")` already reserves `"mod"`).
3. Review `patches/0001-recomp-mod-loader-hooks.patch` and `patches/0003-recomp-forge-runtime.patch` to hook `ModLoader` and `ForgeSession` into:
   - `recomp/src/game/mp/map_packs_mp.cpp` before `FUN_82397430` reads `mp\dlmaps.txt`, plus `FindPlayableMapVariant` for mounting separate Forge maps & base-map variants cleanly.
   - `recomp/src/ui/hud_overlay.cpp` (adds the `Mods` tab via `ImGuiModsUiDrawer`)
   - `recomp/src/game/server_step.cpp` (steps `ModScriptVm::StepRealTime(dt_sec)` at fixed 60 Hz).
4. Wire `NSLB` PCM16 `.wbk` registration (`tools/cod3_modtools/compilers/nslb_builder.py`) and `.cfgstrb` / `.ents` override injection (`config_overrides.json`, `overrides/*.ents`) via `ModLoader::ResolveOverlayFile`.
