# ngl_side parts

`ngl_side.cpp` (the native renderer side of CoD3, 39,420 lines) was split by topic on 2026-12-21. The code in every
part is unchanged: `ngl_side.cpp` includes the parts in order, so they still build as one translation unit and the
program is the same. Each part closes and reopens the namespaces (and `#if defined(COD3_NGL_VK)`) it sits in, so a
reader can see where its code lives.

Phase 2 (next): each part becomes a real `.cpp`/`.h` pair with small, plainly named classes, one part at a time.

| Part | Lines | What it holds |
|---|---|---|
| `01_settings_switches_1.inc` | 1595 | The renderer's settings switches (REXCVAR_DEFINE_*), first half: display options and debug switches. |
| `02_settings_switches_2.inc` | 1193 | The renderer's settings switches, second half, and the hooks into server_step and post_effects. |
| `03_guest_memory_reads.inc` | 758 | Safe reads of the game's (guest) memory: Readable, GameData, physical addresses. |
| `04_xenos_texture_decode.inc` | 1107 | Decoding Xbox 360 (Xenos) textures on the CPU: formats, DXT blocks, untiling, packed mips. |
| `05_material_pass_binding.inc` | 1303 | Which textures and samplers each material pass binds; kept-light cells; pass logs. |
| `pass_constant_table.inc` | 110 | Class PassConstantTable: which value each register of a shader takes, for a pass the game has not drawn yet. |
| `06_foliage_and_stale_blocks.inc` | 1021 | Foliage materials (diffuse, wind sway) and the stale-block checks. |
| `look_source.inc` | 102 | Class LookSource: which of a material's two shaders (with or without sun shadows) says how a model looks. |
| `07_material_pass_readers.inc` | 1571 | Readers for each kind of material pass (fabric, arm skin, metal, detail, vehicle, K98, plain body). |
| `08_sun_and_model_lights.inc` | 2386 | The sun state, model lights, light keys and how a draw takes its lights and pass values. |
| `09_debug_show_nodes.inc` | 479 | Debug drawing of surfaces, grass and trees, texture stats. |
| `10_list_send_and_strings.inc` | 738 | Reading NGL's lists at nglListSend: scenes, lists, string (text) nodes. |
| `11_textures_and_cubes.inc` | 908 | Making ngl_vk textures from game textures, cube maps, lightmap checks. |
| `12_depth_order_and_draw_distance.inc` | 1089 | Depth order checks, draw distance, rebasing, quad and pixel centres, depth ties, far clamp/fade, world band. |
| `13_frame_probes.inc` | 1268 | Per-frame probes and traces (depth probe, frame kinds, tr8 checks). |
| `14_mesh_build.inc` | 656 | Building meshes from the game's vertex and index buffers: formats, geometry, tessellation. |
| `15_marks_and_world_lights.inc` | 1118 | Impact marks, wheel marks, world lights and their corners. |
| `odd_light_notes.inc` | 42 | Class OddLightNotes: names moving lights holding a value that isn't a finite number. |
| `16_surface_corners.inc` | 1009 | Per-surface vertex 'corners' for each old material class (simple, alpha, metal, fog, flag). |
| `plain_meshes.inc` | 370 | Bullet tracers, lights' squares and beams, and polygons: one mesh class of the game's, read and drawn in each player's view. |
| `17_skinning_and_pose_watch.inc` | 597 | Skinned surfaces (bones) and the pose watch. |
| `tree_view_detail.inc` | 69 | Class TreeViewDetail: how near each tree is to one player's view, which picks its detail. |
| `18_trees_leaves_grass.inc` | 1694 | Trees, leaves and grass meshes. |
| `19_tree_draws_and_texture_census.inc` | 818 | Tree draws, tree shadows, material survey and texture census. |
| `20_lights_and_draw_watch.inc` | 907 | Cull modes, set lights, simple node lights, the draw watch. |
| `21_water_and_primitive_census.inc` | 1448 | Water, solid-lap logs, primitive census, fade wires. |
| `world_light_gates.inc` | 127 | Class WorldLightGates: which moving lights reach a surface of the world. |
| `scene_cameras.inc` | 182 | Class SceneCameras: which 3D scene is the world, and each scene's camera. |
| `front_scene_arms.inc` | 80 | Class FrontSceneArms: the first-person arms' skeleton and poses, read for the gloves (`game/ngl_gloves.h`). |
| `22_solid_draws.inc` | 3558 | SolidDraws: one 3,600-line function that turns the frame's solid nodes into draws (the first to break up in phase 2). |
| `23_shadows_and_painter.inc` | 975 | Aim shadow, shadow lookup, the Painter and showing the picture. |
| `23b_picture_queue.inc` | 192 | Handing finished pictures to the window: each waits in an image of its own until its show time (`../picture_queue.h`, `../window_pictures.h`). |
| `24_menu_blur_vulkan_start_post_effects.inc` | 1506 | Menu blur, starting ngl_vk, colour lookup, glow, depth of field, viewport cuts. |
| `sky_glow_node.inc` | 52 | Class SkyGlowNode: one view's sky glow, kept as the game's render job draws it. |
| `25_frame_limits_and_flicker.inc` | 1265 | Limits, flicker checks and frame notes. |
| `26_frame_dump.inc` | 949 | Dump: writing a frame's lists and pictures out for checking. |
| `27_shader_saves_and_sky_draws.inc` | 1491 | Saving shaders, device textures, mesh probes, the sky. |
| `28_effect_keep.inc` | 692 | Keeping effect draws: heat haze and effect placement. |
| `effect_corner_reader.inc` | 32 | Class EffectCornerReader: one effect corner's bytes as plain numbers. |
| `effect_corners.inc` | 170 | Class EffectCorners: an effect draw's corners. The game's thread copies them, the drawing threads do the math. |
| `29_effect_draws_tracers_rain.inc` | 690 | Effect, tracer and rain draws. |
| `30_resource_forgetting_and_worker.inc` | 825 | Forgetting freed textures and resources, new-level resets, the worker thread. |
| `31_host_draw_logs.inc` | 1543 | cod3_debug_host_draws: logs of the host's draws. |
| `32_vulkan_check_and_frame_hooks.inc` | 927 | The Vulkan check, matched screenshots, list-send hook. |
| `33_model_light_keep_and_draw_hooks.inc` | 857 | Keeping model lights between frames and the Direct3D draw hooks (OnPass, OnDraw). |
| `game_surfaces_unseen.inc` | 30 | Whether the game's own surface draws can be left out (`game/surface_passes.h`). |

## solid_threads/: a frame's solids made on several threads

With four players a frame holds some 4000 solids. SolidRuns cuts the list into parts of neighbouring solids, several
threads make them side by side, and the parts are joined in the list's order. The picture is the same as from one thread.

| File | Class | What it is |
|---|---|---|
| `solid_runs.inc` | SolidRuns | Shares out a frame's solids, joins the parts, and shares out other work of the drawing thread (SideBySide). |
| `solid_workers.h` | SolidWorkers | The helper threads. They sleep between frames. |
| `solid_part.inc` | SolidPart | What one part of the list hands on besides its draws. |
| `frame_answers.h` | FrameAnswers, SolidRunScope | One thread's answers for this frame's solids, read without a lock. |
| `solid_answers.h` | SolidAnswers, SharedAnswers | The same answers shared by all threads, so that each is asked for once a frame. |
| `renderer_turn.h` | RendererTurn | One thread at a time in the renderer and its caches. |
| `draw_notes.inc`, `suns_seen.inc`, `lent_cubes.h` | DrawNotes, SunsSeen, LentCubes | What a solid passes on to later ones, kept for each part and joined. |
| `draw_list_check.inc` | DrawListCheck | Compares two lists of draws byte by byte (`cod3_debug_solid_threads_check`). |
| `log_count.h` | LogCount | A total for the log only. |
| `impact_mark_log.inc` | ImpactMarkLog | The log's line about the impact marks, counted only while it is written. |

A cache that several threads ask must be asked through SolidAnswers. Never hold a RendererTurn while working something
out: every other thread waits for it.

## hd_pictures/: HD textures without a freeze

Reading and unpacking one HD picture takes 10 to 350 ms. Worker threads do it (`game/texture_loading/`), ahead of need.
What the player sees: nearly always the HD picture at once; otherwise the game's own texture, for the moment until the HD
one is ready. Never a wrong or a missing one. A level's first picture waits until all its HD pictures are there.

| File | Class | What it is |
|---|---|---|
| `hd_pictures.inc` | HdPictures | The pictures in graphics memory and those on their way. MakeTexture (part 11) asks it. |
| `pictures_ahead.inc` | PicturesAhead, CopyRoom | Finds out, on a worker, which picture a texture needs when the game has loaded it. |
| `hd_picture_recipe.inc` | HdPictureRecipe, PackPictureFile, OriginalAlpha, AlphaRule | Turns a pack's file into the picture the renderer takes. |
| `texture_pack.inc` | TexturePack, PackRules | Which file replaces which texture, and which may be used in a match. |
| `graphics_memory.inc` | GraphicsMemory | How much of the graphics card's memory HD pictures may fill. |

Beside them: `game_texture_reader.inc` (GameTextureReader) copies a texture out of the game's memory, `game_packed_texture.inc`
(GamePackedTexture) puts its blocks in order, and `game/texture_announcements.cpp` hears from the game which textures it
has just loaded or is about to give back.

A step that runs on a worker never reads the game's memory: it gets a copy. A picture that comes as packed blocks needs
no other change: give its PreparedTexture the layout kBc1, kBc2, kBc3 or kBc7.

## records/: the game's records as plain values

The console keeps its data in the opposite byte order, at addresses of its own. One class for each kind of record reads
those bytes, in one place, and gives plain values. Drawing code asks the class; it doesn't swap bytes, add offsets or
name a console address.

| File | Class | What it is |
|---|---|---|
| `records/texture_list.inc` | TextureList, TextureSlot | A material's textures: `for (const TextureSlot& slot : TextureList(base, material))`. |
| `records/material_maps.inc` | MaterialMaps | Which of those textures is the color map, the normal map, the lightmap and so on. |
| `records/sampler_parameter.inc` | SamplerParameter | A shader parameter that names a texture: its name and its sampler state's text. |
| `records/game_texture.inc` | GameTexture | A texture object: its size, format and name. |
| `records/text_answers.inc` | TextAnswers | What a text in the game's data says, worked out once for each text. |
| `records/record_shelf.h` | RecordShelf | Records already read for this frame, so four views read each only once. |
| `records/texture_list_log.inc` | | The log of a material's textures (debug settings only). |

For a new kind of record:

1. Write one class like TextureList. Its private Record reads the bytes; no other code knows the offsets.
2. Take the memory from normal C++ containers. Never assume where it lies, how large it is or how long a pointer is.
3. If the console's program itself must be asked for something, put the address in `game/console_places.h`.

## What a record in the game's drawing lists holds

Everything the game draws puts a small record (its "node") into a list of its scene. Every record starts the same way:

| Place | Holds |
|---|---|
| +0x00 | the record's kind (its function table) |
| +0x04, +0x08 | the next record, the sort key |
| +0x0C, +0x10, +0x14 | the object, the surface, the material |

What stands behind +0x14 depends on the kind, and most kinds end there. Measured in the game's own code on 2026-12-22, the
same in the campaign and in multiplayer:

| Kind | Bytes | +0x18 | +0x1C |
|---|---|---|---|
| Generic surface (made at 0x82145088 [cod3mp 0x8215CE50]) | 32 | shader state | technique |
| cdSimple | 28 | one byte that picks its vertex shader | behind the record |
| cdDynamicDecal (impact marks) | 28 | 0 | behind the record |
| cdWheelMark | 28 | never written | behind the record |
| cdWorld | 32 | a number of its own | one byte of its own |
| cdSimpleUVAnim | 96 | never written | never written |
| cdDecal, cdGun, cdGunSight, cdPropeller, cdSimplePrelit, cdBackground, cdWorldBlend, cdWater, cdFlag, cdSimpleAlpha, cdAirplaneMetal | 24 | behind the record | behind the record |

So only a generic surface has a shader state and a technique. In all other kinds something else stands there: the start of
the next record, or what an earlier frame left in the list memory. Read them only through `Solid::NodeWithPass()`
(`04_xenos_texture_decode.inc`), which gives 0 for every other kind. Reading them from an old kind crashed multiplayer on
Windows: `dev/agents/nglvk-oop/MULTIPLAYER-CRASH.md`. The records of trees and grass have not been measured.

A surface (the record at +0x10) is 0x70 bytes long and ends with the address of its format at +0x60. The format holds a
vertex's bytes (+0x00) and the address of its elements (+0x04). In most surfaces the format follows at once, at +0x70. In a
posed surface the list of its bones stands there, as 16-bit numbers. So take the format only from the address at +0x60:
bone numbers read as an address ended two campaign levels on Windows.
