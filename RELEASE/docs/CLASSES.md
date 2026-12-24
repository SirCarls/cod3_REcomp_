# The classes of the project

Start here if you are about to change code, also when you know nothing about the project yet. This page lists the classes
of the games and the shared code: what each one is for, its base class, which of our other classes it uses, its file and
who uses it. The setup tool's and the project tools' classes have a page of their own, `CLASSES-TOOLS.md`, which isn't
part of a release. How far each
game is from being native is in [NATIVE_STATUS.md](NATIVE_STATUS.md).

Besides Call of Duty 3, a release keeps older versions of the other games until their newer ones are proven. This
page describes the newer ones. Big Red One's multiplayer program, for example, isn't in this release.

## How our classes are written

1. One class has one job, in a small file that a person can read on its own.
2. Names say what a thing is, in plain words: `SceneCameras`, `HoldTimer`. No `v2`, `tmp`, `Impl` or `Manager2`.
3. The first sentence of the comment above a class says its job. This page shows that sentence.
4. Code that more than one game needs goes into a shared class (`ngl_vk`, `xplat`, `inputkit`, `glyphkit`,
   `x360_native`, `f2`, `menukit`), never copied per game.
5. No loose global variables: a value belongs to the object that uses it.
6. Time comes from the game's one clock class. Nothing counts frames, so everything works at any frame rate.
7. Console memory is read in one place per kind of record; the rest of the code sees normal PC values. No fixed addresses
   in new logic.
8. Math that the console did must give the console's bits: ask the oracles, real consoles, first
   (`ORACLES.md`, not part of a release).
9. Fix the cause, not the symptom. No special case for one level, map or resolution.
10. Code from other projects is only read for ideas, never copied. Credit it in [SOURCES.md](SOURCES.md).

## What is still old style

- **The shared renderer** (`ngl_vk`) is C, in about 50 parts. It becomes 37 classes in 15 steps; the plan and every function's
  future class are in [MODULE-MAP.md](../ngl_vk/docs/MODULE-MAP.md).
- **Big Red One and Finest Hour** (`bro/src`, `fh/src`) are almost all C. They follow after the renderer.
- **Call of Duty 3's drawing** (`game/ngl_side`) is 41 parts, still built as one piece, with few classes so far:
  [game/ngl_side/README.md](../COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/README.md) says what is where.
- **World at War, Call of Duty 4, Call of Duty 2, Black Ops and Classic** are mostly free functions in long files.
- Many classes have no comment yet. The tables mark them **no comment yet**; adding that one sentence is a good first job.

## The tables

A script of the project makes them from the sources. It reads text, it doesn't compile. So "uses" and "used in" are
found by name and can be wrong for a very common name such as `Note` or `Table`, and a plain struct that only holds
data is left out. A wrong or missing job sentence is fixed in the comment above the class.

<!-- generated: start (a script writes this part, don't edit it by hand) -->
Read from the sources 2026-12-23 03:20 UTC.

| Area | Classes | Classes without a comment | C, C++ and Python files | Files without any class |
|---|---|---|---|---|
| Shared renderer (ngl_vk) | 3 | 3 | 74 | 71 |
| Shared by all games: clocks, network, platform (xplat) | 2 | 2 | 35 | 34 |
| Shared by all games: mouse and controllers (inputkit) | 7 | 6 | 20 | 14 |
| Shared by all games: button pictures (glyphkit) | 0 | 0 | 0 | 0 |
| Shared by the Xbox 360 games: console parts done natively | 32 | 21 | 30 | 10 |
| Shared by all games: F2 window and menus | 23 | 10 | 35 | 21 |
| Call of Duty 3: drawing | 70 | 18 | 68 | 22 |
| Call of Duty 3: everything else | 308 | 132 | 554 | 354 |
| World at War | 8 | 4 | 30 | 23 |
| Call of Duty 4 | 7 | 4 | 24 | 17 |
| Call of Duty 2 | 9 | 3 | 43 | 36 |
| Black Ops | 1 | 1 | 9 | 8 |
| Call of Duty Classic | 1 | 1 | 14 | 13 |
| Big Red One | 5 | 3 | 81 | 78 |
| Finest Hour | 5 | 2 | 69 | 65 |

## Base classes and their sub-classes

| Base class | File | Sub-classes |
|---|---|---|
| `Adapter` | `COD_3_WAW_Setup-tool/recomp/src/menukit/menukit.h` | BroAdapter, Cod3Adapter, FakeAdapter, FhAdapter |
| `AssetConverter` | `COD_3_WAW_Setup-tool/recomp/src/x360_native/layout/native_assets.h` | MeshConverter |
| `GameArms` | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/game_arms.h` | FrontSceneArms |
| `GunChoices` | `COD_3_WAW_Setup-tool/recomp/src/game/camo/gun_choices.h` | ArmsChoices, CamoChoices |
| `MeshMaker` | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/mesh_maker.h` | RendererMeshes |
| `NativeAsset` | `COD_3_WAW_Setup-tool/recomp/src/x360_native/layout/native_assets.h` | NativeMesh |
| `RowProvider` | `COD_3_WAW_Setup-tool/recomp/src/menukit/menukit.h` | AimRows, ControllerRows, FakeProvider, FovRows, GameRows, KbmRows, MovementRows, PortRows, SettingRows, SettingRows, SettingRows, VideoRows |
| `TextureMaker` | `COD_3_WAW_Setup-tool/recomp/src/game/camo/texture_maker.h` | RendererTextures |

## Shared renderer (ngl_vk)

Its own map, with the plan for the parts that are not classes yet: [MODULE-MAP.md](../ngl_vk/docs/MODULE-MAP.md).

| Class | Its job | Base | Uses our classes | File | Used in |
|---|---|---|---|---|---|
| `PipelineCacheFile` | **no comment yet** |  |  | `ngl_vk/src/device/pipeline_cache_file.h:35` | pipeline_cache_file.cpp, renderer.h |
| `StartupLog` | **no comment yet** |  |  | `ngl_vk/src/device/startup_log.h:20` | startup_log.cpp, renderer.h |
| `Renderer` | **no comment yet** |  | PipelineCacheFile, StartupLog | `ngl_vk/src/renderer.h:12` | ngl_vk.cpp |

## Shared by all games: clocks, network, platform (xplat)

| Class | Its job | Base | Uses our classes | File | Used in |
|---|---|---|---|---|---|
| `UsageError` | **no comment yet** | Exception |  | `xplat/tools/glslc_glslang.py:34` | its own file |
| `Options` | **no comment yet** |  |  | `xplat/tools/glslc_glslang.py:39` | make_menu_sans.py, make_title_fonts.py |

## Shared by all games: mouse and controllers (inputkit)

| Class | Its job | Base | Uses our classes | File | Used in |
|---|---|---|---|---|---|
| `Tracker` | **no comment yet** |  |  | `inputkit/include/inputkit/activity.h:50` | rumble_hold.h, activity.cpp |
| `MotionQueue` | **no comment yet** |  |  | `inputkit/include/inputkit/mouse.h:61` | mouse_look.h, mouse_test.cpp, cod2_pc_input.cpp and 4 more |
| `ButtonBinds` | **no comment yet** |  |  | `inputkit/include/inputkit/pad_binds.h:50` | pad_binds.cpp |
| `PointerCapture` | **no comment yet** |  |  | `inputkit/include/inputkit/rex/pointer_capture.h:20` | cod2_pc_input.h, cod4_mouse.h, waw_mouse.h |
| `RumbleHold` | **no comment yet** |  | Tracker | `inputkit/include/inputkit/rex/rumble_hold.h:47` | rumble.cpp, cod4_rumble.cpp, waw_rumble.cpp |
| `ActivityListener` | A window listener that only watches: every key, mouse button, wheel step and mouse motion goes to a RumbleHold, and nothing is marked handled, so the game's own listeners below it get every event ... | rex::ui::WindowInputListener | RumbleHold | `inputkit/include/inputkit/rex/rumble_hold.h:181` | cod4_rumble.cpp, waw_rumble.cpp |
| `Table` | **no comment yet** |  |  | `inputkit/include/inputkit/weapon_sens.h:32` | f2_accel.cpp, aim_sensitivity.cpp, diagnostics.cpp and 14 more |

## Shared by all games: button pictures (glyphkit)

No source files here.

## Shared by the Xbox 360 games: console parts done natively

| Class | Its job | Base | Uses our classes | File | Used in |
|---|---|---|---|---|---|
| `GammaLayout` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/x360_native/gpu/d3d_gamma.h:12` | its own file |
| `D3dGamma` | **no comment yet** |  | GammaLayout | `COD_3_WAW_Setup-tool/recomp/src/x360_native/gpu/d3d_gamma.h:37` | 23_shadows_and_painter.inc, d3d_gamma.cpp |
| `D3dRingLayout` | Verified Direct3D device field offsets for one Xbox 360 title (decimal offsets from GPU-MATRIX.md). |  |  | `COD_3_WAW_Setup-tool/recomp/src/x360_native/gpu/d3d_no_hardware.h:13` | its own file |
| `D3dNoHardware` | Manages Xbox 360 Direct3D's no-hardware mode so native Vulkan/DX12 renderers write zero packets to the Xenos ring. |  | D3dRingLayout | `COD_3_WAW_Setup-tool/recomp/src/x360_native/gpu/d3d_no_hardware.h:55` | d3d_bypass.cpp, d3d_no_hardware.cpp |
| `D3dQueries` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/x360_native/gpu/d3d_queries.h:46` | d3d_queries.cpp |
| `SkipDrawStats` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/x360_native/gpu/d3d_skip_draws.h:39` | d3d_skip_draws.cpp |
| `D3dSkipDraws` | **no comment yet** |  | SkipDrawStats | `COD_3_WAW_Setup-tool/recomp/src/x360_native/gpu/d3d_skip_draws.h:49` | d3d_skip_draws.cpp |
| `PhysicalSpan` | Safe, bounded view over Xbox 360 physical GPU memory (512 MiB by default). |  |  | `COD_3_WAW_Setup-tool/recomp/src/x360_native/gpu/xenos_texture.h:18` | xenos_texture.cpp, xenos_vertex.cpp, xenos_vertex.h |
| `XenosTexture` | **no comment yet** |  | PhysicalSpan | `COD_3_WAW_Setup-tool/recomp/src/x360_native/gpu/xenos_texture.h:67` | xenos_texture.cpp |
| `XenosVertex` | **no comment yet** |  | PhysicalSpan | `COD_3_WAW_Setup-tool/recomp/src/x360_native/gpu/xenos_vertex.h:13` | xenos_vertex.cpp |
| `Vec128` | vec128: the 16 bytes exactly as in guest memory (lane 0 first, each 32-bit lane big-endian). |  |  | `COD_3_WAW_Setup-tool/recomp/src/x360_native/guest_mem.h:56` | its own file |
| `GuestPtr` | A typed guest pointer: a 32-bit guest address plus the memory base. |  | Vec128 | `COD_3_WAW_Setup-tool/recomp/src/x360_native/guest_mem.h:72` | its own file |
| `AccessTrap` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/x360_native/layout/access_trap.h:28` | its own file |
| `GuestView` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/x360_native/layout/guest_view.h:15` | native_assets.h, ngl_mesh.h |
| `GuestImage` | The other direction, for the round-trip check: native value -> the guest's big-endian bytes. |  |  | `COD_3_WAW_Setup-tool/recomp/src/x360_native/layout/guest_view.h:58` | native_assets.h, ngl_mesh.h |
| `NativeAsset` | Base of every native asset. |  |  | `COD_3_WAW_Setup-tool/recomp/src/x360_native/layout/native_assets.h:36` | ngl_mesh.h |
| `AssetConverter` | One asset type's converter: reads guest bytes, builds the native object, and can write the guest image of what it read (round trip) so the check compares every byte it claims to understand. |  | GuestImage, GuestView, NativeAsset | `COD_3_WAW_Setup-tool/recomp/src/x360_native/layout/native_assets.h:57` | ngl_mesh.h |
| `AssetTypeState` | **no comment yet** |  | AssetConverter | `COD_3_WAW_Setup-tool/recomp/src/x360_native/layout/native_assets.h:69` | its own file |
| `AssetRegistry` | **no comment yet** |  | AssetTypeState, GuestImage, GuestView, NativeAsset | `COD_3_WAW_Setup-tool/recomp/src/x360_native/layout/native_assets.h:87` | its own file |
| `NativeMesh` | **no comment yet** | NativeAsset |  | `COD_3_WAW_Setup-tool/recomp/src/x360_native/layout/ngl_mesh.h:31` | its own file |
| `MeshConverter` | **no comment yet** | AssetConverter | GuestImage, GuestView, NativeAsset, NativeMesh | `COD_3_WAW_Setup-tool/recomp/src/x360_native/layout/ngl_mesh.h:45` | its own file |
| `HandleTable64` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/x360_native/mem/handle_table64.h:39` | handle_table64.cpp |
| `NativeArena64` | Reserve-once, commit-on-demand, decommit-on-reset native 64-bit linear arena. |  |  | `COD_3_WAW_Setup-tool/recomp/src/x360_native/mem/native_arena64.h:56` | native_arena64.cpp |
| `List` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/x360_native/native_group.h:43` | camo_system.h, gloves_system.h, ngl_camo.cpp and 7 more |
| `NativeGroup` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/x360_native/native_group.h:53` | its own file |
| `FirstWarnings` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/x360_native/network/first_warnings.h:10` | player_places_mp.cpp |
| `TitleTable` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/x360_native/title_table.h:28` | its own file |
| `BlockArena` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/guest_memory/block_arena.h:23` | block_arena.cpp, iw_zone.cpp |
| `GraphicsNames` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/guest_memory/graphics_names.h:39` | its own file |
| `GuestWords` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/guest_memory/guest_words.h:20` | detail_log.cpp, detail_log.h, waw_hooks.cpp and 1 more |
| `SizesBack` | Puts the game's own sizes back when the game's function is left, however it is left. |  |  | `COD_3_WAW_Setup-tool/recomp/src/guest_memory/iw_zone.cpp:119` | its own file |
| `RoomBlocksGuard` | hands one zone's room blocks back unless the game's function returned. |  |  | `COD_3_WAW_Setup-tool/recomp/src/guest_memory/iw_zone.cpp:144` | its own file |

## Shared by all games: F2 window and menus

| Class | Its job | Base | Uses our classes | File | Used in |
|---|---|---|---|---|---|
| `Code` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/f2/crosshair_cs2_code.h:61` | crosshair_cs2_code.cpp, f2_crosshair_cs2.cpp, 19_tree_draws_and_texture_census.inc and 1 more |
| `SpeedSample` | (owner: "Just wanna make sure the mouse hz doesn't cause ANY problems", "check for up to 16k hz"; helpers/mousehz/MOUSEHZ.md M2). |  |  | `COD_3_WAW_Setup-tool/recomp/src/f2/f2_accel.h:64` | f2_accel.cpp, mouse_look.cpp |
| `SpeedMeter` | **no comment yet** |  | SpeedSample | `COD_3_WAW_Setup-tool/recomp/src/f2/f2_accel.h:69` | mouse_look.cpp |
| `CommandQueue` | Console commands from the UI thread (the CONSOLE page, a row that sets one of the game's dvars) to the game's frame hook, which runs them through the game's Cbuf_AddText. |  |  | `COD_3_WAW_Setup-tool/recomp/src/f2/f2_common.h:33` | f2_common.cpp, bo1_f2.cpp, cod2_f2.cpp and 2 more |
| `TestScript` | A test run's steps for the window: "<seconds>:<step>\|...", the seconds counted from the first UI frame. |  | CommandQueue, Overlay | `COD_3_WAW_Setup-tool/recomp/src/f2/f2_common.h:183` | f2_common.cpp, pc_menu.cpp, bo1_f2.cpp and 3 more |
| `ConsoleLog` | The last lines the game printed: a ring of fixed slots, so adding a line doesn't allocate once the slots have grown to their longest line. |  |  | `COD_3_WAW_Setup-tool/recomp/src/f2/f2_console.h:23` | f2_console.cpp, cod2_f2.cpp, cod4_f2.cpp and 2 more |
| `Greyed` | A row the game can't feed yet: greyed, with the reason. |  |  | `COD_3_WAW_Setup-tool/recomp/src/f2/f2_crosshair_cs2.cpp:1470` | its own file |
| `HasPalette` | The theme with the player's colors in it. | std::false_type |  | `COD_3_WAW_Setup-tool/recomp/src/f2/f2_custom_colors.h:102` | its own file |
| `HoldTimer` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/f2/f2_hold.h:19` | f2_pad.h |
| `PadShortcut` | **no comment yet** |  | HoldTimer | `COD_3_WAW_Setup-tool/recomp/src/f2/f2_pad.h:26` | f2_pad.cpp, f2_window.cpp, f2_window.h and 2 more |
| `SettingsWindow` | **no comment yet** | rex::ui::ImGuiDialog | PadShortcut | `COD_3_WAW_Setup-tool/recomp/src/f2/f2_window.h:51` | f2_window.cpp |
| `Overlay` | The always-on part: watches the controllers for Back + Start, feeds them to the window while it is open, shows a small "hold to open the settings" hint while the hold fills, and opens / closes the ... | rex::ui::ImGuiDialog, rex::ui::WindowInputListener | PadShortcut, SettingsWindow | `COD_3_WAW_Setup-tool/recomp/src/f2/f2_window.h:80` | f2_common.cpp, f2_common.h, f2_window.cpp and 7 more |
| `RowProvider` | One per prefix ("port", "video", "dvar", "game", ...). |  |  | `COD_3_WAW_Setup-tool/recomp/src/menukit/menukit.h:55` | menukit_data.cpp, menukit_nav.cpp, menukit_selftest.cpp and 4 more |
| `Adapter` | One per game and program. |  | RowProvider | `COD_3_WAW_Setup-tool/recomp/src/menukit/menukit.h:70` | menukit_data.cpp, menukit_nav.cpp, menukit_selftest.cpp and 5 more |
| `Navigator` | **no comment yet** |  | Adapter | `COD_3_WAW_Setup-tool/recomp/src/menukit/menukit.h:131` | menukit_nav.cpp, menukit_selftest.cpp, cod3_menukit.cpp and 2 more |
| `Value` | A value: a string, an array of values or an inline table of string fields. |  |  | `COD_3_WAW_Setup-tool/recomp/src/menukit/menukit_data.cpp:30` | its own file |
| `Section` | One [table] or [[table]] of the file, with its keys in order. |  | Value | `COD_3_WAW_Setup-tool/recomp/src/menukit/menukit_data.cpp:44` | its own file |
| `Reader` | **no comment yet** |  | Section, Value | `COD_3_WAW_Setup-tool/recomp/src/menukit/menukit_data.cpp:60` | its own file |
| `FakeProvider` | **no comment yet** | menukit::RowProvider |  | `COD_3_WAW_Setup-tool/recomp/src/menukit/menukit_selftest.cpp:44` | its own file |
| `FakeAdapter` | **no comment yet** | menukit::Adapter | FakeProvider, RowProvider | `COD_3_WAW_Setup-tool/recomp/src/menukit/menukit_selftest.cpp:86` | its own file |
| `Scanner` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/menukit/menukit_settings.cpp:37` | its own file |
| `SettingStore` | What a port gives for its settings: text in and out, as its F2 rows and its settings file hold them. |  |  | `COD_3_WAW_Setup-tool/recomp/src/menukit/menukit_settings.h:66` | menukit_settings.cpp |
| `SettingRows` | The "setting:" provider. | RowProvider | Adapter, SettingStore | `COD_3_WAW_Setup-tool/recomp/src/menukit/menukit_settings.h:79` | menukit_settings.cpp |

## Call of Duty 3: drawing

Where to find what: [game/ngl_side/README.md](../COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/README.md).

| Class | Its job | Base | Uses our classes | File | Used in |
|---|---|---|---|---|---|
| `FrameCornerUse` | how near a frame comes to ngl_vk's room for the frame's own corners. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/03_guest_memory_reads.inc:451` | its own file |
| `Direct3DBufferHeader` | a Direct3D buffer's 32-byte header (the vertex or index buffer object a surface points at; its fetch constant is at +0x18). |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/03_guest_memory_reads.inc:613` | 15_marks_and_world_lights.inc, plain_meshes.inc |
| `FieldEnd` | a field of the game's data that a reader is about to read, named by its LAST byte (object + 0x83 for the word at +0x80; at + 15 for a 16-byte vector). |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/03_guest_memory_reads.inc:660` | 10_list_send_and_strings.inc, 15_marks_and_world_lights.inc, 16_surface_corners.inc and 2 more |
| `Solid` | a generic surface node (or an old material class's, side90) and its scene |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/04_xenos_texture_decode.inc:928` | arms_model.h, gloves_system.h, 08_sun_and_model_lights.inc and 8 more |
| `DrawnOffsets` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/05_material_pass_binding.inc:60` | 08_sun_and_model_lights.inc, 33_model_light_keep_and_draw_hooks.inc |
| `KeepSteps` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/05_material_pass_binding.inc:90` | 33_model_light_keep_and_draw_hooks.inc |
| `DrawSceneScope` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/05_material_pass_binding.inc:992` | 22_solid_draws.inc |
| `HelperLap` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/08_sun_and_model_lights.inc:890` | 18_trees_leaves_grass.inc, 33_model_light_keep_and_draw_hooks.inc |
| `ModelLightLock` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/08_sun_and_model_lights.inc:940` | 33_model_light_keep_and_draw_hooks.inc |
| `SetLightMemory` | the memory a light set's nodes and their data are kept in, for the readers that follow the active light list (the bullet marks', cdWorld's moving lights, cdSimple's light record). |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/08_sun_and_model_lights.inc:1465` | 15_marks_and_world_lights.inc, 16_surface_corners.inc |
| `SunCarry` | Where the last take's walk ended, to take one list twice (the early solids' check) |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/08_sun_and_model_lights.inc:1927` | 25_frame_limits_and_flicker.inc, 26_frame_dump.inc |
| `DrawScope` | SolidDraws' scope for one draw, by its index in the census (the walk's) |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/08_sun_and_model_lights.inc:2129` | 22_solid_draws.inc |
| `DrawnScope` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/08_sun_and_model_lights.inc:2181` | 22_solid_draws.inc |
| `Timed` | counted in g_frame_made, however it returns |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/11_textures_and_cubes.inc:326` | its own file |
| `Shape` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/14_mesh_build.inc:190` | 15_marks_and_world_lights.inc, 16_surface_corners.inc, 17_skinning_and_pose_watch.inc and 3 more |
| `FourBytesNormalized` | a vertex element declared D3DDECLTYPE_UBYTE4N, as the vertex fetch hands it to the shader. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/15_marks_and_world_lights.inc:915` | its own file |
| `FlagProgram` | the two flag programs. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/16_surface_corners.inc:744` | 22_solid_draws.inc |
| `SurfaceSkin` | SkinPosition for every corner of one surface, with each bone's two matrices (its inverse bind and the object's pose) read from guest memory and multiplied once per surface instead of once per ... |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/17_skinning_and_pose_watch.inc:128` | 18_trees_leaves_grass.inc |
| `Reasons` | why draws are left out (and what the drawn ones are), counted only on the frames that log it (g_quiet is false on the dump frames). |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/18_trees_leaves_grass.inc:1405` | cheat_watch.cpp, cheat_watch.h, 19_tree_draws_and_texture_census.inc and 5 more |
| `SolidLap` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/20_lights_and_draw_watch.inc:874` | 22_solid_draws.inc |
| `Note` | One surface of the native take: read when made, counted when it goes out of scope (a continue included) |  | Solid | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/21_water_and_primitive_census.inc:726` | button_prompts.cpp, button_prompts.h, camo_system.cpp and 44 more |
| `View` | **no comment yet** |  | FrameMap, LightTracks, LodCrossfade, ViewCut | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/21_water_and_primitive_census.inc:910` | cgame_view_shape.cpp, material_values.h, model_draw.cpp and 9 more |
| `CasterPlaceHash` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/21_water_and_primitive_census.inc:1316` | 22_solid_draws.inc, solid_part.inc |
| `TailSpanNote` | made at the top of the loop's body: notes the node's draws whatever way the body ends |  | Solid | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/21_water_and_primitive_census.inc:1363` | 22_solid_draws.inc |
| `OutputTimes` | The time the drawing thread spends in ngl_vk_output, most of it waiting for the last one to finish on the GPU |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/23b_picture_queue.inc:13` | its own file |
| `SplitScreenEcho` | (cod3_native_split_screen_echo): a concussion's echo with two to four players on one screen. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/24_menu_blur_vulkan_start_post_effects.inc:1443` | 26_frame_dump.inc |
| `MultiplayerRainWatch` | cod3mp's rain. |  | Note | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/24_menu_blur_vulkan_start_post_effects.inc:1481` | 26_frame_dump.inc |
| `SolidsAtSend` | **no comment yet** |  | DrawListCheck, FrameGate, SunCarry | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/25_frame_limits_and_flicker.inc:1169` | 26_frame_dump.inc, 27_shader_saves_and_sky_draws.inc, 32_vulkan_check_and_frame_hooks.inc |
| `ConstantNamePlaces` | The kept tables, 256 places for each thread that asks: nobody waits while another looks a name up. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/27_shader_saves_and_sky_draws.inc:893` | its own file |
| `KeyHash` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/31_host_draw_logs.inc:30` | button_prompts.cpp, 08_sun_and_model_lights.inc, text_language.cpp and 1 more |
| `EffectCornerReader` | Turns each corner's words into the PC's byte order once. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/effect_corner_reader.inc:8` | 27_shader_saves_and_sky_draws.inc, effect_corners.inc |
| `SameRounding` | Gives a thread another one's rounding for as long as it lives, so that both get the same numbers. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/effect_corners.inc:24` | its own file |
| `EffectCorners` | The corners of one effect draw. |  | EffectCornerReader, SameRounding | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/effect_corners.inc:37` | 27_shader_saves_and_sky_draws.inc |
| `FrontSceneArms` | The glove classes (game/gloves, through game/ngl_gloves.h) never read the game's memory; this class does it for them. | cod3::gloves::GameArms | SpaceMap, Surface, Vec3 | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/front_scene_arms.inc:12` | 22_solid_draws.inc |
| `LookSource` | CoD3 has its lit shaders twice: "standard_12" reads the sun's shadow map, "NoShadows_12" is the same shader without it. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/look_source.inc:32` | 07_material_pass_readers.inc, 22_solid_draws.inc |
| `OddLightNotes` | the console draws an object whatever its lights hold (SimpleUploadOf's note); such a light is still worth a line in the log, because it tells where the value came from: the light itself, or the ... |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/odd_light_notes.inc:11` | 16_surface_corners.inc |
| `PassConstantTable` | a level file gives each shader of a pass a table of runs of registers, such as "registers 18 to 26 take the light block from +0xF0 on". |  | List | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/pass_constant_table.inc:21` | its own file |
| `Material` | What the game keeps for one strip's look (0x28 bytes in the list's own memory, filled by 0x820D3F28) |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/plain_meshes.inc:35` | its own file |
| `Triangles` | One strip's triangles, three corners each, in the form ngl_vk takes corners in |  | Direct3DBufferHeader | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/plain_meshes.inc:67` | its own file |
| `CornersInOrder` | ngl_vk draws a mesh's corner numbers over corners made for one frame. |  | RendererTurn | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/plain_meshes.inc:180` | 30_resource_forgetting_and_worker.inc |
| `PlainMesh` | One plain mesh node of a scene's list |  | CornersInOrder, Material, Triangles | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/plain_meshes.inc:210` | 22_solid_draws.inc |
| `Tally` | What became of the plain meshes, for the log (cod3_debug_ngl_side): the drawn ones by the player's part of the screen they were drawn in, so that a view without them shows, and the others by their ... |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/plain_meshes.inc:331` | 22_solid_draws.inc, 25_frame_limits_and_flicker.inc |
| `GameTexture` | What the logs and the checks by name say about a texture. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/records/game_texture.inc:20` | 05_material_pass_binding.inc, 06_foliage_and_stale_blocks.inc, 11_textures_and_cubes.inc and 8 more |
| `MaterialMaps` | The color map is the texture whose sampler names it so (side33; a set's look by the surface's frame, side49 and side86), else the first DXT1 or DXT3 texture that isn't the lightmap (the DXT5 ones ... |  | TextureList, TextureSlot | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/records/material_maps.inc:10` | its own file |
| `RecordShelf` | **no comment yet** |  | FrameAnswers | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/records/record_shelf.h:17` | texture_list.inc |
| `SamplerParameter` | a sampler parameter's +0x28 points at its sampler state as the effect's own text ("Texture=<Normal_Map_ Texture>; AddressU = Wrap; ..."), so the texture variable's name tells the maps apart. |  | TextAnswers | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/records/sampler_parameter.inc:26` | 06_foliage_and_stale_blocks.inc, 19_tree_draws_and_texture_census.inc, 20_lights_and_draw_watch.inc and 3 more |
| `TextAnswers` | the names of the level's textures and samplers say what they are for. |  | FrameAnswers | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/records/text_answers.inc:22` | 05_material_pass_binding.inc, 19_tree_draws_and_texture_census.inc, sampler_parameter.inc |
| `TextureSlot` | One texture of a material, in the PC's byte order. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/records/texture_list.inc:8` | 06_foliage_and_stale_blocks.inc, 09_debug_show_nodes.inc, 19_tree_draws_and_texture_census.inc and 5 more |
| `TextureList` | A material's texture list (material +0x30), made by the game's 0x82156170 (multiplayer 0x8216E068): the number of textures, the number of the material's other values, then the textures, 0x20 bytes ... |  | Record, RecordShelf, SamplerParameter, TextureSlot | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/records/texture_list.inc:29` | 06_foliage_and_stale_blocks.inc, 07_material_pass_readers.inc, 09_debug_show_nodes.inc and 6 more |
| `Record` | The only place where the list's bytes are read |  | SamplerParameter, TextureSlot | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/records/texture_list.inc:60` | its own file |
| `SceneCameras` | One frame's scenes. |  | Note, Reasons, Solid | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/scene_cameras.inc:15` | 22_solid_draws.inc, solid_part.inc |
| `SkyGlowNode` | the sky glow's node of one view. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/sky_glow_node.inc:19` | ngl_side.cpp |
| `DrawListCheck` | Compares two makings of the same frame's draws word for word, for the debug settings that make them twice. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/solid_threads/draw_list_check.inc:10` | 25_frame_limits_and_flicker.inc, solid_runs.inc |
| `DrawNotes` | Notes that ngl_vk's draw has no room for, each kept under the draw's number in the frame's list. |  | Note | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/solid_threads/draw_notes.inc:11` | 08_sun_and_model_lights.inc, 22_solid_draws.inc, solid_part.inc and 1 more |
| `SolidRunScope` | Tells this thread's FrameAnswers which making of the solids it works on. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/solid_threads/frame_answers.h:19` | solid_answers.h, solid_runs.inc |
| `FrameAnswers` | A small table from keys to answers, for one thread. |  | SolidRunScope | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/solid_threads/frame_answers.h:43` | 06_foliage_and_stale_blocks.inc, 20_lights_and_draw_watch.inc, 21_water_and_primitive_census.inc and 5 more |
| `LentCubes` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/solid_threads/lent_cubes.h:12` | solid_part.inc, solid_runs.inc |
| `LogCount` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/solid_threads/log_count.h:11` | 08_sun_and_model_lights.inc, 22_solid_draws.inc |
| `RendererTurn` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/solid_threads/renderer_turn.h:11` | 03_guest_memory_reads.inc, 11_textures_and_cubes.inc, 14_mesh_build.inc and 4 more |
| `SharedAnswers` | One table for all threads. |  | FrameAnswers | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/solid_threads/solid_answers.h:22` | its own file |
| `SolidAnswers` | The answers to one question (Question is a name for it, each question has tables of its own): first this thread's, without a lock, then those of the other threads. |  | FrameAnswers, SharedAnswers, SolidRunScope | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/solid_threads/solid_answers.h:53` | 06_foliage_and_stale_blocks.inc, 11_textures_and_cubes.inc, 14_mesh_build.inc |
| `SolidPart` | What a run of neighbouring solids leaves beside its draws and their notes. |  | LentCubes, SunsSeen | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/solid_threads/solid_part.inc:28` | 22_solid_draws.inc, solid_runs.inc |
| `SolidRuns` | Making the draws of a frame's solids was the longest part of a split-screen frame: with four players some 4000 of them, 7 microseconds each, one after another on one thread. |  | DrawListCheck, DrawNotes, LentCubes, Reasons, SolidPart, SolidRunScope and 1 more | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/solid_threads/solid_runs.inc:15` | its own file |
| `SolidWorkers` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/solid_threads/solid_workers.h:26` | solid_runs.inc |
| `SunsSeen` | While the solids are made, their suns are noted here. |  | Note | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/solid_threads/suns_seen.inc:10` | 08_sun_and_model_lights.inc, solid_part.inc |
| `TreeViewDetail` | the detail number (SpeedTree's LOD: 1 near to 0 far) of the tree instances in ONE view. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/tree_view_detail.inc:17` | 19_tree_draws_and_texture_census.inc |
| `WorldLightGates` | the gate byte of a world surface's lights of kinds 1, 3 and 4: the byte the Renders of cdWorld and WorldBlend find on their stack (oldclasses batch 3's note, at WorldLightsOf). |  | Slot, Surface, View | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/world_light_gates.inc:20` | ngl_side.cpp, 22_solid_draws.inc |
| `Surface` | **no comment yet** |  | Slot | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/world_light_gates.inc:61` | 22_solid_draws.inc, front_scene_arms.inc |
| `CompareDrawer` | The presenter's drawer: the latest native picture right of the line | rex::ui::UIDrawer |  | `COD_3_WAW_Setup-tool/recomp/src/render/native_compare.cpp:110` | its own file |
| `CompareKeys` | The keys (render/native_compare.h) | rex::ui::WindowInputListener |  | `COD_3_WAW_Setup-tool/recomp/src/render/native_compare.cpp:232` | its own file |

## Call of Duty 3: everything else

| Class | Its job | Base | Uses our classes | File | Used in |
|---|---|---|---|---|---|
| `ConsoleKeyListener` | Intercepts the console keys before ImGui or the game see them. | rex::ui::WindowInputListener | CutsceneSkip, GameConsole | `COD_3_WAW_Setup-tool/recomp/src/cod3_app.h:20` | its own file |
| `MouseLookListener` | Raw relative mouse motion for cod3::MouseLook while the game holds the mouse. | rex::ui::WindowInputListener | CutsceneSkip | `COD_3_WAW_Setup-tool/recomp/src/cod3_app.h:77` | cod3_app.cpp |
| `Cod3App` | **no comment yet** | rex::ReXApp | ConsoleKeyListener, FilmLayer, GameConsoleDialog, HudOverlay, MouseLookListener | `COD_3_WAW_Setup-tool/recomp/src/cod3_app.h:99` | cod3_app.cpp, main.cpp |
| `MpConsoleKeyListener` | The console keys (~, Shift+~) and F2, before ImGui or the game see them. | rex::ui::WindowInputListener |  | `COD_3_WAW_Setup-tool/recomp/src/cod3mp_app.h:39` | cod3mp_app.cpp |
| `MpMouseLookListener` | Raw relative mouse motion for cod3::MouseLook while the game holds the mouse. | rex::ui::WindowInputListener |  | `COD_3_WAW_Setup-tool/recomp/src/cod3mp_app.h:51` | cod3mp_app.cpp |
| `Cod3MpApp` | **no comment yet** | rex::ReXApp | GameConsoleDialog, HudOverlay, MpConsoleKeyListener, MpMouseLookListener | `COD_3_WAW_Setup-tool/recomp/src/cod3mp_app.h:65` | cod3mp_app.cpp, main_mp.cpp |
| `Saved` | What AddMesh may write, saved for the check: the allocator top, the node and its parameter copy (from the top before the call, rounded up to 64), the static scaled matrix and its flag. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/addmesh_native.cpp:529` | its own file |
| `Stat` | A mean with its least and most. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ai_shots.cpp:674` | its own file |
| `BulletScope` | Around Bullet_Fire (0x82567A58; its hook is in ai_census.cpp): an AI shot with the player within 2000 units is followed through its trace and logged when it ends. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ai_shots.h:13` | ai_census.cpp, ai_shots.cpp |
| `UsercmdScope` | Around one usercmd (ClientThink_real's hook in ai_census.cpp): the 10 s lines, and what runs inside a usercmd is told apart from what runs in the game update. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ai_shots.h:31` | ai_census.cpp, ai_shots.cpp |
| `ShootScope` | cod3_debug_ai_accuracy: around 0x823ED9B8 (ActorCmd_Shoot / ShootAt; its hook is in ai_aim.cpp), what became of the shot command. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ai_shots.h:48` | ai_aim.cpp, ai_shots.cpp |
| `KeyboardWatch` | **no comment yet** | rex::ui::WindowInputListener |  | `COD_3_WAW_Setup-tool/recomp/src/game/button_prompts.cpp:355` | its own file |
| `NamedSlots` | **no comment yet** | rex::input::DeviceAssignment | KbmSlots | `COD_3_WAW_Setup-tool/recomp/src/game/button_prompts.cpp:659` | its own file |
| `FrameLatch` | An overlay element in one place (a crosshair, a countdown, the menu's preview): Note() where the game asks for it (its draw hook); Holds() where the overlay draws it: the latch is on, the game's ... |  | Note | `COD_3_WAW_Setup-tool/recomp/src/game/button_prompts.h:199` | button_prompts.cpp, hud_overlay.cpp |
| `BackgroundReader` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/camo/background_reader.h:21` | camo_reading_thread.h, arms_reader.h |
| `Bc7Bits` | A BC7 block's 128 bits, read from the lowest bit up. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/camo/block_decoder.cpp:13` | its own file |
| `BlockDecoder` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/camo/block_decoder.h:17` | block_decoder.cpp, picture_preparer.cpp |
| `ColourLine` | The two pixels of a block that lie furthest apart along the main direction of its colours. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/camo/block_encoder.cpp:15` | its own file |
| `EndColourFit` | The two end colours that fit a block best once each pixel's share of the second end is known (least squares). |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/camo/block_encoder.cpp:78` | its own file |
| `Bc1ColourBlock` | A BC1 colour block being built: two end colours of 5, 6 and 5 bits, the two colours between them, and the entry each pixel takes. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/camo/block_encoder.cpp:115` | its own file |
| `Mode6End` | One end colour of a BC7 mode 6 block: four channels of 7 bits that share one extra low bit. |  | Channel | `COD_3_WAW_Setup-tool/recomp/src/game/camo/block_encoder.cpp:163` | its own file |
| `Mode6Block` | A BC7 mode 6 block being built: one pair of end colours for the whole block and a 4-bit step for every pixel. |  | Channel, Mode6End | `COD_3_WAW_Setup-tool/recomp/src/game/camo/block_encoder.cpp:191` | its own file |
| `BlockEncoder` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/camo/block_encoder.h:16` | block_encoder.cpp, picture_preparer.cpp |
| `CamoChoices` | **no comment yet** | GunChoices |  | `COD_3_WAW_Setup-tool/recomp/src/game/camo/camo_choices.h:10` | camo_choices.cpp, camo_index.h, camo_system.cpp and 2 more |
| `MeanColour` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/camo/camo_file.h:32` | camo_file.cpp, camo_loader.cpp, camo_loader.h and 4 more |
| `CamoFile` | **no comment yet** |  | MeanColour | `COD_3_WAW_Setup-tool/recomp/src/game/camo/camo_file.h:37` | camo_file.cpp, camo_loader.cpp, camo_loader.h |
| `CamoFolder` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/camo/camo_folder.h:10` | camo_folder.cpp, ngl_camo.cpp |
| `CamoIndex` | **no comment yet** |  | CamoChoices, GunChoices | `COD_3_WAW_Setup-tool/recomp/src/game/camo/camo_index.h:25` | camo_index.cpp, camo_system.h, gloves_system.h |
| `CamoLimits` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/camo/camo_limits.h:9` | camo_file.cpp, camo_loader.cpp |
| `PreparedCamo` | One camo ready for the drawing thread to turn into textures. |  | GpuPicture, MeanColour | `COD_3_WAW_Setup-tool/recomp/src/game/camo/camo_loader.h:20` | camo_loader.cpp, camo_reading_thread.cpp, camo_reading_thread.h and 2 more |
| `CamoLoader` | **no comment yet** |  | CamoFile, MeanColour, PreparedCamo | `COD_3_WAW_Setup-tool/recomp/src/game/camo/camo_loader.h:35` | camo_loader.cpp, camo_reading_thread.cpp, arms_reader.cpp |
| `CamoMotion` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/camo/camo_motion.h:10` | camo_motion.cpp, camo_store.cpp, camo_store.h and 2 more |
| `CamoReadingThread` | **no comment yet** |  | BackgroundReader | `COD_3_WAW_Setup-tool/recomp/src/game/camo/camo_reading_thread.h:22` | camo_reading_thread.cpp, camo_store.h |
| `LiveCamo` | One camo as textures. |  | CamoMotion, MeanColour | `COD_3_WAW_Setup-tool/recomp/src/game/camo/camo_store.h:28` | camo_store.cpp, camo_system.cpp, gloves_system.cpp |
| `CamoStore` | **no comment yet** |  | CamoReadingThread, GpuPicture, LiveCamo, PreparedCamo, TextureMaker, UploadPacer | `COD_3_WAW_Setup-tool/recomp/src/game/camo/camo_store.h:58` | camo_store.cpp, camo_system.cpp, camo_system.h and 1 more |
| `CamoSystem` | **no comment yet** |  | CamoChoices, CamoIndex, CamoStore, GunChoices, List, SeenGuns and 2 more | `COD_3_WAW_Setup-tool/recomp/src/game/camo/camo_system.h:42` | camo_system.cpp, ngl_camo.cpp |
| `Checksum` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/camo/checksum.h:9` | camo_file.cpp, checksum.cpp, arms_file.cpp |
| `GpuPicture` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/camo/gpu_picture.h:11` | camo_loader.cpp, camo_loader.h, camo_store.cpp and 6 more |
| `BlockSupport` | Which block formats the renderer on this machine takes as they are stored. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/camo/gpu_picture.h:29` | camo_store.cpp, picture_preparer.h, texture_maker.h and 2 more |
| `GunChoices` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/camo/gun_choices.h:18` | camo_choices.h, camo_index.h, camo_system.h and 5 more |
| `PicturePreparer` | **no comment yet** |  | GpuPicture, MeanColour | `COD_3_WAW_Setup-tool/recomp/src/game/camo/picture_preparer.h:26` | camo_loader.cpp, picture_preparer.cpp |
| `LevelMath` | Sizes of a picture's levels. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/camo/pixel_format.h:28` | block_decoder.cpp, block_encoder.cpp, camo_file.cpp and 2 more |
| `SeenGuns` | **no comment yet** |  | Note | `COD_3_WAW_Setup-tool/recomp/src/game/camo/seen_guns.h:13` | camo_system.h, seen_guns.cpp |
| `TextureMaker` | **no comment yet** |  | BlockSupport, GpuPicture | `COD_3_WAW_Setup-tool/recomp/src/game/camo/texture_maker.h:17` | camo_store.cpp, camo_store.h, camo_system.cpp and 4 more |
| `UploadPacer` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/camo/upload_pacer.h:12` | camo_store.h |
| `WearLog` | **no comment yet** |  | Note | `COD_3_WAW_Setup-tool/recomp/src/game/camo/wear_log.h:12` | camo_system.h, wear_log.cpp, gloves_system.h |
| `CheatWatch` | **no comment yet** |  | Reasons | `COD_3_WAW_Setup-tool/recomp/src/game/cheat_watch.h:36` | cheat_guard.cpp, cheat_watch.cpp, engine.cpp and 2 more |
| `PlayerTurn` | While it lives, the client code works for one local player. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/client_look.cpp:80` | its own file |
| `FlagWhile` | Sets a flag while it lives, also when a game error leaves the game's code early. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/client_look.cpp:104` | its own file |
| `KeepUpReport` | How well the client game keeps up with the game (cod3_debug_client_look). |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/client_look.cpp:125` | its own file |
| `ClientLook` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/client_look.h:20` | client_look.cpp, frame_step.cpp, server_step_mp.cpp and 1 more |
| `Frames` | How many of the console's frames have gone by, for steps that must be made whole: what is left over counts for the next picture. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/console_frame.h:30` | effects_clock.cpp, fmod_resampler.cpp |
| `ConsoleSingle` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/console_math.h:23` | 16_surface_corners.inc, world_pass_math.h |
| `ConsoleVector` | **no comment yet** |  | Operands | `COD_3_WAW_Setup-tool/recomp/src/game/console_math.h:36` | addmesh_native.cpp, blend_native.cpp, model_light.cpp and 4 more |
| `Operands` | as the SDK's functions take them |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/console_math.h:64` | its own file |
| `ConsoleLane` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/console_math.h:76` | 15_marks_and_world_lights.inc, 16_surface_corners.inc, world_pass_math.h |
| `Rng` | The check: arguments of every kind, both ways |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/crt_math_native.cpp:1315` | its own file |
| `Rng` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/crt_native.cpp:723` | its own file |
| `Writer` | The output as it is made (in o->buf). |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/crt_printf_native.cpp:290` | its own file |
| `Rng` | The check: random formats, the game's code against the native version |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/crt_printf_native.cpp:771` | its own file |
| `Rng` | The check: random strings, the game's code against the native version |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/crt_strtol_native.cpp:386` | its own file |
| `CutsceneSkip` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/cutscene_skip.h:83` | cod3_app.h, cutscene_skip.cpp, engine.cpp and 2 more |
| `EvidenceKeyHash` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/decomp_trace.cpp:207` | its own file |
| `Resolver` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/decomp_trace.cpp:358` | its own file |
| `MarkerDialog` | **no comment yet** | rex::ui::ImGuiDialog |  | `COD_3_WAW_Setup-tool/recomp/src/game/decomp_trace.cpp:659` | its own file |
| `MarkerKeyListener` | **no comment yet** | rex::ui::WindowInputListener | GameConsole | `COD_3_WAW_Setup-tool/recomp/src/game/decomp_trace.cpp:753` | its own file |
| `EffectsClock` | The effects' clock in the game's memory, kept exact here. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/effects_clock.cpp:43` | its own file |
| `RainSplashes` | The splashes of the rain on the ground. |  | Frames | `COD_3_WAW_Setup-tool/recomp/src/game/effects_clock.cpp:71` | its own file |
| `EffectsPicture` | The part of the game's picture that both belong to. |  | EffectsClock, RainSplashes | `COD_3_WAW_Setup-tool/recomp/src/game/effects_clock.cpp:100` | its own file |
| `Engine` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/engine.h:39` | cod3_app.cpp, cod3mp_app.cpp, aim_assist.cpp and 30 more |
| `FlickeringLight` | One of the game's moving lights that flickers. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/flickering_lights.cpp:37` | its own file |
| `LightList` | The game's list of moving lights. |  | FlickeringLight | `COD_3_WAW_Setup-tool/recomp/src/game/flickering_lights.cpp:66` | its own file |
| `FlickerSpeed` | Rolls the die for a picture's length instead of for a picture. |  | FlickeringLight, LightList | `COD_3_WAW_Setup-tool/recomp/src/game/flickering_lights.cpp:96` | its own file |
| `MixComparison` | One call laid out on the scratch block: made up at random, or copied from a call in play. |  | Random | `COD_3_WAW_Setup-tool/recomp/src/game/fmod_mix_check.h:19` | fmod_mix_check.cpp, fmod_mix_native.cpp |
| `ReadRanges` | Everything a call reads, to compare with what it writes. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/fmod_mix_connection.cpp:36` | its own file |
| `ConnectionReader` | Reads a call's arguments one by one, as the console code does, and picks its path. |  | ReadRanges | `COD_3_WAW_Setup-tool/recomp/src/game/fmod_mix_connection.cpp:58` | its own file |
| `Resampler` | A run over one call's frames. |  | Frames, ResampleCall | `COD_3_WAW_Setup-tool/recomp/src/game/fmod_resampler.cpp:83` | its own file |
| `ResampleCall` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/fmod_resampler.h:60` | fmod_resampler.cpp, fmod_resampler_check.cpp, fmod_resampler_check.h and 1 more |
| `ResampleComparison` | One call laid out on the scratch block: made up at random, or copied from a call in play. |  | Random, ResampleCall | `COD_3_WAW_Setup-tool/recomp/src/game/fmod_resampler_check.h:17` | fmod_resampler_check.cpp, fmod_resampler_native.cpp |
| `FrameGate` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/frame_gate.h:17` | 25_frame_limits_and_flicker.inc |
| `Timer` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/frame_rate.cpp:64` | its own file |
| `FrameRate` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/frame_rate.h:65` | cheat_watch.cpp, frame_rate.cpp, menu_video_rows.cpp and 7 more |
| `ClockReport` | Compares real time, the game's clock and the steps run (cod3_debug_game_clock). |  | FrameTime | `COD_3_WAW_Setup-tool/recomp/src/game/frame_step.cpp:67` | its own file |
| `GuestTable` | The recompiled functions by host address: guest address and the host function's start, for naming code without symbols (Windows) and adding the Xbox 360 address everywhere. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/function_profiler.cpp:449` | its own file |
| `FunctionProfiler` | **no comment yet** |  | Busy | `COD_3_WAW_Setup-tool/recomp/src/game/function_profiler.h:60` | diagnostics.cpp, function_profiler.cpp, thread_profiler.cpp |
| `ConsoleRuleReport` | What the console's rule would have answered at the same moments. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/game_time.cpp:35` | its own file |
| `ArmJoint` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/arm_joint.h:8` | arms_file.cpp, arms_model.h, arms_mover.cpp and 4 more |
| `ArmsChoices` | **no comment yet** | camo::GunChoices |  | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/arms_choices.h:11` | arms_choices.cpp, gloves_system.cpp, gloves_system.h and 1 more |
| `ByteWalk` | Walks through a file's bytes. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/arms_file.cpp:14` | its own file |
| `ArmsFileReading` | One file being read. |  | ArmJoint, ArmsModel, ByteWalk, Checksum, Vec3 | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/arms_file.cpp:53` | its own file |
| `ArmsFile` | **no comment yet** |  | ArmsModel | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/arms_file.h:16` | arms_file.cpp, arms_reader.cpp, arms_store.cpp |
| `ArmsModel` | **no comment yet** |  | ArmJoint, Vec3 | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/arms_model.h:33` | arms_file.cpp, arms_file.h, arms_mover.cpp and 10 more |
| `ArmsMover` | **no comment yet** |  | ArmsModel, ArmsRig, JointDriver, SpaceMap | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/arms_mover.h:19` | arms_mover.cpp, fitted_arms.cpp, fitted_arms.h and 1 more |
| `ArmsReader` | **no comment yet** |  | BackgroundReader | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/arms_reader.h:21` | arms_reader.cpp, arms_store.h |
| `ArmsRig` | **no comment yet** |  | ArmsModel, GameSkeleton, HandFit, WornArm | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/arms_rig.h:25` | arms_mover.cpp, arms_mover.h, arms_rig.cpp and 1 more |
| `LiveArms` | **no comment yet** |  | ArmsModel, FittedArms | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/arms_store.h:22` | arms_store.cpp, gloves_system.cpp, gloves_system.h |
| `ArmsStore` | **no comment yet** |  | ArmsReader, LiveArms, MeshMaker | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/arms_store.h:37` | arms_store.cpp, gloves_system.h |
| `FittedArms` | **no comment yet** |  | ArmsModel, ArmsMover, GameArms | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/fitted_arms.h:17` | arms_store.h, fitted_arms.cpp |
| `FrontSide` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/front_side.h:8` | front_side.cpp, ngl_gloves.cpp |
| `GameArmFinder` | **no comment yet** |  | GameSkeleton | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/game_arm_finder.h:25` | arms_rig.cpp, game_arm_finder.cpp |
| `GameArms` | **no comment yet** |  | SpaceMap | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/game_arms.h:21` | fitted_arms.cpp, fitted_arms.h, gloves_system.cpp and 4 more |
| `GameSkeleton` | **no comment yet** |  | Vec3 | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/game_skeleton.h:18` | arms_rig.cpp, arms_rig.h, fitted_arms.cpp and 4 more |
| `GlovesSystem` | **no comment yet** |  | ArmsChoices, ArmsStore, CamoIndex, CamoMotion, CamoStore, GameArms and 8 more | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/gloves_system.h:63` | gloves_system.cpp, ngl_gloves.cpp |
| `HandFit` | **no comment yet** |  | Finger, GameSkeleton, SpaceMap, Turn, Vec3, WornArm | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/hand_fit.h:21` | arms_rig.cpp, arms_rig.h, hand_fit.cpp |
| `Finger` | One finger of the game with the worn fingers it moves: one, or several where the game's hand has fewer fingers. |  | Vec3 | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/hand_fit.h:38` | hand_fit.cpp |
| `JointDriver` | **no comment yet** |  | SpaceMap, Turn, Vec3 | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/joint_driver.h:15` | arms_mover.cpp, arms_mover.h, arms_rig.cpp and 1 more |
| `JointPairing` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/joint_pairing.h:17` | hand_fit.cpp, joint_pairing.cpp |
| `KnownArms` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/known_arms.h:14` | gloves_system.h |
| `MeshMaker` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/mesh_maker.h:12` | arms_store.cpp, arms_store.h, gloves_system.cpp and 2 more |
| `Palm` | **no comment yet** |  | Turn, Vec3 | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/palm.h:11` | hand_fit.cpp |
| `SpaceMap` | **no comment yet** |  | Vec3 | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/space_map.h:10` | arms_mover.cpp, arms_mover.h, game_arms.h and 6 more |
| `Turn` | **no comment yet** |  | Vec3 | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/turn.h:9` | arms_rig.cpp, hand_fit.cpp, hand_fit.h and 7 more |
| `Vec3` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/vec3.h:9` | arms_file.cpp, arms_model.h, arms_mover.cpp and 17 more |
| `WornArm` | **no comment yet** |  | ArmsModel, Vec3 | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/worn_arm.h:19` | arms_rig.cpp, arms_rig.h, hand_fit.cpp and 2 more |
| `RegisterReader` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/gpu_wait.cpp:86` | its own file |
| `Plan` | **no comment yet** |  | Slot | `COD_3_WAW_Setup-tool/recomp/src/game/grass_native.cpp:255` | its own file |
| `Call` | Calling guest functions A Call runs on its own copy of the PPC register file (only r1/r13/fpscr are inherited from the caller), so it never disturbs the state of the hook that issues it. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/guest.h:88` | button_prompts.cpp, client_look.cpp, coronas.cpp and 52 more |
| `Pages` | Guest pages known readable during one check (the heap's lock is held, and the heap only gives memory back under it). |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/heap_check.cpp:200` | its own file |
| `Checker` | **no comment yet** |  | Pages | `COD_3_WAW_Setup-tool/recomp/src/game/heap_check.cpp:237` | its own file |
| `HeapLock` | The heap's own lock, held while a check reads it (unless the heap or the call says the heap isn't serialized, as its own functions decide). |  | Call | `COD_3_WAW_Setup-tool/recomp/src/game/heap_check.cpp:348` | its own file |
| `Rect` | geometry |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/hud_area.h:100` | button_prompts.cpp, hud_area.cpp, 23_shadows_and_painter.inc and 1 more |
| `Area` | One view's HUD area for this frame: what the 2D hooks map with. |  | Rect | `COD_3_WAW_Setup-tool/recomp/src/game/hud_area.h:141` | hud_area.cpp, ultrawide.cpp |
| `WorldScope` | While a cgame function that places items on the world runs (its hooks: cgame_view_shape / ultrawide), the items it draws are world-placed (Area::MapWorldX). |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/hud_area.h:196` | hud_area.cpp, ultrawide.cpp, hud_overlay.cpp |
| `TextItemScope` | While a text made of several strings is drawn (a prompt's words with a button between them, the lines of a wrapped hint): the box around all of it, in the units the game laid it out in. |  | Rect | `COD_3_WAW_Setup-tool/recomp/src/game/hud_area.h:209` | button_prompts.cpp, hud_area.cpp |
| `Listener` | **no comment yet** | rex::ui::WindowInputListener, rex::ui::WindowListener | Engine, GameConsole | `COD_3_WAW_Setup-tool/recomp/src/game/keybinds/binds.cpp:670` | its own file |
| `PlayerButtons` | cod3mp keeps the buttons of each local client apart and copies the client's set into the game's kbuttons around its pad poll and its frame. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/keybinds/binds.cpp:1546` | its own file |
| `KbmSlots` | The SDK's SlotAssignment (controller N plays as player N, input_player_order), with the keyboard and mouse (the synthetic device of family kKeyboardMouse) moved from user 0 to KbmPad()'s user, at ... |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/keybinds/binds.h:123` | button_prompts.cpp, binds.cpp |
| `Player` | per player (game main thread) |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/keybinds/pad_binds.cpp:101` | its own file |
| `DeadZoneSwap` | For one call of the dead zone function (the hooks at the end of this file). |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/keybinds/pad_binds.cpp:402` | its own file |
| `ButtonBinds` | One button's actions, in order; Action::kCount = empty. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/keybinds/pad_model.h:70` | its own file |
| `VehicleReads` | Remembers a vehicle's reads of its controls, by the game's clock. |  | Note | `COD_3_WAW_Setup-tool/recomp/src/game/keybinds/vehicle_reads.h:19` | binds.cpp |
| `Profile` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/machine_profile.h:31` | machine_profile.cpp, movesync.cpp, movesync.h and 1 more |
| `ThreadBudget` | What the plan (dev/agents/hw-scaling/PLAN.md section 5) would give each kind of work on this machine. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/machine_profile.h:67` | machine_profile.cpp |
| `MaterialValues` | View: U32(address), big-endian guest memory (cod3::modellight::GuestView) |  | View | `COD_3_WAW_Setup-tool/recomp/src/game/material_values.h:24` | ngl_census.cpp, 08_sun_and_model_lights.inc |
| `HoldRows` | The Options pages' rows SPRINT BUTTON, USE ON CONTROLLER and USE ON KEYBOARD, for the player whose page it is. |  | Note | `COD_3_WAW_Setup-tool/recomp/src/game/menu_hold_rows.h:15` | menu_hold_rows.cpp, menu_port_rows.cpp |
| `DrawMemory` | DrawMemory: the generated code's memory macros (model_draw.inc calls these in place of REX_LOAD_* / REX_STORE_ and the REX_RAW_ADDR loads and stores) |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/model_draw.cpp:63` | its own file |
| `FloatMode` | The host's float mode for the duration of one Compute: vector steps with flushing, scalar steps without, as the generated code runs them; the caller's mode (including its rounding) comes back at ... |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/model_light.cpp:49` | its own file |
| `GuestView` | Read-only access to guest memory (big-endian). |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/model_light.h:83` | its own file |
| `Block` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/model_light.h:159` | crt_native.cpp, crt_printf_native.cpp, model_light.cpp and 6 more |
| `FilterCore` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/mouse_filter_core.h:43` | mouse_filter.cpp |
| `MouseLook` | **no comment yet** |  | MotionQueue | `COD_3_WAW_Setup-tool/recomp/src/game/mouse_look.h:26` | cod3_app.cpp, cod3mp_app.cpp, fov.cpp and 9 more |
| `EventClock` | SDL's event timestamps as one clock, SDL's tick clock (SDL_GetTicksNS, nanoseconds since SDL started): - Windows (raw input: each read's reports spread over its time, SDL_windowsevents.c) and ... |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/mouse_look.h:106` | mouse_look.cpp |
| `Tracer` | The game's player trace (the player's box, clip mask and entity). |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/movement/mantle.h:38` | mantle.cpp, tracer_native.cpp |
| `Mantles` | **no comment yet** |  | Tracer | `COD_3_WAW_Setup-tool/recomp/src/game/movement/mantle.h:59` | mantle.cpp |
| `MoveRules` | What one player's movement follows now. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/movement/rules.h:85` | hooks_mp.cpp, hooks_sp.cpp, rules.cpp and 2 more |
| `SprintRestart` | CoD4 sprint: once the stamina runs out, the sprint button has to be let go before the next sprint, so holding it doesn't start a short sprint each time a quarter of the stamina has come back (the ... |  | MoveRules | `COD_3_WAW_Setup-tool/recomp/src/game/movement/rules.h:155` | hooks_sp.cpp, rules.cpp |
| `PlayerPreferences` | **no comment yet** |  | Slot | `COD_3_WAW_Setup-tool/recomp/src/game/movement/rules.h:182` | hooks_sp.cpp, rules.cpp |
| `SprintChoice` | What each player picked for the sprint button: hold only, or tap or hold. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/movement/sprint_choice.h:15` | menu_hold_rows.cpp, settings.cpp, sprint_choice.cpp and 4 more |
| `SprintInput` | **no comment yet** |  | PlayerView | `COD_3_WAW_Setup-tool/recomp/src/game/movement/sprint_input.h:28` | sprint_input.cpp, sprint_sp.cpp |
| `SprintLatch` | Turns a tap of one player's sprint button into a sprint that lasts until they stop, aim, fire or tap again. |  | PlayerView | `COD_3_WAW_Setup-tool/recomp/src/game/movement/sprint_latch.h:43` | sprint_latch.cpp, sprint_log.cpp, sprint_log.h and 2 more |
| `SprintLog` | Writes each change of a player's sprint to the log, for tests (cod3_debug_sprint). |  | Note, PlayerView, SprintChoice, SprintLatch | `COD_3_WAW_Setup-tool/recomp/src/game/movement/sprint_log.h:13` | sprint_log.cpp, sprint_mp.cpp, sprint_sp.cpp and 2 more |
| `SplitScreenSprint` | Multiplayer: gives each split-screen player a sprint button of their own. |  | PlayerView, SprintLog, TapSprint | `COD_3_WAW_Setup-tool/recomp/src/game/movement/sprint_mp.cpp:31` | its own file |
| `CampaignSprint` | The campaign: the one player's sprint button. |  | Call, PlayerView, SprintInput, SprintLog, TapSprint | `COD_3_WAW_Setup-tool/recomp/src/game/movement/sprint_sp.cpp:33` | its own file |
| `CharactersLeftOut` | For its lifetime, the pmove_t's tracemask without the `characters` bits it had; afterwards exactly those bits are set again (anything else the call did to the mask stays). |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/movement/stuck_fix.h:54` | hooks_sp.cpp |
| `TapSprint` | Carries out one player's taps on the game's own sprint button. |  | PlayerView, SprintLatch, SprintLog | `COD_3_WAW_Setup-tool/recomp/src/game/movement/tap_sprint.h:19` | sprint_mp.cpp, sprint_sp.cpp, tap_sprint.cpp |
| `LocalPlayersInSession` | The session this PC is in and its players' places there, read from the game's memory as the game lays them out. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/mp/local_players_in_session.h:16` | round_start_mp.cpp, test_late_session_mp.cpp |
| `TurnReport` | The turn rate while turning, for the tests (cod3mp_debug_stick_turn). |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/mp/long_frame_input_mp.cpp:47` | its own file |
| `ModeClock` | **no comment yet** |  | FrameTime, RealPaceClock | `COD_3_WAW_Setup-tool/recomp/src/game/mp/mode_clock_mp.h:11` | frame_step.cpp, mode_clock_mp.cpp |
| `FirstPersonGun` | What the game keeps about the gun in one local player's hands. |  | LocalPlayers | `COD_3_WAW_Setup-tool/recomp/src/game/mp/new_gun_start_mp.cpp:38` | its own file |
| `PacketPart` | One part of a received packet, read from front to back and never past its end. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/mp/packet_sizes.h:18` | packet_sizes_mp.cpp |
| `PacketSize` | Says whether a packet holds the protected part it names. |  | PacketPart | `COD_3_WAW_Setup-tool/recomp/src/game/mp/packet_sizes.h:54` | packet_sizes_mp.cpp |
| `DataPieceSizes` | Says whether a data piece holds the bytes it names. |  | PacketPart | `COD_3_WAW_Setup-tool/recomp/src/game/mp/packet_sizes.h:63` | packet_sizes_mp.cpp |
| `DataPieceArguments` | What the game hands its reader of a data piece: the packet's two parts in its memory, and how far each was read. |  | DataPieceSizes, PacketPart | `COD_3_WAW_Setup-tool/recomp/src/game/mp/packet_sizes_mp.cpp:21` | its own file |
| `RefusedPackets` | Tells in the log about the first refused packets only, so that many of them can't fill it. |  | Note | `COD_3_WAW_Setup-tool/recomp/src/game/mp/packet_sizes_mp.cpp:38` | its own file |
| `PlayerPlaces` | The game keeps 24 places, numbers 0 to 23. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/mp/player_places.h:11` | player_places_mp.cpp |
| `PeerSlot` | One of the session's 24 peer slots, as the game lays it out. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/mp/refill_alive_mp.cpp:60` | its own file |
| `RunningAnimation` | The game's note of the animation a gun is running. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/mp/running_gun_animation_mp.cpp:42` | its own file |
| `OwnRecords` | The records of the players after the first, in the game's memory. |  | RunningAnimation | `COD_3_WAW_Setup-tool/recomp/src/game/mp/running_gun_animation_mp.cpp:55` | its own file |
| `CurrentPlayersTurn` | While it lives, the game's record holds the animation of the player the game works for now. |  | LocalPlayers, OwnRecords, RunningAnimation | `COD_3_WAW_Setup-tool/recomp/src/game/mp/running_gun_animation_mp.cpp:79` | its own file |
| `WaitingGunLog` | For tests: tells when a player's gun has to wait before it can stand idle, and when the wait is over. |  | Note | `COD_3_WAW_Setup-tool/recomp/src/game/mp/running_gun_animation_mp.cpp:129` | its own file |
| `LateSession` | **no comment yet** |  | LocalPlayersInSession | `COD_3_WAW_Setup-tool/recomp/src/game/mp/test_late_session_mp.cpp:36` | its own file |
| `PlayerView` | What one frame shows of a local player, read from the game's memory. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/mp/test_team_gate_mp.h:29` | sprint_input.cpp, sprint_input.h, sprint_latch.cpp and 8 more |
| `AfterFailure` | What happens to the players after a failure (cod3_test_team_gate_follow seconds, 0: the run ends at once). |  | PlayerView | `COD_3_WAW_Setup-tool/recomp/src/game/mp/test_team_gate_mp.h:44` | test_team_gate_mp.cpp |
| `TeamGate` | **no comment yet** |  | AfterFailure, PlayerView | `COD_3_WAW_Setup-tool/recomp/src/game/mp/test_team_gate_mp.h:63` | test_autojoin_mp.cpp, test_team_gate_mp.cpp |
| `RadioPlacedDuringCall` | For the length of one call: when the fix is on and the byte is clear, it reads as set; afterwards it is clear again (unless something in the call changed it, which nothing in these three functions ... |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/mp/title_update_hq_mp.cpp:52` | its own file |
| `Record` | One captured call: registers at construction, Add() the read set, written when it goes out of scope. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/native_capture.h:37` | its own file |
| `ScratchBlock` | The scratch block, while the object lives. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/native_check.h:29` | fmod_mix_native.cpp, fmod_resampler_native.cpp, native_check.cpp |
| `NativeVersion` | One native version: whether it may run, and which of its calls are compared. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/native_check.h:52` | fmod_mix_native.cpp, fmod_resampler_native.cpp, native_check.cpp |
| `StartUpCheck` | One file's start-up comparisons. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/native_check.h:91` | fmod_mix_native.cpp, fmod_resampler_native.cpp, native_check.cpp |
| `KeepFloatState` | The rounding and flush state a comparison starts from, put back when it ends. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/native_check.h:105` | fmod_mix_native.cpp, fmod_resampler_native.cpp, native_check.cpp |
| `Random` | Random numbers for made-up calls, the same ones in every run. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/native_check.h:122` | fmod_mix_check.cpp, fmod_mix_check.h, fmod_mix_native.cpp and 4 more |
| `NativeOutput` | The native version's own copy of an output on the scratch block, taken before either version runs. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/native_check.h:143` | fmod_mix_check.cpp, fmod_resampler_check.cpp, native_check.cpp |
| `ReportTimer` | Says when a report is due: a minute after the first call, then every ten minutes. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/native_check.h:159` | fmod_mix_native.cpp, fmod_resampler_native.cpp, native_check.cpp |
| `Reader` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/native_memory.cpp:255` | its own file |
| `KeyHash` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/native_memory_shadow.cpp:165` | its own file |
| `CurrentArenaSwap` | The game's current arena set to another for the length of one call into the game's allocator, and put back however that call is left. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/native_memory_shadow.cpp:771` | its own file |
| `InsideAllocator` | This thread is inside the game's allocator on the hooks' behalf (t_depth), for the length of one call. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/native_memory_shadow.cpp:786` | its own file |
| `FilmLayer` | Draws the film over the game's picture (behind every other ImGui window), letterboxed, with the game's own text lines of the film screens drawn again over it. | rex::ui::ImGuiDialog |  | `COD_3_WAW_Setup-tool/recomp/src/game/native_movies.h:50` | cod3_app.cpp, cod3_app.h, native_movies.cpp |
| `FrameTimer` | Real time from one frame to the next. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_camo.cpp:51` | its own file |
| `Camos` | Everything the camos keep, made the first time it is asked for and kept until the program ends. |  | CamoFolder, CamoSystem, FrameTimer, RendererTextures | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_camo.cpp:68` | its own file |
| `Gloves` | Everything the gloves keep, made the first time it is asked for and kept until the program ends. |  | GlovesSystem, RendererMeshes, RendererTextures | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_gloves.cpp:41` | its own file |
| `WornDraw` | Turns one surface of the worn arms into a draw that stands where the game's surface would have stood. |  | FrontSide | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_gloves.cpp:72` | its own file |
| `RendererMeshes` | **no comment yet** | gloves::MeshMaker |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_renderer_meshes.h:11` | ngl_gloves.cpp, ngl_renderer_meshes.cpp |
| `RendererTextures` | **no comment yet** | camo::TextureMaker | BlockSupport, GpuPicture | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_renderer_textures.h:12` | ngl_camo.cpp, ngl_gloves.cpp, ngl_renderer_textures.cpp |
| `PackageStack` | One stack as the game's code uses it: packages from +0, how many are on it at +0x200. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/package_stack_per_thread.cpp:49` | its own file |
| `StacksByThread` | The stacks of the fix: one for each thread that has asked a package manager for one. |  | PackageStack | `COD_3_WAW_Setup-tool/recomp/src/game/package_stack_per_thread.cpp:58` | its own file |
| `SlowGameStacks` | For tests: the game's own six stacks, given out as the game does, but with the moment between "it is empty" and "it is mine" drawn out until the owner uses the stack again; and telling of every ... |  | PackageStack | `COD_3_WAW_Setup-tool/recomp/src/game/package_stack_per_thread.cpp:81` | its own file |
| `FillHooks` | The fill's calls the port doesn't transcribe |  | Block, PassMemory | `COD_3_WAW_Setup-tool/recomp/src/game/pass_values.cpp:273` | its own file |
| `PassMemory` | The fill's memory: the bytes written by the call, in 16-byte lines, by a small open-addressed table. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/pass_values.h:85` | pass_values.cpp |
| `MenuInput` | UI thread: the window's mouse and keyboard while a menu is up. | rex::ui::WindowInputListener |  | `COD_3_WAW_Setup-tool/recomp/src/game/pc_menu.cpp:355` | its own file |
| `Box` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/pc_menu.cpp:548` | its own file |
| `PerfMonitor` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/perf_stats.h:66` | perf_stats.cpp, hud_overlay.cpp |
| `PictureQueue` | The order and the bookkeeping, without a thread or a clock of its own. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/picture_queue.h:33` | 23b_picture_queue.inc, picture_queue.cpp, window_pictures.h |
| `PicturePainter` | Shows a PictureQueue's pictures on a thread of its own, each at its time. |  | PictureQueue | `COD_3_WAW_Setup-tool/recomp/src/game/picture_queue.h:79` | 23b_picture_queue.inc, picture_queue.cpp, window_pictures.cpp and 1 more |
| `OldFilmScope` | Clears the thread's marks when the end of the scene returns. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/post_effects.cpp:305` | its own file |
| `SceneViewScope` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/post_effects.cpp:726` | its own file |
| `MenuBlurArmGuard` | P16 root (owner-video/P16-SWEEP.md section 9): the menus' blur arm, held until its list is sent. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/post_effects.h:75` | cheat_watch.cpp, menu_fov.cpp, post_effects.cpp |
| `StringPlacement` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/prompt_placement.h:25` | button_prompts.cpp, button_prompts.h, ultrawide.cpp |
| `BenchPhase` | What one phase of a kind measured. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/qte_actions.cpp:1989` | its own file |
| `Bench` | **no comment yet** |  | BenchPhase | `COD_3_WAW_Setup-tool/recomp/src/game/qte_actions.cpp:2039` | its own file |
| `RowboatModel` | The receiver's state machine, one game frame at a time (game scale, y up). |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/qte_math.h:83` | qte_actions.cpp |
| `FrameRateMeter` | Frames a second from the game's frame times: the average of the last 32. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/qte_math.h:216` | qte_actions.cpp |
| `SwirlMeter` | Swirl progress, as the game measures it (for the demo and the test) Each frame the sampler compares the stick's direction with the last one: (1 - cos dθ), signed by the turning direction ... |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/qte_math.h:247` | its own file |
| `ToggleMeter` | Toggle rate, as the game measures it (for the demo and the test) Flips are counted in 1 s windows (up to five kept); the rate is the flips over the windows' time (at least 1 s) times the action's ... |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/qte_math.h:296` | qte_actions.cpp |
| `LodFade` | The fade between two levels of detail of one drawn thing in one view. |  | Note | `COD_3_WAW_Setup-tool/recomp/src/game/render_fade.h:38` | its own file |
| `Ease` | A value eased toward the game's by real time. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/render_fade.h:98` | its own file |
| `Ease3` | Three components eased together (a place or a color), one cut test for the whole vector. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/render_fade.h:121` | its own file |
| `LevelMorph` | A tessellation or patch level drawn between two whole levels: the drawn level moves toward the game's at a fixed rate (levels per second), so a change of one level takes 1000 / rate ms at any ... |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/render_fade.h:146` | 21_water_and_primitive_census.inc |
| `SwapEase` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/render_fade.h:196` | 21_water_and_primitive_census.inc |
| `ViewSlots` | Which views were in the last picture, and where: a view (the caller's index, 0..kViews-1, by its player's part of the screen) is fresh when it was not in the last picture or its part changed (a ... |  | Note, Slot | `COD_3_WAW_Setup-tool/recomp/src/game/render_fade.h:284` | 21_water_and_primitive_census.inc |
| `ViewCut` | A cut in one view: its eye moved farther than cut_units between two drawn frames (a teleport, a camera cut, a respawn; server_step's kMaxSmoothedMove, 128 units, is the same bound for one update), ... |  | Note | `COD_3_WAW_Setup-tool/recomp/src/game/render_fade.h:335` | 21_water_and_primitive_census.inc |
| `FrameMap` | A fixed-size table, key -> value, by open addressing: made once (Init), then no allocation. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/render_fade.h:353` | 21_water_and_primitive_census.inc |
| `LightTracks` | Piece 2: the point lights of one view (place 0-2, 1 / range 3, color 4-6, 7 as given, ngl_vk's point_light), each followed from frame to frame. |  | SwapEase | `COD_3_WAW_Setup-tool/recomp/src/game/render_fade.h:432` | 21_water_and_primitive_census.inc |
| `LodCrossfade` | Piece 1: the level-of-detail crossfade of one view. |  | FrameMap, LodFade, Node, Note | `COD_3_WAW_Setup-tool/recomp/src/game/render_fade.h:510` | 21_water_and_primitive_census.inc |
| `RenderJob` | Runs the job's end notice, waits for the job safely, and measures both. |  | Busy | `COD_3_WAW_Setup-tool/recomp/src/game/render_job.h:22` | d3d_bypass.cpp, ngl_census.cpp, render_job.cpp and 1 more |
| `Busy` | While one lives, this thread runs the job or waits for it. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/render_job.h:48` | function_profiler.cpp, function_profiler.h, render_job.cpp and 1 more |
| `RenderLock` | How often this thread has taken the game's render lock and not given it back (campaign 0x8213D0C0 and 0x8213D120, cod3mp 0x82156148 and 0x821561A8). |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/render_job.h:74` | ngl_census.cpp, render_job.cpp |
| `RegisterReader` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/render_job_timing.cpp:68` | its own file |
| `RenderPlan` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/render_resolution.h:74` | cod3_app.cpp, cod3mp_app.cpp, diagnostics.cpp and 7 more |
| `SceneTime` | **no comment yet** |  | FrameTime | `COD_3_WAW_Setup-tool/recomp/src/game/scene_time.h:15` | sound_start.cpp, sound_sync_log.cpp, sound_sync_log.h |
| `ScriptFiber` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/script_fiber.h:17` | script_fiber.cpp, script_threads.cpp |
| `Voice` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/sound_library.h:18` | sound_start.cpp, sound_sync_log.cpp |
| `Sound` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/sound_library.h:78` | sound_start.cpp, cod3_menukit.cpp |
| `Channel` | FMOD's own functions for a channel. |  | Call | `COD_3_WAW_Setup-tool/recomp/src/game/sound_library.h:130` | block_encoder.cpp, sound_start.cpp, sound_sync_log.cpp |
| `SoundMixer` | **no comment yet** |  | Call, MixerPace, SoundPaceLog | `COD_3_WAW_Setup-tool/recomp/src/game/sound_mixer.cpp:79` | its own file |
| `SoundPaceLog` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/sound_pace_log.h:17` | sound_mixer.cpp, sound_pace_log.cpp |
| `SoundStart` | **no comment yet** |  | Call, Channel, FrameRate, FrameTime, SceneTime, Sound and 2 more | `COD_3_WAW_Setup-tool/recomp/src/game/sound_start.cpp:70` | its own file |
| `SoundSyncLog` | The thread that runs the library's update only. |  | SceneTime | `COD_3_WAW_Setup-tool/recomp/src/game/sound_sync_log.h:18` | sound_start.cpp, sound_sync_log.cpp |
| `LocalPlayers` | Which of the players on this screen the game works for now, and which of them a soldier in the world is. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/split_screen/local_players.h:16` | new_gun_start_mp.cpp, running_gun_animation_mp.cpp, local_players.cpp and 5 more |
| `OwnValue` | A value the game remembers from picture to picture, kept apart for each player on this screen. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/split_screen/own_value.h:30` | own_value.cpp, view_values.cpp, vehicle_camera.cpp |
| `FallTest` | Puts the asked player above the level, on the game's own thread. |  | Engine, PlayerMover | `COD_3_WAW_Setup-tool/recomp/src/game/split_screen/test_fall.cpp:29` | its own file |
| `FallSetting` | Connects the setting to the test when the program starts. |  | FallTest | `COD_3_WAW_Setup-tool/recomp/src/game/split_screen/test_fall.cpp:63` | its own file |
| `MeetingTest` | Brings the players together, on the game's own thread. |  | Engine, LocalPlayers, PlayerMover | `COD_3_WAW_Setup-tool/recomp/src/game/split_screen/test_meeting.cpp:36` | its own file |
| `MeetingSetting` | Connects the setting to the test when the program starts. |  | MeetingTest | `COD_3_WAW_Setup-tool/recomp/src/game/split_screen/test_meeting.cpp:104` | its own file |
| `TracerCount` | Counts the bullet tracers the game makes and draws, for the log. |  | ViewTime | `COD_3_WAW_Setup-tool/recomp/src/game/split_screen/tracer_count.h:19` | tracer_count.cpp, view_values.cpp |
| `ViewClockWatch` | Checks that all views of one picture show the same moment of the game, for the log. |  | ViewTime | `COD_3_WAW_Setup-tool/recomp/src/game/split_screen/view_clock_watch.h:15` | view_clock_watch.cpp, view_values.cpp |
| `ViewValues` | The views' values, one of each for the program. |  | OwnValue, ViewClockWatch | `COD_3_WAW_Setup-tool/recomp/src/game/split_screen/view_values.cpp:49` | its own file |
| `SurfacePasses` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/surface_passes.h:15` | surface_passes.cpp, viewmodel_flip.cpp |
| `TestHold` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/test_hold.h:12` | frame_step.cpp, sound_mixer.cpp |
| `PlayerMover` | Moves a player of this screen the way the game's own setviewpos command does. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/test_player_mover.h:21` | test_fall.cpp, test_meeting.cpp, test_player_mover.cpp |
| `KeyHash` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/text_copy_check.cpp:179` | its own file |
| `KeepKey` | Around a re-layout of the same words (button_prompts.cpp's RefreshPlain / Refresh at draw time: the button names of a text change, its key doesn't): the words it shows afterwards are taken as the ... |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/text_rekey.h:41` | button_prompts.cpp, text_rekey.cpp |
| `ThreadProfiler` | **no comment yet** |  | Table | `COD_3_WAW_Setup-tool/recomp/src/game/thread_profiler.h:152` | diagnostics.cpp, engine.cpp, function_profiler.cpp and 3 more |
| `Slot` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/trace/trace_abi.h:62` | ai_shots.cpp, crt_printf_native.cpp, decomp_trace.cpp and 20 more |
| `Watch` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/tracer_native.cpp:190` | its own file |
| `ScreenDrawScope` | While it lives, 2D counts as the screen's own although the game is still inside RE_RenderScene. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ultrawide.cpp:719` | its own file |
| `EdgeFill` | A quad's corners before cod3_edge_fill moved them, put back after the list's copy (the game keeps some quads between frames: the movie, menu panels). |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ultrawide.cpp:945` | its own file |
| `LastPress` | Which device each local player last pressed Use on. |  | Note | `COD_3_WAW_Setup-tool/recomp/src/game/use_hold.h:73` | use_hold.cpp |
| `UseHoldCheck` | Answers the game's question "was Use held long enough?" for each player, in real time. |  | HoldClock | `COD_3_WAW_Setup-tool/recomp/src/game/use_hold_check.h:14` | use_hold.cpp, use_hold_check.cpp |
| `HoldClock` | Knows how long each player's Use button is, or was, really down. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/use_hold_clock.h:19` | use_hold_check.h, use_hold_clock.cpp |
| `ShareForThisPicture` | Holds, while it lives, the share for a picture of this length in the settings of a vehicle's kind. |  | ViewTime | `COD_3_WAW_Setup-tool/recomp/src/game/vehicle_camera.cpp:44` | its own file |
| `ViewTime` | The moment of the game that a picture is drawn at, the same for every view of it. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/view_time.h:15` | own_value.cpp, tracer_count.cpp, tracer_count.h and 4 more |
| `WindowPictures` | Keeps finished pictures in Vulkan images of their own and puts each on the window at its show time. |  | PicturePainter, PictureQueue, Slot | `COD_3_WAW_Setup-tool/recomp/src/game/window_pictures.h:26` | 23b_picture_queue.inc, window_pictures.cpp |
| `Arena` | The arena being filled for one view (the game thread only). |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/world_pass.cpp:345` | its own file |
| `Walker` | The walk (0x8242C900) with the picture's planes. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/world_pass.cpp:783` | its own file |
| `Timeline` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/movesync/movesync.h:194` | movesync.cpp, msnet.cpp, msnet.h |
| `Agreement` | Peer-to-peer agreement. |  |  | `COD_3_WAW_Setup-tool/recomp/src/movesync/movesync.h:277` | movesync.cpp, msnet.cpp, msnet.h |
| `MotionChecker` | Tolerances cover the position updates' rounding (1 unit, a direction byte) and their arrival jitter. |  |  | `COD_3_WAW_Setup-tool/recomp/src/movesync/movesync.h:392` | movesync.cpp, msnet.cpp |
| `CommandClock` | the authority's clock for each client (client-server games) A client that runs its clock fast (a timescale speed hack) asks for more movement time than really passed. |  |  | `COD_3_WAW_Setup-tool/recomp/src/movesync/movesync.h:451` | movesync.cpp |
| `PeerView` | **no comment yet** |  | MotionChecker, Slot, Timeline | `COD_3_WAW_Setup-tool/recomp/src/movesync/movesync.h:501` | movesync.cpp, msnet.cpp, msnet.h |
| `Node` | **no comment yet** |  | Agreement, PeerView, Timeline, View | `COD_3_WAW_Setup-tool/recomp/src/movesync/msnet.h:97` | render_fade.h, msnet.cpp |
| `Board` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/movesync/overhead.h:105` | overhead.cpp |
| `DetailLog` | **no comment yet** |  | GuestWords | `COD_3_WAW_Setup-tool/recomp/src/split_screen/detail_log.h:47` | detail_log.cpp |
| `FullDetail` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/split_screen/full_detail.h:11` | its own file |
| `ViewLog` | **no comment yet** |  | View | `COD_3_WAW_Setup-tool/recomp/src/split_screen/view_log.h:17` | view_log.cpp |
| `PicturePart` | A rectangle of the picture's pixels, from its left and top edge up to, not including, its right and bottom one. |  |  | `COD_3_WAW_Setup-tool/recomp/src/split_screen/view_places.h:29` | view_places.cpp |
| `ViewPlaces` | **no comment yet** |  | PicturePart | `COD_3_WAW_Setup-tool/recomp/src/split_screen/view_places.h:35` | view_places.cpp |
| `ScriptedInputDriver` | **no comment yet** | rex::input::InputDriver |  | `COD_3_WAW_Setup-tool/recomp/src/test_input.h:44` | cod3_app.cpp, cod3mp_app.cpp, binds.cpp and 3 more |
| `FrameTime` | One frame's time. |  |  | `COD_3_WAW_Setup-tool/recomp/src/timing/game_clock.h:37` | frame_step.cpp, mode_clock_mp.cpp, mode_clock_mp.h and 4 more |
| `GameClock` | **no comment yet** |  | FrameTime | `COD_3_WAW_Setup-tool/recomp/src/timing/game_clock.h:54` | game_time.cpp, game_time.h, long_frame_input_mp.cpp and 3 more |
| `MixerPace` | **no comment yet** |  | GameClock | `COD_3_WAW_Setup-tool/recomp/src/timing/mixer_pace.h:24` | sound_mixer.cpp |
| `RealPaceClock` | **no comment yet** |  | FrameTime | `COD_3_WAW_Setup-tool/recomp/src/timing/real_pace_clock.h:15` | mode_clock_mp.h |
| `AnnouncementFeed` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/ui/announcement_feed.h:21` | cheat_guard.cpp, menus_mp.cpp, session.cpp and 3 more |
| `NumberSetting` | One whole-number setting of the game, read and written by its name and kept within its range. |  |  | `COD_3_WAW_Setup-tool/recomp/src/ui/camo_tab.cpp:32` | its own file |
| `CamoTab` | The tab: what it remembers between frames (the player shown, each section's filter) and its rows. |  | GunChoiceSection, NumberSetting | `COD_3_WAW_Setup-tool/recomp/src/ui/camo_tab.cpp:57` | its own file |
| `ConsoleView` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/ui/console_view.h:47` | console_pages.cpp, console_pages.h, console_view.cpp and 3 more |
| `Drawing` | Around the game's own CG_DrawCrosshair (the game's thread): quads handed to nglListAddQuad meanwhile are the crosshair's. |  |  | `COD_3_WAW_Setup-tool/recomp/src/ui/crosshair_texture.h:26` | crosshair_texture.cpp, hud_overlay.cpp |
| `Hiding` | Around a game function whose 2D pictures are to be drawn nowhere (the scope's picture and reticle with that player's Scopes set to Mine or None, ui/hud_overlay.cpp; the game's thread): while one ... |  |  | `COD_3_WAW_Setup-tool/recomp/src/ui/crosshair_texture.h:38` | crosshair_texture.cpp, hud_overlay.cpp |
| `QuadSwap` | In nglListAddQuad's hook, before the list copies `quad` (r3): while Drawing, a quad sampling a picture this makes sharp is pointed at the sharp copy until this goes (after the copy). |  |  | `COD_3_WAW_Setup-tool/recomp/src/ui/crosshair_texture.h:52` | ultrawide.cpp, crosshair_texture.cpp |
| `HoldOrPress` | The F2 menu's section "Hold or press": the sprint button and the two Use times. |  |  | `COD_3_WAW_Setup-tool/recomp/src/ui/f2_hold_or_press.h:10` | f2_hold_or_press.cpp, hud_overlay.cpp |
| `GameConsole` | Thread-safe console model: output buffer + command history. |  |  | `COD_3_WAW_Setup-tool/recomp/src/ui/game_console.h:47` | cod3_app.cpp, cod3_app.h, cod3mp_app.cpp and 14 more |
| `GameConsoleDialog` | The drop-down window. | rex::ui::ImGuiDialog | ConsoleView | `COD_3_WAW_Setup-tool/recomp/src/ui/game_console.h:107` | cod3_app.cpp, cod3_app.h, cod3mp_app.cpp and 2 more |
| `GunChoiceSection` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/ui/gun_choice_section.h:16` | camo_tab.cpp, gun_choice_section.cpp |
| `HudOverlay` | **no comment yet** | rex::ui::ImGuiDialog |  | `COD_3_WAW_Setup-tool/recomp/src/ui/hud_overlay.h:81` | cod3_app.cpp, cod3_app.h, cod3mp_app.cpp and 2 more |
| `SettingsWindow` | **no comment yet** | rex::ui::ImGuiDialog | ConsoleView | `COD_3_WAW_Setup-tool/recomp/src/ui/hud_overlay.h:96` | its own file |
| `PortRows` | **no comment yet** | menukit::RowProvider | View | `COD_3_WAW_Setup-tool/recomp/src/ui/menus/cod3_menukit.cpp:154` | its own file |
| `VideoRows` | **no comment yet** | menukit::RowProvider | Note, View | `COD_3_WAW_Setup-tool/recomp/src/ui/menus/cod3_menukit.cpp:189` | its own file |
| `ControllerRows` | **no comment yet** | menukit::RowProvider | View | `COD_3_WAW_Setup-tool/recomp/src/ui/menus/cod3_menukit.cpp:218` | its own file |
| `FovRows` | fov: game/fov.h. | menukit::RowProvider | Engine, View | `COD_3_WAW_Setup-tool/recomp/src/ui/menus/cod3_menukit.cpp:246` | its own file |
| `KbmRows` | kbm: [acct2-bro] the player the keyboard and mouse play as (owner 02:18: "mouse and keyboard should be able to be switched to alternate players"; cod3_kbm_player, game/keybinds/binds.h KbmSlots, ... | menukit::RowProvider | View | `COD_3_WAW_Setup-tool/recomp/src/ui/menus/cod3_menukit.cpp:299` | its own file |
| `AimRows` | **no comment yet** | menukit::RowProvider | Note, View | `COD_3_WAW_Setup-tool/recomp/src/ui/menus/cod3_menukit.cpp:340` | its own file |
| `MovementRows` | **no comment yet** | menukit::RowProvider | Note, View | `COD_3_WAW_Setup-tool/recomp/src/ui/menus/cod3_menukit.cpp:375` | its own file |
| `GameRows` | **no comment yet** | menukit::RowProvider | Call, View | `COD_3_WAW_Setup-tool/recomp/src/ui/menus/cod3_menukit.cpp:420` | its own file |
| `Cod3Adapter` | **no comment yet** | menukit::Adapter | AimRows, ControllerRows, FovRows, GameRows, KbmRows, MovementRows and 4 more | `COD_3_WAW_Setup-tool/recomp/src/ui/menus/cod3_menukit.cpp:482` | its own file |
| `Frame` | Where the menus' 640x480 space of one player's view lands on the screen. |  |  | `COD_3_WAW_Setup-tool/recomp/src/ui/menus/cod3_menukit_draw.cpp:65` | its own file |
| `ProblemSink` | Hands every log line to the problem log. | spdlog::sinks::base_sink | ProblemLog | `COD_3_WAW_Setup-tool/recomp/src/ui/problem_log.cpp:296` | its own file |
| `ProblemLog` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/ui/problem_log.h:46` | cod3_app.cpp, cod3mp_app.cpp, console_pages.cpp and 2 more |
| `Trail` | The last positions of a dot, oldest first (a fixed ring, no allocation). |  |  | `COD_3_WAW_Setup-tool/recomp/src/ui/qte_spinner.cpp:44` | its own file |

## World at War

| Class | Its job | Base | Uses our classes | File | Used in |
|---|---|---|---|---|---|
| `WawApp` | **no comment yet** | rex::ReXApp |  | `COD_3_WAW_Setup-tool/recomp_waw/src/waw_app.h:13` | main.cpp, waw_app.cpp |
| `Listener` | The window's keys, mouse buttons and wheel, the PC way, during gameplay (the game reads mouse counts: waw_mouse.h), while the window has focus and the F2 window isn't using the input. | rex::ui::WindowInputListener |  | `COD_3_WAW_Setup-tool/recomp_waw/src/waw_keys.h:45` | its own file |
| `Listener` | The window's mouse: holds the pointer (relative mode, else re-centering) while the game reads mouse counts, the window has focus and the F2 window isn't using the input, and hands the motion to ... | rex::ui::WindowInputListener | PointerCapture | `COD_3_WAW_Setup-tool/recomp_waw/src/waw_mouse.h:37` | its own file |
| `Frame` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp_waw/src/waw_native_side.cpp:331` | its own file |
| `Painter` | The presenter paints a picture on the thread that hands it over, and for Call of Duty 3 that held the game's thread for about a third of a second a frame (its side120b). |  |  | `COD_3_WAW_Setup-tool/recomp_waw/src/waw_native_window.cpp:94` | its own file |
| `WindowSizeListener` | **no comment yet** | rex::ui::WindowListener |  | `COD_3_WAW_Setup-tool/recomp_waw/src/waw_native_window.cpp:280` | its own file |
| `Script` | One builtin call: the context the VM called us with, and the script instance. |  |  | `COD_3_WAW_Setup-tool/recomp_waw/src/waw_tu7.cpp:293` | its own file |
| `StanceFixIdleScope` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp_waw/src/waw_tu_fixes.cpp:158` | its own file |

## Call of Duty 4

| Class | Its job | Base | Uses our classes | File | Used in |
|---|---|---|---|---|---|
| `Swap` | Lives around one CL_MouseMove call. |  |  | `COD_3_WAW_Setup-tool/recomp_cod4/src/cod4_ads.h:17` | cod4_ads.cpp, cod4_mouse.cpp |
| `Cod4App` | **no comment yet** | rex::ReXApp |  | `COD_3_WAW_Setup-tool/recomp_cod4/src/cod4_app.h:13` | cod4_app.cpp, main.cpp |
| `Audit` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp_cod4/src/cod4_census.cpp:241` | its own file |
| `TurnTest` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp_cod4/src/cod4_mouse.cpp:334` | its own file |
| `Listener` | The window's mouse: holds the pointer (relative mode, else re-centering) while the game reads mouse counts and the window has focus, and hands the motion to the game. | rex::ui::WindowInputListener | PointerCapture | `COD_3_WAW_Setup-tool/recomp_cod4/src/cod4_mouse.h:36` | cod4_app.cpp, cod4_mouse.cpp |
| `Frame` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp_cod4/src/cod4_native_side.cpp:375` | its own file |
| `Painter` | The presenter paints a picture on the thread that hands it over, and for Call of Duty 3 that held the game's thread for about a third of a second a frame (its side120b). |  |  | `COD_3_WAW_Setup-tool/recomp_cod4/src/cod4_native_window.cpp:90` | its own file |

## Call of Duty 2

| Class | Its job | Base | Uses our classes | File | Used in |
|---|---|---|---|---|---|
| `Cod2App` | **no comment yet** | rex::ReXApp |  | `COD_3_WAW_Setup-tool/recomp_cod2/src/cod2_app.h:16` | cod2_app.cpp, main.cpp, main_mp.cpp |
| `Listener` | The window's keys and mouse, above the SDK's keyboard/mouse driver (Cod2App::OnPostSetup): a key or button it takes doesn't reach the driver, so it doesn't press a controller button as well. | rex::ui::WindowInputListener | PointerCapture | `COD_3_WAW_Setup-tool/recomp_cod2/src/cod2_pc_input.h:56` | cod2_app.cpp, cod2_pc_input.cpp |
| `Timed` | Adds the time from its creation to its end to one part, when the test is on. |  |  | `COD_3_WAW_Setup-tool/recomp_cod2/src/game/frame_time.cpp:156` | its own file |
| `Frame` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp_cod2/src/game/native_capture.cpp:132` | its own file |
| `CompareDrawer` | The presenter's drawer: the latest native picture right of the line | rex::ui::UIDrawer |  | `COD_3_WAW_Setup-tool/recomp_cod2/src/game/native_compare.cpp:130` | its own file |
| `CompareKeys` | The keys (render/native_compare.h) | rex::ui::WindowInputListener |  | `COD_3_WAW_Setup-tool/recomp_cod2/src/game/native_compare.cpp:242` | its own file |
| `Frame` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp_cod2/src/game/native_side.cpp:375` | its own file |
| `Cover` | 4z16: how much of the picture a draw covers as ngl_vk places it: up to 256 of its corners, through d.world and then d.view_projection (row vectors, as the game's c0-c3), the box of those in front ... |  |  | `COD_3_WAW_Setup-tool/recomp_cod2/src/game/native_side.cpp:3802` | its own file |
| `Painter` | The presenter paints a picture on the thread that hands it over, and for Call of Duty 3 that held the game's thread for about a third of a second a frame (its side120b). |  |  | `COD_3_WAW_Setup-tool/recomp_cod2/src/game/native_window.cpp:91` | its own file |

## Black Ops

| Class | Its job | Base | Uses our classes | File | Used in |
|---|---|---|---|---|---|
| `Bo1App` | **no comment yet** | rex::ReXApp |  | `COD_3_WAW_Setup-tool/recomp_bo1/src/bo1_app.h:14` | bo1_app.cpp, main.cpp |

## Call of Duty Classic

| Class | Its job | Base | Uses our classes | File | Used in |
|---|---|---|---|---|---|
| `CodClassicApp` | **no comment yet** | rex::ReXApp |  | `COD_3_WAW_Setup-tool/recomp_codclassic/src/codclassic_app.h:16` | codclassic_app.cpp, main.cpp, main_mp.cpp |

## Big Red One

| Class | Its job | Base | Uses our classes | File | Used in |
|---|---|---|---|---|---|
| `Constraints` | **no comment yet** |  |  | `bro/src/f2/shim/rex/cvar.h:20` | its own file |
| `Defined` | **no comment yet** |  |  | `bro/src/f2/shim/rex/cvar.h:43` | bro_f2_store.cpp |
| `SettingRows` | **no comment yet** | menukit::RowProvider |  | `bro/src/menus/bro_menus.cpp:323` | its own file |
| `BroAdapter` | the adapter | menukit::Adapter | RowProvider, SettingRows | `bro/src/menus/bro_menus.cpp:413` | its own file |
| `Area` | Where the menus' 640x480 space lands on the screen: the screen's 4:3 part in the middle, where the game's own 2D (its HUD and menus) is drawn (ngl_present.c), so the page sits where the game's ... |  |  | `bro/src/menus/bro_menus_shown.h:27` | bro_menus.cpp, bro_menus_draw.cpp |

## Finest Hour

| Class | Its job | Base | Uses our classes | File | Used in |
|---|---|---|---|---|---|
| `Choices` | rows made here A combo whose choices are made while the game runs (the monitors, their modes): values and names as strings. |  |  | `fh/src/f2/fh_f2.cpp:84` | its own file |
| `Constraints` | **no comment yet** |  |  | `fh/src/f2/shim/rex/cvar.h:19` | its own file |
| `SettingRows` | **no comment yet** | menukit::RowProvider |  | `fh/src/menus/fh_menus.cpp:321` | its own file |
| `FhAdapter` | the adapter | menukit::Adapter | RowProvider, SettingRows | `fh/src/menus/fh_menus.cpp:411` | its own file |
| `Area` | Where the menus' 640x480 space lands on the screen: the screen's 4:3 part in the middle, where the game's own 2D (its HUD and menus) is drawn (fh_draw.c set_viewport), so the page sits where the ... |  |  | `fh/src/menus/fh_menus_shown.h:26` | fh_menus.cpp, fh_menus_draw.cpp |
<!-- generated: end -->
