// ngl_side/01_settings_switches_1.inc: part 1 of 33 of ngl_side.cpp, 1575 lines moved here unchanged (2026-12-21 split).
// Not compiled on its own: ngl_side.cpp includes every part in order, so all parts still form one
// translation unit and the program is the same. The namespaces below are the ones this code was in.


REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side, false, "cod3/Debug",
                    "Every 10 s for 80 s, draw the frame's 2D and its plain 3D surfaces with the native renderer "
                    "(ngl_vk) and save it beside the game's own screenshot (userdata/logs/screenshots/ngl-side-*); a "
                    "check for the native renderer")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// side119: the first step off the emulated GPU: the native picture made every frame, not only every 10 s
REXCVAR_DEFINE_BOOL(cod3_ngl_side_live, false, "cod3/Debug",
                    "Draw every frame with the native renderer (ngl_vk) too, besides the emulated GPU's picture; "
                    "the log says how long it takes (pictures are still saved only with cod3_debug_ngl_side)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// side124: off the emulated GPU (owner 2026-11-06 04:12: "We are using vulkan"): the plugin's host backend runs the
// game's GPU commands without drawing them, and ngl_vk draws every frame into the game's window (StartNativeVulkan)
// [acct2-bro] 2026-11-29 on by default (owner 01:49: "Nothing can be emulation anymore"): the native picture is the
// game's picture. nat1129 nat1 (03:05, Linux, 60 fps cap, with cod3_native_skip_game_draws): all 15 campaign levels
// loaded and played their walk with 0 errors and 0 crash lines each. cod3mp and Windows runs follow.
// [rexglue-native thread2] 2026-12-01 native-only (owner 2026-12-01: "emulation is no-longer a goal, we need native
// only"): the game always draws natively, so the switch is retired. It is kept only so a settings file or a command
// line that still has it loads without an unknown-setting warning; StartNativeVulkan drops a saved value
// (ResetToDefault, as console_budgets.cpp MigrateGrassSetting does). Nothing else reads it: whether native drawing
// started is NativeStarted() (ngl_side.h).
REXCVAR_DEFINE_BOOL(cod3_native_vulkan, true, "cod3/Display",
                    "Retired: the game always draws with its native Vulkan renderer (there is no other). A saved "
                    "value is dropped at the start")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
// [rexglue-native thread2] 2026-12-01 native-only: the test of the start's message (README: a forced no-Vulkan start).
// Pretends that one step of the native start failed, so each message can be seen on both systems without touching
// the PC's drivers. Command line only (kInitOnly), empty = off.
REXCVAR_DEFINE_STRING(cod3_test_native_vulkan_missing, "", "cod3/Debug",
                      "Test: act as if native Vulkan can't start, at the step named: loader, instance, surface, "
                      "device, features, plugin (the game shows the message and ends)")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
// side210: ngl_vk on the window's own Vulkan device (the SDK presenter's), so each picture reaches the window on the
// GPU, through the game's gamma table in a shader, instead of being copied back to the CPU, widened there and copied
// up again (the GPU wait before the copy and the fill were about 3 ms of each 8 ms frame of the game's main thread)
REXCVAR_DEFINE_BOOL(cod3_native_gpu_geometry, true, "cod3/Display",
                    "With cod3_native_vulkan, keep the models' corners in the GPU's own memory (copied in as they "
                    "change) instead of memory the GPU reads over the bus every frame (side220)")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
// [acct2-bro] 2026-11-13 rn71a: on by default (t70: with the worker, a player's frame with no cap went from 88-104
// to 220-236 fps on The Mace, 91 to 180-193 on St-Bert; t74: no smoke left out, the picture as close to the game's or
// closer, 0 errors). A window not drawn by Vulkan (Windows' D3D12) keeps ngl_vk on a device of its own, as before.
// [rexglue-native thread2] 2026-11-24 (SDK 0322): with the native picture shown, the presenter never scales it: in the
// moment between a window change and the next picture (drawn at the new size), the last one is shown at its own size,
// centred, cut off or with bars. Off: stretched for that moment, as before (a test's baseline).
REXCVAR_DEFINE_BOOL(cod3_native_present_exact, true, "cod3/Display",
                    "With cod3_native_vulkan, the window never scales the native picture: right after a resize, "
                    "until the next picture is drawn at the new size, the last one is shown at its own size "
                    "(needs SDK patch 0322; off: stretched for that moment)");
REXCVAR_DEFINE_BOOL(cod3_native_shared_device, true, "cod3/Display",
                    "With cod3_native_vulkan, draw on the window's own Vulkan device and hand each picture to the "
                    "window on the GPU, with no copy back to the CPU (off: copied through the CPU, as before "
                    "2026-11-13)")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
// side212: each native frame read from the game's lists and drawn on a thread of its own ("ngl worker") while the
// game's main thread goes on with the next frame. The game keeps two buffers of list memory and switches them in
// nglBeginFrame (0x82130808), so a frame's lists stay as they are until the frame after next begins, and its own render
// job reads them on another thread meanwhile. The worker is done before the next nglListSend goes on.
// [acct2-bro] 2026-11-13 rn71a: on by default (see cod3_native_shared_device)
REXCVAR_DEFINE_BOOL(cod3_native_worker, true, "cod3/Display",
                    "With cod3_native_vulkan, read and draw each native frame on a thread of its own while the game "
                    "goes on with the next frame (off: on the game's own thread, as before 2026-11-13)");
// side222 [acct2-bro] 2026-11-07: in native mode the host backend draws nothing, so the game's own Direct3D draws
// (on its render job's threads: 2.2 ms a frame in St-Bert, and the GPU commands thread that reads them, 52% busy) are
// work with no picture. This leaves them out; everything else the render job does (state, fences, interrupts, the
// swap) still happens. Not with cod3_debug_host_draws, which counts those draws.
// [acct2-bro] 2026-11-29 on by default with the native renderer (owner 01:49, nothing emulated): the emulated GPU
// commands of the game's own draws were work with no picture (nat1129 nat1: all 15 levels with it on, 0 crash lines)
REXCVAR_DEFINE_BOOL(cod3_native_skip_game_draws, true, "cod3/Display",
                    "With cod3_native_vulkan, leave out the game's own Direct3D draws, which nothing shows in native "
                    "mode (the default; off: the emulated GPU still runs them, for a check)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// side223 [acct2-bro] 2026-11-07 (found by acct2-cod3-fx): the effects (smoke, fire, dust, sparks) are kept from the
// game's own particle flushes, which its render job makes after nglListSend, so EffectDraws draws them one list late
// with the camera they were flushed with: last frame's, over this frame's world. Turning, the smoke swims against the
// world by one frame of turn. This draws a flush made with last frame's world camera with this frame's instead (the
// particles' places stay a frame old; anything flushed with another camera keeps its own).
// [rexglue-native thread2 fixes1207] 2026-12-07 r3: on by default (VMALIGN part A, switch 4: every drawn part at one
// moment; coordinator). Off: the effects keep the camera they were flushed with, as before.
REXCVAR_DEFINE_BOOL(cod3_native_effects_current_camera, true, "cod3/Display",
                    "With cod3_native_vulkan, draw the effects with this frame's camera, not the one they were kept "
                    "with a frame ago (off: as before)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native thread2 ssview] 2026-12-08 (helpers/ssview/SSVIEW.md): split screen keyed by view. The game builds
// each local player's view on its own (cod3mp 0x824483C0, once per player from RE_RenderScene): its own scene, fog,
// sun light set, shadow slot, entities, effects and glow lean. Natively three things were still one for the screen:
// (1) side223's camera swap knew one view, the scene with the most surfaces, which can change hands between frames
// (848 against 844 draws), so another player's smoke could be drawn through that player's camera; (2) the effects had
// no scissor, so a player's smoke or flash near the edge of their part spilled into the next part; (3) P16 #7 found a
// flush's fog by its camera, which (one list late) matched no world draw while that player turned, so it took player
// 1's fog. And (4) the sky glow was one for the whole screen: its blur reached across the parts, and its lean (the
// light shafts toward the sun) was dropped whenever the players' leans differed (P16 #16: ngl_vk had one lean). With this on each flush is kept with its player's part (CurrentScenePart),
// drawn under that part's scissor, moved to that player's camera (with cod3_native_effects_current_camera) and fogged
// as that player's world; each player's glow is made, blurred and added in its own part with its own lean, as the
// game's glow node per view does (ngl_vk_set_glow_views). One setting for the whole screen
// (no _p2.._p4: it only decides whether each player's own view is used). Off: as before. One player (every campaign
// frame): nothing changes, no flush is a split one and no glow view is given.
REXCVAR_DEFINE_BOOL(cod3_native_split_view_state, true, "cod3/Display",
                    "With cod3_native_vulkan and 2 to 4 players on one screen: each player's effects (smoke, fire, "
                    "flashes) stay in that player's part of the screen with that player's camera and fog, and the "
                    "sky glow is each player's own (its light shafts toward that player's sun); off: as before")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native] 2026-11-09 rn16: the game's rain (The Mace's storm), drawn natively by RainDraws
REXCVAR_DEFINE_BOOL(cod3_native_rain, true, "cod3/Display",
                    "With cod3_native_vulkan, draw the game's rain natively")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// side224 [acct2-bro] 2026-11-07 (measured by acct2-cod3-fx: native St-Bert shows frames with no smoke at all, 1-3 in
// a row, while the game flushes its effects every frame). OnListSend counts a list as sent before the game's
// nglListSend waits for the last list's render job, so that job's late particle flushes are counted with the new
// list: the frame drawn then finds none (or only some) of the last list's effects, and the next finds them mixed in.
// With this on, nglListSend's hook waits for the render job first (the wait the game itself does next), so every
// flush is counted with the list it belongs to and each frame draws a whole list's effects.
// [acct2-bro] 2026-11-12 rn62a (owner 23:40: "There's flicker with smoke effects. It becomes noticeable when above
// 60fps."): on by default. The shorter a frame, the more often the render job's flushes come after the next list is
// counted, and the frame drawn then has no smoke (EffectDraws counts those frames: its rn62a line). Every compare
// run since 11-07 has had this on; the native mode's own default had stayed off.
REXCVAR_DEFINE_BOOL(cod3_native_effects_whole_list, true, "cod3/Display",
                    "With cod3_native_vulkan, wait for the game's render job before counting the next list sent, so "
                    "each frame's effects are a whole list's (off: smoke can drop out for single frames)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native thread2 clocksweep] 2026-12-08 batch 2 (helpers/clocksweep/CLOCKSWEEP.md, root R1). The game's render
// job makes some of a frame's picture only after nglListSend: the particle flushes (smoke, fire, dust, sparks, muzzle
// flashes: KeepEffectDraw), the heat haze strip (KeepHeatHaze) and the rain (RainDraws), and it files the
// lights it kept (ApplyPendingKeeps). The native frame was drawn AT the list send, so it took those from the list
// before: every effect was drawn at the place its emitter had one drawn frame earlier, over this frame's world (side223
// only moved their camera). A vehicle's exhaust, a tank's muzzle flash and a running soldier's tracer trailed their
// parent by v x the frame's interval (5 units at 300 u/s and 60 fps, 10 at 30), varying with every frame's length: the
// owner's "flickering of effects attached to vehicles" (VEHFX). On the console the render job draws the list's world
// and its particles together. With this on, the frame is posted after the send once the list's own render job is done
// (the wait the game's next send does anyway, moved earlier: ngl_census.cpp), so the world and its effects, haze, rain
// and kept lights are one list, at one draw moment. Off: as before (the list before's).
REXCVAR_DEFINE_INT32(cod3_debug_effect_list, 0, "cod3/Debug",
                     "Log one fx4 line for each of the next N drawn frames: whether its effects are its own list's, "
                     "how many flushes and how many were moved to another camera (clocksweep/tools/sweepcheck.py; "
                     "0: off; setting it again starts again)")
    .range(0, 1000000)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native thread2] 2026-12-15 solids at the send: cod3_native_effects_same_list posted the whole frame after the
// render job, so the job and the native frame ran one after the other (mp_merv uncapped: 156 against 198 frames a
// second). Only the sky, effects, haze and rain come from that job. With this on the worker gets the frame at the send
// and waits for the job (frame_gate.h) only once the solids are built. One setting for the whole screen: every
// split-screen view is in the one frame. Only with cod3_ngl_model_light "game", whose solids read nothing the job keeps.
REXCVAR_DEFINE_BOOL(cod3_native_solids_at_send, true, "cod3/Display",
                    "With cod3_native_effects_same_list, build each frame's world while the game's render job makes "
                    "its effects, instead of after it (off: after it, slower)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_INT32(cod3_debug_solids_at_send_check, 0, "cod3/Debug",
                     "With cod3_native_solids_at_send, every Nth frame's solids are built again after the render job, "
                     "with the game's thread held, and compared with the early ones (0: off; slow)")
    .range(0, 1000000)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// 2026-12-22: the game's render job runs beside the game's main thread, as on the console (game/render_job.h). The
// light of shots in split screen needs game/mp/split_screen_lights.h (dev/agents/split-speed/WHY.md)
REXCVAR_DEFINE_BOOL(cod3_native_render_job_beside, true, "cod3/Display",
                    "With cod3_native_solids_at_send, let the game go on with its next frame while its render job makes "
                    "this frame's smoke, flashes, haze and rain (off: the game waits for the job, slower)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// 2026-12-22: a frame's solids are shared out over several threads (ngl_side/solid_threads/solid_runs.inc)
REXCVAR_DEFINE_INT32(cod3_native_solid_threads, 0, "cod3/Display",
                     "How many processor threads prepare each frame's world, the drawing thread included (0: as many "
                     "as suit this PC; 1: the drawing thread alone)")
    .range(0, 64)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_INT32(cod3_debug_solid_threads_check, 0, "cod3/Debug",
                     "With several solid threads, every Nth frame's solids are made again on one thread and compared, "
                     "and the time of both ways is logged (0: off; slow)")
    .range(0, 1000000)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_native_effects_same_list, true, "cod3/Display",
                    "With cod3_native_vulkan, draw each frame once the game's render job has made its effects, so "
                    "smoke, flashes, haze and rain are drawn with their own frame's world, not the frame before's "
                    "(off: as before)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// side228 [acct2-bro] 2026-11-08: the native caches are keyed by guest addresses and ngl_vk never freed anything, so a
// second level in one session could show the last level's textures and meshes where the new ones landed, and a few
// levels used up ngl_vk (2048 textures, 4M mesh corners). With this on: a texture or mesh whose description changed
// at the same address is made again, and everything is forgotten (ngl_vk_forget) before ngl_vk runs out.
// [acct2-bro] 2026-11-28 pools1128: on by default (#112 and the 11-28 audit: a level change drew the last level's
// meshes where new ones landed, and one mesh that didn't fit hid the world for the session). Every level load forgets
// the level before (once a load, the level named in the line), a mesh made again at the same place is made again, and
// running out of mesh room starts over. A texture's fetch constant is compared every time, on or off (TextureFor).
REXCVAR_DEFINE_BOOL(cod3_native_forget_level, true, "cod3/Display",
                    "With cod3_native_vulkan, forget the level before at each level load, notice meshes the game made "
                    "again at the same place and start over before the native renderer runs out of room")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native thread2] 2026-12-01 stuck0fix (AUDIT32 S1), proof build only, removed at landing: true leaves out
// the level-exit fence (OnLevelExit), as before, so one build shows both.
REXCVAR_DEFINE_BOOL(cod3_debug_level_exit_fence_off, false, "cod3/Debug",
                    "Proof runs: leave out the native renderer's level-exit fence (wait for the native worker and "
                    "forget the level's textures and meshes when the game leaves a level), as before (off: fenced)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [acct2-bro] 2026-11-28 pools1128 (#112: Night Drop held 2048 of 2048 native textures and wanted 2731, so every new
// one was drawn untextured in its debug color, pink among them): when the table is full, the texture drawn longest ago
// gives its number to the new one (ngl_vk.h ngl_vk_set_texture_reuse; the caches here forget it, OnTextureReused), and
// a texture made again at the same place gives its old number back (ngl_vk_texture_free). Off: as before, a texture
// past the table's room is not made.
REXCVAR_DEFINE_BOOL(cod3_native_texture_reuse, true, "cod3/Display",
                    "With cod3_native_vulkan, when the native renderer's texture table is full, reuse the texture "
                    "drawn longest ago for a new one (off: textures past the table's room are drawn without one)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [acct2-bro] 2026-11-28 pools1128 (debug): a surface whose color map couldn't be made natively is drawn in its
// material's debug color (a hash of the material: the look before 11-28, pink, green, ...) instead of a neutral grey.
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_missing_tint, false, "cod3/Debug",
                    "With cod3_native_vulkan, draw a surface whose texture couldn't be made in its material's debug "
                    "color instead of a neutral grey")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [acct2-bro] 2026-11-28 pools1128 (debug, for tests): N of ngl_vk's 2048 texture numbers taken by 1 x 1 textures
// nothing draws (never named, so never reused), again after every start over, so a short run fills the rest as
// Night Drop's ten minutes did (2731 wanted): the reuse, the refusals and the grey draws without playing a level out.
// [acct2-bro] 2026-11-28 pools1128 (debug, for tests): every frame's 2D made longer than ngl_vk's 8192 quads with
// quads nothing shows (no area, no color): 1, the 2D cut to 8192 as a player's would be; 2, not cut, so ngl_vk refuses
// the draw and the frame is drawn without its 2D. Either way the native picture must keep going.
REXCVAR_DEFINE_INT32(cod3_debug_ngl_side_2d_overflow, 0, "cod3/Debug",
                     "With cod3_native_vulkan, make every frame's 2D pass ngl_vk's 8192 quads (1: cut to them, 2: not "
                     "cut, the draw refused; 0: off)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [bo1-render] 2026-11-30 C12 (debug, for tests): ngl_vk's slots for draws with their own lights (point lights,
// irradiance rows, fabric, metal, water and the rest), 8191 since C12 (4096 before). 1 to 8190 holds a run to fewer,
// so the old 4096 and 8191 can be run side by side on one build; draws past it are drawn without them, as before.
REXCVAR_DEFINE_INT32(cod3_debug_draw_light_slots, 0, "cod3/Debug",
                     "With cod3_native_vulkan, at most this many draws a frame get their own lights (0: ngl_vk's "
                     "whole limit, 8191; 4096: as before C12)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_INT32(cod3_debug_ngl_side_texture_pressure, 0, "cod3/Debug",
                     "With cod3_native_vulkan, take this many of the native texture table's numbers with textures "
                     "nothing draws (tests of a full table; 0: off)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [acct2-bro] 2026-11-28 pools1128 v3 (debug): the level loads' count left out of the forget at a new level, so only
// the world's name tells it, as on a console whose SV_SpawnServer hook doesn't run (a test of the joiner's path)
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_world_name_only, false, "cod3/Debug",
                    "With cod3_native_vulkan, a new level is told by its world name alone (the load count left out)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native thread2 2026-11-24] (debug, 0 off) A native mesh is made once per (vertex, index) address (MeshFor).
// A surface whose buffer the game rewrites in place would keep its first shape natively (a lead from FrankHUN's
// CoD3Recomp, information only: tread strips rebuilt into small buffers each frame). Every N calls of MeshFor that find
// a cached mesh, its first 16 KB of vertices is hashed again and compared with the hash made with it; a line for each
// of the first 16 that changed, and a count every 600 changes.
REXCVAR_DEFINE_INT32(cod3_debug_ngl_side_mesh_stale, 0, "cod3/Debug",
                     "With cod3_native_vulkan, every N-th reuse of a cached mesh checks whether the game's vertex "
                     "bytes changed since it was made and logs the first ones that did (0: off)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native] 2026-11-09 (owner 11-08 13:31: "I'm seeing someblocks like stuff"; 11-09 09:35: "Native rendering
// should work"): the native picture was always drawn at 1280x720 and stretched to the window. It is now drawn at the
// size the game itself is drawn at for the window (the render plan: cod3_render_resolution, cod3_render_percent and the
// window's size), kept 16:9 like the native picture's 2D screen and camera. Chosen once, when ngl_vk starts
// (ChooseTargetSize); a resolution change while the game runs applies at the next start.
// [win-builds] 2026-11-30 res-fix C3: superseded by FollowWindowPicture (the picture is the window's); the help said
// otherwise, so it now says the setting is not read.
REXCVAR_DEFINE_STRING(cod3_native_resolution, "", "cod3/Display",
                      "Deprecated, not read: the native picture is always drawn at the window's own size, which "
                      "cod3_render_resolution sets (the window when windowed, the monitor's mode in fullscreen; "
                      "game/render_resolution.h). Kept so old settings files still load")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
// [acct2-bro] 2026-11-12 rn61a (owner 22:21: "the anti-aliasing doesn't seem very sharp, I believe the game has msaa
// 2x but we need to expand that to at least 16x"): the native picture had no anti-aliasing: ngl_vk draws one sample a
// pixel (the game's own 2x MSAA belongs to its 1040x624 picture). With this the picture is drawn N times larger each
// way than it is shown, and every shown pixel is the mean of the N x N drawn ones it covers (ngl_vk_output): 4 is
// 2 x 2, 9 is 3 x 3, 16 is 4 x 4 samples a pixel; a number between takes the step below. That smooths all a pixel
// holds: edges, foliage cut-outs, thin wires, sparkle on bumpy surfaces. The drawn size stayed within 7680x4320 (a
// 1920x1080 picture could have 16, a 2560x1440 one 9, a 3840x2160 one 4); since 2026-11-30 the card's own limit.
// The averaging is done where the picture is handed to the window on the GPU, so (rn61b) a value above 1 asks for
// that hand-over by itself, as
// cod3_native_shared_device does; it needs a window drawn by Vulkan (the F2 window's Native renderer row sets that).
// Where the hand-over can't be had the picture is drawn as before, and the log says so.
REXCVAR_DEFINE_INT32(cod3_native_antialiasing, 1, "cod3/Display",
                     "With cod3_native_vulkan: an older setting, kept for settings files that have it. 4 asks for 4x "
                     "MSAA, 9 or 16 for 8x (cod3_native_msaa, whichever is more), drawn at the picture's own size; "
                     "the picture is no longer drawn larger and shrunk (supersampling). Applies at the next start")
    .range(1, 16)
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
// [acct2-bro] 2026-11-22 rn113c (owner 11-22 08:38: "The gun models need some anti-aliasing", 08:39: "The in-game
// msaa needs to be improved", 08:43: the tree leaves): hardware MSAA for the native 3D scene (ngl_vk_set_msaa):
// the opaque meshes (the world, the guns, the characters) and every cut-out (leaves, fences, wires: their edges
// take their share of a pixel's samples) drawn with N samples a pixel and resolved; the grass, the blended draws,
// the effect layer, the post effects and the HUD drawn as before over the resolved picture (rn113a's grass with
// samples hung the GPU). Far cheaper than the supersampling above (which draws every pixel N times); the two go
// together.
REXCVAR_DEFINE_INT32(cod3_native_msaa, 4, "cod3/Display",
                     "With cod3_native_vulkan, MSAA for the 3D scene (models, the world, leaves) in samples a "
                     "pixel: 1 = none; 2, 4 or 8 (fewer where the GPU can't). Applies at the next start")
    .range(1, 8)
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
// [rexglue-native thread2] 2026-12-01 tr7 F1 probe (PRIVATE, removed before any landing; FOLIAGE.md section 13;
// ngl_vk.h ngl_vk_set_f1_probe): the names of the probe's switches, each off unless listed; empty (the default)
// changes nothing. "limit=N" caps the grass twin's patch draws a view.
#if defined(NGL_VK_F1_PROBE)
REXCVAR_DEFINE_STRING(cod3_debug_f1_probe, "", "cod3",
                      "tr7 F1 probe, comma-separated: validation, gpu_assisted, device_fault, checkpoints, grass_twin, "
                      "finite, no_vertex_textures, grass_list, pass_check, limit=N. Empty: off. At the next start")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

static uint32_t F1ProbeAsked(uint32_t* limit) {
  static const struct {
    const char* name;
    uint32_t bit;
  } kSwitches[] = {{"validation", NGL_VK_F1_VALIDATION},     {"gpu_assisted", NGL_VK_F1_GPU_ASSISTED},
                   {"device_fault", NGL_VK_F1_DEVICE_FAULT}, {"checkpoints", NGL_VK_F1_CHECKPOINTS},
                   {"grass_twin", NGL_VK_F1_GRASS_TWIN},     {"finite", NGL_VK_F1_FINITE},
                   {"no_vertex_textures", NGL_VK_F1_NO_VERTEX_TEXTURES},
                   {"grass_list", NGL_VK_F1_GRASS_LIST},     {"pass_check", NGL_VK_F1_PASS_CHECK}};
  const std::string list = REXCVAR_GET(cod3_debug_f1_probe);
  uint32_t switches = 0;
  *limit = 0;
  for (size_t at = 0; at < list.size();) {
    size_t end = list.find(',', at);
    if (end == std::string::npos) end = list.size();
    const std::string word = list.substr(at, end - at);
    at = end + 1;
    if (word.rfind("limit=", 0) == 0) {
      *limit = static_cast<uint32_t>(std::strtoul(word.c_str() + 6, nullptr, 10));
      continue;
    }
    bool known = false;
    for (const auto& s : kSwitches)
      if (word == s.name) switches |= s.bit, known = true;
    if (!known && !word.empty()) REXLOG_WARN("cod3: ngl side: tr7 F1 probe: no switch '{}'", word);
  }
  return switches;
}
#endif
// [acct2-bro] 2026-11-22 rn114 (owner 11-22 08:02: "ambient fog spawns too quickly ... with both the emulated gpu
// and native renderer"): CoD3 thins its new particles by the samples its effects drew the frame before (the effects
// governor: campaign 0x824181D8, cod3mp 0x82430048, g = clamp((samples - 666,667) x 5e-7, 0, 1) from an occlusion
// query; claude/acct2-bro/FOG-GOVERNOR.md). The GPU emulation answers that query with a stand-in 1000, so g stays
// 0 and nothing is ever thinned. With this on and the native renderer drawing, the query is answered with the
// native effect layer's samples (ngl_vk_effect_count, its half-size layer) scaled to the Xbox 360's layer (the
// game draws smoke, dust and fire into a target half its screen each way, rn44b: 520x312, one sample a pixel,
// for its 1040x624 picture); the game's own formula and its thinning go on from there. Off: as before.
REXCVAR_DEFINE_BOOL(cod3_native_fx_governor, true, "cod3/Display",
                    "With cod3_native_vulkan, the effects governor counts the native effect layer's pixels as the "
                    "Xbox 360 counted its effects (fog and smoke thin out as they fill the screen); off: the GPU "
                    "emulation's stand-in count, which never thins")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native] 2026-11-09 (owner 11-09 09:35: "Native rendering should work"): rn1's long native frames came with
// bursts of new textures, about 10 ms each, because ngl_vk copied every new texture to the GPU and waited for it on its
// own. With this on (ngl_vk_set_batched_textures) a frame's new textures wait in a staging buffer and go to the GPU
// with the frame's own commands, with no wait. The picture is the same; off is the old way, for comparing.
REXCVAR_DEFINE_BOOL(cod3_native_batched_textures, true, "cod3/Display",
                    "With cod3_native_vulkan, send a frame's new textures to the graphics card together with the frame "
                    "instead of one at a time with a wait each (fewer long frames when much comes into view at once)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// side215 [acct2-bro] 2026-11-07: the sky and the bright effects are about 1.4x brighter in the game's own picture
// than natively, a scale on every sky layer (NOTES 11-07 15:32). A color exponent bias on their render target
// (RB_COLOR_INFO bits 20-25: the shader's output x 2^bias) would do that and is in no NGL list. In native mode the
// host backend still walks the game's GPU commands, so this reads each of the game's draws' registers there.
REXCVAR_DEFINE_BOOL(cod3_debug_host_draws, false, "cod3/Debug",
                    "With cod3_native_vulkan: count the game's own draws by render target format, exponent bias and "
                    "blend (read from the GPU's registers) and by shader pair, logged every 10 s");
// [acct2-bro] 2026-11-14 rn92a: when each native picture reaches the window (owner 16:37: the vehicle and the player
// jitter together, in both renderers). The game draws a frame for the time its updates start (server_step.cpp's
// SubMsFrame: the view trace's rt) and the window shows it once the painter's tail is done; if that gap changes from
// frame to frame, whatever moves fast (a ride) is shown off even motion though it is drawn on it.
REXCVAR_DEFINE_INT32(cod3_debug_ngl_side_present_trace, 0, "cod3/Debug",
                     "With cod3_native_vulkan, log the first N pictures handed to the window: when each was handed "
                     "over and when its painting began and ended (steady-clock microseconds, as the view trace's rt), "
                     "and each picture dropped because the last was still being painted (0: off)")
    .range(0, 1000000)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [acct2-bro] 2026-11-14 rn92d: b72's trace (t115, the hostage jeep): each native picture was drawn on its frame's
// clock evenly (1.0% off even motion), but reached the window 2.9 to 6.2 ms after that clock (10th to 90th), varying
// with each frame's work, so as shown it was 9.6% off even motion (17% at 144): the vehicle and the player shaking
// together, in both renderers (the emulated GPU's swap goes through the same presenter). On: the worker holds each
// picture until its frame's clock plus a steady delay before handing it to the window, so the pictures are shown as
// evenly as they are drawn. 1: the delay follows the recent pictures (their 90th percentile, at most 20 ms); 100 and
// more: that many microseconds. A picture already later than that goes at once. Off (0, the default until tested).
// [acct2-main] 2026-11-28 1 by default (owner 14:25 "fix all these", 14:26 "any framerate without problems"; the
// frame-rate audit's N4), measured in one run each with it changed during the run (cod3_test_settings, acct2-main/fps
// fixD and fixD2): how far each picture's showing was from its frame's clock gap, on average, off then on: no limit
// 26.6 % then 7.2 % (fixD) and 11.4 % then 2.7 % (fixD2), 144 11.4 % then 2.2 %, 240 9.7 % then 2.3 %, 60 3.2 % then
// 1.3 %; the wait from a frame's clock to its showing changed by -1.7 to +3.8 ms. A few more pictures are left out
// while the last is still being painted (11 to 48 in 15 s at 120-240 fps; with no limit at about 260 fps, 4 % of them,
// fixE), each shown picture still on its own clock.
// The campaign only: cod3mp's frames have no frame clock (FrameClockNow 0), so there it does nothing. F2: VIDEO, next to
// the native renderer's MSAA.
REXCVAR_DEFINE_INT32(cod3_native_present_pacing, 1, "cod3/Display",
                     "With cod3_native_vulkan, show each picture a steady time after the moment it was drawn for, so "
                     "fast motion (a ride) looks even: 0 off, 1 the delay follows the recent frames, 100 or more that "
                     "many microseconds")
    .range(0, 50000)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_INT32(cod3_debug_ngl_side_arms, 0, "cod3/Debug",
                     "With cod3_debug_ngl_side, how the first-person arms (the front scene's skinned surfaces) are drawn "
                     "in the native picture: 0 as the rest, 1 plain white and unlit, 2 their texture unlit, 3 plain and "
                     "lit (to see where they land and what hides them)")
    .range(0, 3)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native] 2026-11-10 rn41s: how many compare pictures a debug run takes, and how often (owner 08:12: "take
// pictures all throughout the run"): each is the native picture and the game's own of the same moment (Dump). The
// defaults are the ones before (every 600 frames, 8 of them).
REXCVAR_DEFINE_INT32(cod3_debug_ngl_side_shot_every, 600, "cod3/Debug",
                     "With cod3_debug_ngl_side, a native picture and the game's own of the same moment every this many "
                     "frames (cod3_debug_ngl_side_shots of them)")
    .range(60, 100000)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_INT32(cod3_debug_ngl_side_shots, 8, "cod3/Debug",
                     "With cod3_debug_ngl_side, how many native pictures (each beside the game's own) a run takes")
    .range(1, 200)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// rn42m: each compare moment taken on this many frames in a row (each counts as one of cod3_debug_ngl_side_shots)
REXCVAR_DEFINE_INT32(cod3_debug_ngl_side_shot_burst, 1, "cod3/Debug",
                     "With cod3_debug_ngl_side, take each compare picture on this many frames in a row")
    .range(1, 16)  // [rexglue-native-render] 2026-11-11 rn48r: was 4; 8-16 in a row for the flicker checks
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native-render] 2026-11-11 rn48s: the game's compare picture of the frame the native one shows (main 15:00,
// from rexglue-native-fx 14:59: while the camera turns, the native picture N matched the game's N-1 better, and the
// game's sometimes repeated a frame). The game's picture was asked for at frame N's list send, before the game drew
// N, and taken whenever the screenshot thread got to it (the frame shown then: N-1, or a later one, or one twice).
// With this on it is asked for at the next list send, once the GPU has done every command the game sent before it
// (frame N's Swap included), and the game's thread waits until the file is written (TakeMatchedShot). Debug only:
// the frames after a picture come later (about the time a picture takes to save).
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_shot_matched, false, "cod3/Debug",
                    "With cod3_debug_ngl_side, the game's compare picture is of the frame the native one shows (the "
                    "game waits for it at the next frame); off: asked for at once, as before")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native] 2026-11-10 rn42j: pictures of live native frames in a row (owner 10:29-10:30: the grass and bushes
// "flicker with lighting", and smoke and dust, "mostly just the native renderer"). The compare pictures are drawn on
// the game's thread at the list send; these are the live frames as the worker draws and shows them, so what changes
// from one frame to the next can be seen. From frame cod3_debug_ngl_side_live_shot_at, this many in a row, again
// every cod3_debug_ngl_side_shot_every frames, three times (userdata/logs/screenshots/ngl-side-live-<frame>-vk.ppm).
REXCVAR_DEFINE_INT32(cod3_debug_ngl_side_live_shots, 0, "cod3/Debug",
                     "With cod3_native_vulkan and cod3_debug_ngl_side, save this many live native frames in a row as "
                     "shown (0: none), three times, cod3_debug_ngl_side_shot_every frames apart")
    .range(0, 120)  // [rexglue-native flicker 2026-11-16] was 30: a slow pan or a walk needs 1-2 s in a row (60-120)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_INT32(cod3_debug_ngl_side_live_shot_at, 1800, "cod3/Debug",
                     "The first live native frame cod3_debug_ngl_side_live_shots saves")
    .range(1, 1000000)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native flicker 2026-11-16] fl1: the game's picture of each live native frame cod3_debug_ngl_side_live_shots
// saves (the owner, 11-16 13:26: "Please also take a look at how their testing was done, particularly the flickering
// testing as it's still a problem with stuff"). The live frames are the worker's, as the window shows them; nothing
// showed the game's own picture of the same frames, so a part that changed for one frame natively could be ours or the
// game's (a swaying bush, a muzzle flash). With this and cod3_native_compare on (the emulated GPU draws the game's
// picture beside the native one), each live frame saved also gets the game's picture of the same frame
// (report-<date>-<time>-<frame>.png), taken as cod3_debug_ngl_side_shot_matched takes a dump's: at the next list send,
// once the worker has drawn the frame and the GPU has shown the game's, the game's thread waiting until the file is
// written (LiveMatchedAsk, TakeMatchedShot). Debug only: each frame saved this way comes about 0.4 s after the one
// before, so the game's clock runs on between them.
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_live_matched, false, "cod3/Debug",
                    "With cod3_native_compare and cod3_debug_ngl_side_live_shots, the game's own picture of each live "
                    "native frame saved, taken as cod3_debug_ngl_side_shot_matched takes it (debug: the game waits "
                    "for each)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native flicker 2026-11-16] fl2: a depth-tie (z-fighting) probe (the owner, 11-14 15:43: the hands and the
// gun's charging handle "fight for who's on top"). Each draw's depth is moved toward or away from the eye by
// cod3_debug_ngl_side_ztie_eps of the depth range (the same share at every distance), the way chosen by its kind (its
// mesh and texture) and turned over every frame: where two kinds' surfaces lie within about that much of each other,
// the one in front changes every frame, and live frames show those pixels blinking in step with the frames' parity
// (flicker_std.py's "alternating" count); the same frames with this off show what blinks without it. 1: every draw;
// 2: only the scene drawn in front of the world (the gun and the arms, rn90a's front scene). 0, the default: off.
REXCVAR_DEFINE_INT32(cod3_debug_ngl_side_ztie, 0, "cod3/Debug",
                     "A depth-tie probe: each draw's depth moved by cod3_debug_ngl_side_ztie_eps, the way set by its "
                     "kind and turned over every frame (1: every draw, 2: the gun and the arms only; 0: off)")
    .range(0, 2)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_DOUBLE(cod3_debug_ngl_side_ztie_eps, 0.00001, "cod3/Debug",
                      "cod3_debug_ngl_side_ztie's step, a share of the depth range (0 to 1)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_INT32(cod3_debug_ngl_side_ztie_salt, 0, "cod3/Debug",
                     "cod3_debug_ngl_side_ztie: another number deals the kinds' ways differently (a run with another "
                     "salt finds the ties between kinds the first one moved the same way)")
    .range(0, 1000000)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_shadow, true, "cod3/Debug",
                    "With cod3_debug_ngl_side, the sun's shadow in the native picture: the soldiers, props and trees "
                    "cast it and their sun is dimmed by it, as the game's sun cascades do")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// side127: a check of the native blur on its own, whatever the game asks for
REXCVAR_DEFINE_INT32(cod3_debug_ngl_side_blur, 0, "cod3/Debug",
                     "With cod3_native_vulkan, blur the 3D world behind the scenes drawn in front of it by this much "
                     "(percent; 0: only where the game blurs), to check the native blur")
    .range(0, 100)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// side134: the meshes' own normals (as Big Red One's native side reads them, skinned ones turned by their bones), so
// the lit models (the arms, the gun, the soldiers) are shaded smoothly as the game's vertex shaders do
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_normals, true, "cod3/Debug",
                    "With cod3_native_vulkan, light the models by their vertices' own normals (off: by each "
                    "triangle's, as before); read when a mesh is first drawn")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

// [acct2-bro] 2026-11-07 side165: the lightmapped world lit as the game's own pixel shaders do (their constant tables
// name everything; results/acct2-bro-tools/ps_names.py): the terrain's 141294CDC7C97127 and 478FCC79268D229F, the
// plain E72CD0D5E1523920 and B2367F8011B6042A and their bumped kin (6D703BD4597C9D00 ...) all light by
//   LightMap x (1 + 0.2 x the normal's up part) + COD_SHADOW_PROJCOLOR (the sun's color) x LightMap's alpha x N.L,
// the sun's way from COD_SHADOW_POSITION, then times the diffuse map (plus two nearby lights, LIGHT_COLOR1/2, and the
// specular maps, not drawn natively yet). So the lightmap's alpha is how much of the sun reaches there (side160-162's
// color x alpha was the wrong use of it), and the lightmap isn't doubled. (F38DD169E44123DB, which side161 took for the
// world's, is SpeedTree's fronds: samCompositeLeafMap, samSelfShadowMap, g_fDiffuseScale c16, g_vMaterialAmbient c17.)
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_world_light, true, "cod3/Debug",
                    "With cod3_native_vulkan, light the lightmapped world as the game's shaders do: the lightmap x "
                    "(1 + 0.2 x the normal's up part) plus the sun x the lightmap's alpha (off: the lightmap doubled, "
                    "as before 2026-11-07)");
// side167: whether the per-pixel lit models' normal and specular maps are used (to see what darkens Black Burn's
// tanks: side167 said not those, the same picture on and off)
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_bumped, true, "cod3/Debug",
                    "With cod3_native_vulkan, the per-pixel lit models (the gun, soldiers, vehicles) take their normal "
                    "and specular maps (off: their vertex normals only)");
// [rexglue-native] 2026-11-09 rn24: the uniforms as the game's fabric pixel shader (3BA30872B3955C23) draws them: its
// woven swatch folded in by the fabric mask, 0.51 x the diffuse with its sheen, and highlights from the sun and the
// nearest point light (ngl_vk.h fabric_mask). Read from the shader's own code (work folder rn21/SOLDIER-SHADERS.md);
// its light comes from the game's light block as before (0x82142360, uploaded unscaled by 0x82154DC0).
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_fabric, true, "cod3/Debug",
                    "With cod3_native_vulkan, the uniforms take the game's fabric look (the woven swatch by the "
                    "fabric mask, the sheen, highlights from the sun and the nearest point light; the view model's "
                    "sleeves 0.51 x the diffuse, the soldiers' own the sun never under the shadow's grey level; the "
                    "sun's color and place as their pass binds them); off: drawn as other bumped models");
// [rexglue-native] 2026-11-09 rn32: the soldiers' heads as the game's skin pixel shader (3949D29E09A78AA1) draws them:
// 1.215 x the diffuse where the skin is seen edge-on, highlights of power 68.528 masked by 0.4 x the specular map mixed
// 0.38 toward the noise swatch (at 11.018 repeats), and the sun as the uniforms' (ngl_vk.h noise_swatch). Read from the
// shader's own code (work folder rn9/dump/shader_3949D29E09A78AA1.ucode.frag) and its literals (rn29).
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_skin, true, "cod3/Debug",
                    "With cod3_native_vulkan, the soldiers' heads take the game's skin look (lighter where seen "
                    "edge-on, highlights masked by the noise swatch, the sun as their pass binds it); off: drawn as "
                    "other bumped models");
// [acct2-bro] 2026-11-15 rn95a: the view model's hands as the arms' pixel shader CDBAC6026B525050 draws them: the same
// skin as the heads' (cod3_debug_ngl_side_skin) with the numbers compiled into it, read from its pass's shader
// (ReadArmSkinPass): its color map x mix(c254.x, 1, s) x c254.xyz (the island's BAR: 1.142, and 1.142 1.05666
// 0.980978: a warmer, lighter hand), highlights of power c253.y masked by the specular map mixed c253.x (0.208) toward
// the noise swatch at (uv - 0.5) x c251.y (10.073) + 0.5. Read from the shader's own code (work folder
// rn9/dump/shader_CDBAC6026B525050.ucode.frag, its instructions 16-114). They were drawn as other bumped models.
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_arm_skin, true, "cod3/Debug",
                    "With cod3_native_vulkan, the view model's hands take the game's skin look (CDBAC6026B525050: "
                    "lighter where seen edge-on, its warm tint, highlights masked by the noise swatch); off: drawn "
                    "as other bumped models (as before)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native] 2026-11-09 rn34: the guns' metal as the game's pixel shader CFC45995D1294CCE draws it (the Springfield,
// the BREN): the normal map, Metal_Hue x the diffuse, the light x texture_brightness, highlights of SpecularPower and
// Reflection_Amt x the environment cube (read as a cube, ngl_vk_texture_cube), all times the specular map + the scratch
// map + the diffuse turned toward a blue-grey at the rim (ngl_vk.h metal_cube). Read from the shader's own code (work
// folder rn9/dump/shader_CFC45995D1294CCE.ucode.frag), its literals (rn20) and the material's values at its draws (rn22).
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_metal, true, "cod3/Debug",
                    "With cod3_native_vulkan, the guns' metal takes the game's look (its environment cube, scratch map, "
                    "hue and rim, the material's own brightness, reflection and highlight power); off: drawn shiny with "
                    "a flat environment map, as before");
// [rexglue-native-guns] 2026-11-11 rn49c: the game's metal shaders read their environment cube with gradients of their
// own (setGradientH/V before tfetchCube: two vectors across the reflection, of a length the shader holds: CFC45995's
// c252.x 0.13, 5CA91BD2's c31), which blurs the reflection to a smooth sheen (cube level ~3-4). Natively the cube was
// read at the level the screen gives (~0 on the near gun), a sharp mirror. In percent of the game's length (ngl_vk.h
// metal_cube_blur): 100 as the game; 0 as before.
// [acct2-bro] 2026-11-11: (it was 0 from 20:02 to rn50b: on the Forest's Springfield the blur measured worse, 12.0
// without it against 13.2 with it, the metal 6 of 255 too bright either way. The brightness was the compiled-in
// shader's numbers, rn50a. With them right, build b4 at 0 against 100: Mayenne's Thompson 7.73 -> 6.92, nightd's gun
// 5.70 -> 5.58 and its worst burst's flicker 26 -> 4 blocks, the whole pictures 5.93 -> 5.58, 3.29 -> 3.07 and 6.70 ->
// 6.67; only the Forest's rifle metal alone is worse, 8.18 -> 8.80.) 100 again: the game's amount.
REXCVAR_DEFINE_INT32(cod3_debug_ngl_side_metal_blur, 100, "cod3/Debug",
                     "With cod3_native_vulkan, the guns' reflection blurred as the game's shaders blur it, in percent "
                     "of the game's own amount (100: the shaders' amount, the default; 0: a sharp mirror)")
    .range(0, 800)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [acct2-bro] 2026-11-21 rn102: the blur's two ways as the game's metal shaders make them (ngl_vk.h
// metal_cube_game_gradients; CFC45995D1294CCE's instructions 12-15 and 58-90 read whole, and 687855C9BA600FC3,
// 5CA91BD2CD3CBA09, 565BDF8642BC64BC, D680A2FF7F96DC2E and CC31EB0C3D04DBEF the same): of unit length about the
// reflection, plus the base coordinates' screen slopes (getGradients). rn49c's had them 1 / |R.z| long.
// [acct2-bro] 2026-11-21 rn104: (bs184: 1 measured worse than 0 on Mayenne, Chambois and the island, better on
// the Forest) 1 now reads the cube as the emulator does (its cube fetch takes the register gradients as they are,
// against the direction over its longest part: ngl_vk.h; the signs +1 at a zero slope). x187, with the game's own
// levels, the guns' boxes 0 -> 1: the Forest 6.97 -> 5.48, Mayenne 3.37 -> 2.55, the island 6.69 -> 6.40,
// Chambois' Garand 6.00 -> 7.76. The Garand's pass is drawn with a lent cube (rn51b: its material names none, and
// the level's kept cube stands in for the one the game binds), so 1 leaves a pass with a lent cube as 0 draws it;
// 2 draws those as 1 too (a check for when the Garand has its own cube). (Read at the unit direction instead, up
// to 0.8 of a level blurrier: the island 4.57 and Chambois 6.02, the Forest 5.60 and Mayenne 2.97. That is not
// the emulator's read, so it is left out: what it gains on two levels is a difference elsewhere, still open.)
REXCVAR_DEFINE_INT32(cod3_debug_ngl_side_cube_gradients, 1, "cod3/Debug",
                     "With cod3_native_vulkan, 1 (the default): the guns' reflection blurred along the game's own "
                     "two ways (of the blur's length about the reflection, plus the coordinates' slopes), read as "
                     "the emulator reads it, but a pass drawn with a lent cube (the M1 Garand's) as 0; 2: those "
                     "too; 0: as before (longer where the reflection runs level)")
    .range(0, 2)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [acct2-bro] 2026-11-21 rn104 (RENDER-NOTES 11-11's open item: "the cube's levels as the game holds them against
// ngl_vk's upload"): a reflection cube's smaller levels. They were made from the top level, 2 x 2 averaged
// (BoxLevels), down to 1 x 1; the emulator reads the game's own (from the fetch constant's mip address, as many as
// its last level says; none when it has no mip address), so the blurred reflection (rn49c, rn102) reads other
// pictures natively. 1: the game's own (DecodeCubeLevels); 0: made, as before. Taken when a cube is made.
REXCVAR_DEFINE_INT32(cod3_debug_ngl_side_cube_levels, 1, "cod3/Debug",
                     "With cod3_native_vulkan, 1 (the default): a reflection cube's smaller levels are the game's "
                     "own; 0: made from its top level, as before. Taken when a cube is made")
    .range(0, 1)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [acct2-bro] 2026-11-12 rn54a: the texture census (TextureCensus) and a first test of the world's normal maps
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_texture_census, false, "cod3/Debug",
                    "With cod3_debug_ngl_side, log once for each material and way it is drawn every texture of the "
                    "material: the role its sampler's name gave it, whether the native draw binds it, and its "
                    "sampler's own state text (lines \"rn54a census\")")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_world_normal_map, false, "cod3/Debug",
                    "With cod3_native_vulkan, a test: the lightmapped world's normal map bends the normal that the "
                    "sun's part of its light sees (ngl_vk's world_normal_map, made for Call of Duty 2's world); off "
                    "(the default): the corners' normals, as before")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [acct2-bro] 2026-11-12 rn56a: the world's bump, step 1: the lightmapped world's normal as the game's shaders make it
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_world_bump, false, "cod3/Debug",
                    "With cod3_native_vulkan, a test: a lightmapped world surface whose pass's pixel shader reads a "
                    "normal map (it names NormalMap_Sampler and Normal_Scale) is lit by that map's normal as the "
                    "game's shader makes it (ngl_vk's world_bump_scale); off (the default): the corners' normals")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_INT32(cod3_debug_ngl_side_world_bump_frame, 0, "cod3/Debug",
                     "With cod3_debug_ngl_side_world_bump, a test of the normal map's frame: 1 its x the other way, "
                     "2 its y the other way, 4 x and y changed over (added together); 0 (the default): as read")
    .range(0, 7)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [acct2-bro] 2026-11-12 rn57a (debug, off by default): one frame's changes among the native draws. The owner, 16:47 to
// 17:20: objects flicker and "malform" all through Saint-Lo (a tree far off, the folding table and the fence section
// by the big tent). The compare pictures are drawn on the game's thread at the list send and held their shape; a
// native-mode run read one frame 14 surfaces short and drew two soldiers without their arms for that frame alone
// (tn1, frame 3605). Pictures of the live frames say where, not what. So each frame's draws are counted by kind (a
// mesh with a texture: how many, and their light summed), and a kind whose count or light differs from the frame
// before while the frame after is as the frame before again is logged: its mesh, its texture's name, where it
// stands and what changed (flicker::Note). rn57b: and each tree part's light against the frame before
// (WatchTreeLight: island's reeds lit bright for one frame, 2004 and 2805, where the game's stay dark).
REXCVAR_DEFINE_INT32(cod3_debug_ngl_side_flicker, 0, "cod3/Debug",
                     "With cod3_native_vulkan, log the draws that are gone, new or lit differently for one frame only, "
                     "and the trees' light when it changes (this many lines of each at most; 0, the default: off)")
    .range(0, 100000)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [acct2-bro] 2026-11-29 fk1 (debug, off): the owner saw flicker at 05:51 in our test runs and asked for draws that
// change only with the frame rate. Those runs ran at 53-57 fps against cod3_server_hz 60, so some drawn frames had
// no game update and some two. Each list
// taken keeps its frame's game updates (server_step's), and rn57a's judged frames are counted by the odd frame's
// updates: a draw made only in frames with an update shows as one-frame changes in the frames without one.
REXCVAR_DEFINE_INT32(cod3_debug_frame_kinds, 0, "cod3/Debug",
                     "With cod3_debug_ngl_side_flicker, every this many judged frames (0, the default: never) the log "
                     "counts rn57a's one-frame changes and the draws a frame by the frame's game updates (0, 1, 2+)")
    .range(0, 1000000)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native thread2] 2026-11-30 flicker1130 (debug, off; owner 14:50 "stop these band-aid fixes and find the root
// cause"): with cod3_debug_ngl_side_flicker, each draw also keeps the game's own light set for its object (the set the
// game built for this list, render parameters 0x8290F2B0; a digest of its lights' kinds and data) next to where native's
// light came from. A draw lit differently for one frame is then classed by native's path, whether the game's set
// changed too, and the frame's game updates (0, 1, 2+), and a gone/more one by whether the game's own surface count
// changed. Every this many judged frames a summary line (0, the default: off). ROOT-CAUSE.md in thread2/flicker1130.
REXCVAR_DEFINE_INT32(cod3_debug_flicker_trace, 0, "cod3/Debug",
                     "With cod3_debug_ngl_side_flicker: every this many judged frames, a summary of the one-frame "
                     "changes classed by the light's path, the game's own light set and the frame's game updates "
                     "(0, the default: off)")
    .range(0, 1000000)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native thread2] 2026-12-01 tr2 (debug, off): the second tracer (helpers/tracer2/DESIGN.md A-F). With
// cod3_debug_ngl_side_flicker on, rn57a's one-frame detector keys each draw by its view (the scene's draw order) as
// well as its mesh and texture, and every one-frame event is classed by its view, whether that view's camera was
// still over the three frames, and the mechanism that best explains it (an LOD swap at a switch depth, an instance
// hidden by the parity word, a soldier's detail class, the frustum's edge, or none of these). Judged frames that span
// a level load or a map restart are skipped. Every this many judged frames a summary: the frame's caps (the render
// list arena, kMaxNodes, kMaxScenes, kMaxDraws), the parity-hidden instances, the events by view, and the model
// detail values (r_lodscale, the refdef's detail scale, cod3_model_detail_distance) with the LOD picks by index, so
// a run at detail distance 1 and one at 4 show whether the setting changes anything. 0, the default: off.
REXCVAR_DEFINE_INT32(cod3_debug_flicker_trace2, 0, "cod3/Debug",
                     "With cod3_debug_ngl_side_flicker: rn57a's one-frame changes kept per view and classed by "
                     "mechanism (LOD swap, parity-hidden instance, soldier detail class, frustum edge), with a "
                     "summary of the frame caps every this many judged frames (0, the default: off)")
    .range(0, 1000000)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DECLARE(double, cod3_model_detail_distance);  // tr2: game/console_budgets.cpp (read for the summary only)
static uint64_t g_flicker_frame = 0;  // rn57a: the last frame flicker::Note counted (for rn57b's lines)
// rn57d: the frame's reasons (SolidDraws' counts) and its generic surfaces, kept for flicker::Note
static std::unordered_map<std::string, int> g_flicker_reasons;
static uint32_t g_flicker_surfaces = 0;
// [acct2-bro] 2026-11-12 rn57e: where each of SolidDraws' draws came from, by its index in the frame's draws
// (as g_draw_places), kept for flicker::Note. The texts are literals.
struct FlickerFrom {
  uint32_t object = 0, surface = 0, node = 0, model = 0;  // model: the object's +0x80
  uint32_t technique = 0;  // rn57j: the node's technique (+0x1C)
  const char* light = "";  // where its light came from (SolidDraws' light_source)
  const char* sun = "";    // and its sun (sun_source)
  bool old_class = false;  // rn57k: an old class's node (no technique of its own)
  uint32_t game_set = 0;     // flicker1130: the game's light set for the object (0: none)
  uint64_t set_digest = 0;   // flicker1130: its lights' kinds and data (0: none read)
  // [rexglue-native thread2] 2026-12-01 tr2 (cod3_debug_flicker_trace2; left at these values while it is off)
  int view = -1;              // the scene's draw order (census.scene_order): the view it was drawn in
  float depth = 0.0f;         // the object's view-space z (scene +0x170, as 0x8214C708 picks a LOD by)
  float dist = 0.0f;          // its distance from the view's eye
  bool edge = false;          // its bounding sphere near the edge of the view's frustum
  int lod_index = -1;         // its mesh in its base mesh's LOD table: 0 the base, 1.. table entry; -1 not known
  uint32_t lod_base = 0;      // that base mesh (game address), 0: not known
  uint32_t soldier = 0;       // a skinned draw's animated model (pose_blend's model), 0: not found
  int32_t soldier_class[3] = {-1, -1, -1};  // its detail classes (campaign +0xB8/+0xBC/+0xC0, cod3mp +0xB4..)
  uint32_t soldier_stamp = 0;               // campaign: the update that last animated it (+0xAC)
  bool soldier_latest = false;              // campaign: that stamp is the latest update's ([0x82A2ABC0])
  uint32_t soldier_armed = 0;               // its not-drawn-since-the-update word (campaign +0xC4, cod3mp +0xC0)
  bool front = false;  // [rexglue-native thread2] 2026-12-01 tr8: drawn in a front scene (the gun, the arms)
};
static std::vector<FlickerFrom> g_flicker_from;
// rn57f: counted for each draw whose node carries another technique than the one its material names
constexpr const char* kOtherTechnique = "(rn57f: their node's technique is not the one their material names)";
// [acct2-bro] 2026-11-12 rn58a (in testing, off by default): each list drawn one list send later, once the game has
// drawn it. The native side has read list N at its own list send, BEFORE the game's render job draws it (rn43i), so
// everything taken "as the game drew it" (a model's light, its pass's values, the effects' flushes) is the list
// before's, found again by the object's address or by its place; and a node's object is a record of one frame whose
// address comes round again for another model a few frames on (rn43c). The live frames show what that costs (tn4 to
// tn7, Saint-Lo standing: 2 to 22 frames in 84 differ from both their neighbors: a soldier in another pose or without
// his arms for one frame, sandbags lit bright for one frame, a crumpled shape on a fence). With this on, the list
// send takes list N's nodes (TakeScene, on the game's thread) and draws list N-1, which the game has drawn by then
// (the hook waits for its render job first, as with cod3_native_effects_whole_list): its objects' own values of its
// own frame, and its own effects. The whole frame is read and drawn on the game's thread before the list send goes
// on (the worker is not used: list N-1's nodes are written over as soon as the game starts list N+1). The picture
// is one frame later than without it. No compare pictures while it is on (the live frames only).
REXCVAR_DEFINE_BOOL(cod3_native_drawn_list, false, "cod3/Display",
                    "With cod3_native_vulkan, draw each frame one list send later, once the game itself has drawn "
                    "it, so every object takes its own light, pose and pass values of that frame (in testing)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native thread2 vmalign] 2026-12-07 part B (helpers/vmalign/VMALIGN.md section 6; namespace fadewire below):
// render-only fades that show a change of the game's own choice without a pop, timed in real milliseconds of the
// frame's render instant (the same length at any frame rate). Off by default until each one's proof row (VMALIGN.md
// section 7, V6) passes against the original look. One setting for the whole screen in split screen (the same rule for
// every player); the fades themselves are kept per player's view. Nothing goes back to the game.
REXCVAR_DEFINE_BOOL(cod3_native_fade_lod, false, "cod3/Display",
                    "With cod3_native_vulkan, a change of a model's level of detail (the game's own choice, at its own "
                    "distances) crossfades with a dither over 150 ms instead of popping (off: as the game)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_native_fade_lights, false, "cod3/Display",
                    "With cod3_native_vulkan, the point lights' places and colors move smoothly in every drawn frame "
                    "(40 ms) instead of stepping with the game's updates; a light switched on or off shows at once "
                    "(off: as the game)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_native_fade_model_light, false, "cod3/Display",
                    "With cod3_native_vulkan, a soldier's light from the light grid (the game's three strongest lights, "
                    "whose order swaps as he moves) eases over 60 ms instead of snapping (off: as the game)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_native_fade_tess, false, "cod3/Display",
                    "With cod3_native_vulkan and the nets drawn tessellated, a change of a net's tessellation level "
                    "morphs at 8 levels a second (two levels crossfaded) instead of snapping (off: as the game)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_INT32(cod3_debug_fade_log, 0, "cod3/Debug",
                     "With cod3_native_fade_lod: one \"fade1\" line for each level-of-detail crossfade that ends, its "
                     "length, the span and the longest frame interval in it (VMALIGN.md V6, dmcheck.py --fade-log), "
                     "at most this many (0, the default: none)")
    .range(0, 1000000)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native thread2] 2026-12-01 fix A phase 1 (FIX-A.md; fixa-p1/README.md). FOR THE PROOF RUNS ONLY: it goes
// at the landing together with the code "old" keeps (FIX-A.md phase 3; no switch for a correctness fix). Where a lit
// model's light comes from: "game", made at take time from its own list by the port of the game's own function
// (model_light.cpp; takelight::Take), per object and per view; "old", the light the game's render job last handed
// its object, found again by its address, place or model (KeepModelLight, GameLightFor), as before. tr8: in both
// programs; cod3mp's default stays "old" until its own parity runs pass (fixa-p1/MP-DIFF.md), "game" by this cvar
// for the 2P/4P game-vs-old pairs.
// [thread2] 2026-12-01 off ("old") until the same-moment A/B passes ([splitscreen] handover condition 4)
// [thread2 npclight] 2026-12-07 "game" by default in both programs (helpers/npclight/NPCLIGHT.md): the owner's NPC
// flicker is "old"'s light found again by address/place/model a list late (moving soldiers and draws entering the view
// take another draw's light or the light set's fallback for a frame). Same-moment A/B (cod3_debug_dual_light) and
// the A-B-A lane at 30/60/144/uncapped, Linux and Wine, SP and mp_merv: NPCLIGHT.md. "old" stays only as the A/B
// switch until FIX-A.md phase 3 deletes it with the keep code.
REXCVAR_DEFINE_STRING(cod3_ngl_model_light, "game", "cod3/Debug",
                      "With cod3_native_vulkan, a lit model's light: \"game\" made from its own frame as the game "
                      "makes it (fix A), \"old\" the one kept from the game's last draw of it (the A/B for the "
                      "proof runs; both programs, default game)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
namespace {
// cod3_ngl_model_light as one word, set once per list send on the game's thread (OnListSend), so the render job's
// OnDraw and the frame-building thread never read the string. Only "old" selects the old path.
std::atomic<bool> g_model_light_from_game{false};
void RefreshModelLightMode() {
  // tr8: cod3mp too (its default is "old"; "game" by the cvar for the MP pairs)
  const std::string mode = REXCVAR_GET(cod3_ngl_model_light);  // (short: no heap)
  g_model_light_from_game.store(mode != "old", std::memory_order_relaxed);
}
bool ModelLightFromGame() { return g_model_light_from_game.load(std::memory_order_relaxed); }
}  // namespace
// [acct2-bro] 2026-11-14 rn90a (see rebase:: by SceneCamera)
REXCVAR_DEFINE_INT32(cod3_native_rebase, 1, "cod3/Display",
                     "With cod3_native_vulkan, draw about the camera's place, so the depth stays exact far from the "
                     "map's middle (the gun and the hand holding it no longer take turns in front): 0 off, 1 the gun "
                     "and arms' scene, 2 every scene (in testing)")
    .range(0, 2)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [acct2-bro] 2026-11-13 rn83a: the models' light and pass values the game keeps as it draws, kept for the native
// draws at the next list send (see DeferKeep), so a frame drawn natively reads only what was kept up to its own send
REXCVAR_DEFINE_BOOL(cod3_native_deferred_keeps, true, "cod3/Display",
                    "With cod3_native_vulkan, the light and pass values the game keeps for each model as it draws are "
                    "taken in at the next list send (each native frame reads the list before's, never a mix); off: "
                    "taken in at once, under the lock the native worker reads them with")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [acct2-bro] 2026-11-21 rn106: see DrawnOffsets::Has
REXCVAR_DEFINE_BOOL(cod3_native_keep_offset_bits, true, "cod3/Display",
                    "With cod3_native_vulkan, whether a pass's value block has an offset listed is found by one "
                    "bit (off: by a walk of its list, as before; the same lists either way)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [acct2-bro] 2026-11-12 rn57j, rn57k: the owner 11-12 16:28 to 17:20: Saint-Lo's distant tree ("the greyish one
// in the middle that malforms") and the folding table by the tent, drawn for single frames as a pale striped
// shape. rn41q took a draw for a lantern's flame (unlit, blended by its alpha, cut to the flames' 8-frame strip)
// when its node's technique names standard_10, and for the glass when it names standard_7_1. Two kinds of draw
// matched that are neither:
//   - rn57j: the props' and guns' effect has a standard_10 of its own (the folding table `wood$tble_fldng_mtl_c`,
//     a grenade, the barbed wire, a Garand: rn57g), and whenever such a model came through without a normal map
//     it matched: the table on every frame, the guns and the wire on the frame they are first drawn (their
//     material's sampler list, +0x30, reads 0 until the game has bound it once: 0x82140898). The lantern's two
//     techniques have flags 1, the props' 0: bit 0 is what the game's node maker (0x82145088) puts in the
//     blended list.
//   - rn57k: the tree (`wood$oak_grn_d`, two of them) comes on an old class's node (cdSimple's), which has no
//     state (+0x18) or technique (+0x1C) of its own. What was read there named a standard_10 on the frames built
//     in one of the game's two frame memories and something else in the other (b22's log with this off: the
//     tree a flame on every other frame for stretches, 132 one-frame lines in 47 s in the view toward the tent).
// With this on (the default) a flame or glass is a generic node whose technique is flagged 1, and an old class's
// node is asked for no technique at all (nor for the shadow rows or foliage values its pass would bind). b21's
// and b22's runs: the flames counted in a frame go from 3 to 5 (changing) to the lanterns' own 2, and no block of
// 90 live frames pops at the tree any more.
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_unlit_blended_only, true, "cod3/Debug",
                    "With cod3_debug_ngl_side_unlit_effects, a draw is taken for a lantern's flame or glass only "
                    "when it comes on a generic node whose technique is a blended one, as the game sorts it; off: "
                    "by its technique's name alone, blended or not (props drawn as a striped shape for single "
                    "frames)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native thread 3] 2026-11-24 fl3: see WaitsForFirstBind
REXCVAR_DEFINE_BOOL(cod3_native_wait_first_bind, true, "cod3/Display",
                    "With cod3_native_vulkan, a model whose material the game hasn't drawn yet (its sampler list "
                    "reads 0) is left out for up to 2 frames until it has, so it isn't drawn for one frame without "
                    "its maps; off: drawn at once with a guessed color map, as before (a one-frame pop)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [acct2-bro] 2026-11-12 rn57k: a lit model whose own node has no sun (an old class's node has no state: the far
// oak again) took the last node's that had one (g_sun), so its light changed with the order of the draws: 4.19 on
// most frames, 0.84 or 3.6 on single ones (b22's log: 84 such lines in 47 s). With this on (the default) it takes
// the sun most nodes of the frame before had (g_common_sun), kept until another outnumbers it two to one.
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_common_sun, true, "cod3/Debug",
                    "With cod3_native_vulkan, a draw whose own node has no sun takes the one most nodes of the "
                    "frame before had; off: the last node's that had one, as before (its light changed with the "
                    "order of the draws)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [acct2-bro] 2026-11-12 rn53a: the gun metal mask's second texture when no sampler is named a scratch map
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_metal_second_mask, true, "cod3/Debug",
                    "With cod3_native_vulkan, a gun's metal whose material names no scratch map (nightd's Sten) "
                    "still gets the second texture the game's shader adds into its mask: the one texture of the "
                    "material left over beside its cube, normal, color and specular maps; off: none, as before")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native thread2] 2026-12-01 aniso-live PROOF ONLY (removed at landing): the old start-only global
// anisotropic sampler, for a same-build A/B
REXCVAR_DEFINE_BOOL(cod3_debug_aniso_live_old, false, "cod3/Debug",
                    "With cod3_native_vulkan: on, the Anisotropic filtering setting reaches the textures without the "
                    "game's own sampler text (lightmaps and the like) only when the native renderer starts, as "
                    "before; off (the default), at the next frame after a change. Proof switch")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [acct2-bro] 2026-11-12 rn52a: anisotropic filtering as the game's own renderer path does it (AnisotropyAsked)
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_anisotropy, true, "cod3/Debug",
                    "With cod3_native_vulkan, textures with smaller levels are filtered by the Anisotropic "
                    "filtering setting (anisotropic_override: 2x, 4x, 8x or 16x), as the game's own renderer path "
                    "filters them; read when the native renderer starts. Off: no anisotropic filtering, as before")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
// [acct2-bro] 2026-11-11 rn50a: two more of the guns' metal shaders read by their own numbers (ReadMetalPass)
// [acct2-bro] 2026-11-12 rn51b: the M1 Garand's metal (ReadMetalPlainPass)
// [acct2-bro] 2026-11-22 rn112 (x227-x230, defect D: the Kar98k's bolt and receiver drawn nearly black in
// multiplayer, grey steel in the game): its second material (samplers k98_n_Texture, k98_wood_color_Texture,
// k98_metal_mask_Texture) is drawn by the plain gun metal shader 873FA02EF5630720, which MetalPlainShape didn't know,
// and names its mask "metal_mask", which no sampler rule takes: so plain bumped, the color map's black. On by
// default; off: as before.
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_rn112, true, "cod3/Debug",
                    "The Kar98k's second material (multiplayer) drawn as gun metal: its pixel shader "
                    "873FA02EF5630720 read as the plain metal's, its *metal_mask* sampler as the mask; false: as "
                    "before (plain bumped, near black)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [acct2-bro] 2026-11-22 rn111: the bullets' shine (ReadShinyPass): on by default; off adds the environment as before
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_rn111, true, "cod3/Debug",
                    "The strength and tint of the shiny shader B0D2C2278FE3586C (the bullets on a belt, the shotgun's "
                    "shells) as the game has them; false adds the environment at full strength, as before")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [acct2-bro] 2026-11-22 rn110: multiplayer's guns (the trench shotgun's two metal materials, the MP44's): on by
// default; off draws them as before (the plain shiny path), to measure one against the other in one build.
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_rn110, true, "cod3/Debug",
                    "The gun metal shapes read on 2026-11-22 (multiplayer's trench shotgun and MP44) and normal maps "
                    "named _n<number>_; false draws those materials as before")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_metal_plain, true, "cod3/Debug",
                    "With cod3_native_vulkan, the M1 Garand's metal (the game's shaders 35841B3D12A90CA4 and "
                    "CC31EB0C3D04DBEF) takes the game's look: the level's reflection in its specular map, its "
                    "highlights and its normal map's depth; off: drawn without a reflection, as before")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_metal_floor, true, "cod3/Debug",
                    "With cod3_native_vulkan, the Thompson's metal (the game's shader 687855C9BA600FC3) takes the "
                    "game's look: its own rim, hue, highlights and reflection, and its mask's grey floor; off: drawn "
                    "shiny with a flat environment map, as before")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_INT32(cod3_debug_ngl_side_metal_own_numbers, 2, "cod3/Debug",  // [acct2-bro] 2026-11-12 rn53a: was 1
                     "With cod3_native_vulkan, a gun's metal shader with its material compiled in gives its own "
                     "reflection, highlight power, hue and rim. 2 (the default): the Springfield's D680A2FF7F96DC2E "
                     "and nightd's Sten's 565BDF8642BC64BC (with its normal map's depth); 1: the Springfield's "
                     "alone; 0: one table for all, as before")
    .range(0, 2)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native] 2026-11-09 rn36: the vehicles' detail-mapped metal as the game's pixel shaders C90DF51FF5AAF4F8 (in the
// sun's shadow range) and 8E7F713B9E3C1FAD (beyond it) draw it (The Mace's tank body): the Detail map folded into the
// normal at the material's repeat (15.2), highlights of its power (30) from the sun and the nearest point light, and
// the sun's color and place as the pass binds them, in the shadow range never under COD_SHADOW_GREYLEVEL and eased
// toward 1 by COD_SHADOW_FARZ x the view depth (ngl_vk.h detail_map). Read from the shaders' own code (work folder
// rn9/dump) and their constants at the game's draws (rn35b).
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_detail, true, "cod3/Debug",
                    "With cod3_native_vulkan, the vehicles' detail-mapped metal (the tank's body) takes the game's look "
                    "(its detail normal map, highlights of its own power, the sun as its pass binds it, never under "
                    "the shadow's grey level); off: drawn as other bumped models")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native] 2026-11-10 rn39: the bumped vehicle parts with a specular map as the game's pixel shaders
// B2E0DA0062DFF88D, 9A3D3175A6CAFE56 (treads) and 7D4E7CAD9503762D (wheels) draw them (The Mace's tank; rn39d: and
// their unshadowed passes beyond the sun's shadow range, BA59B7419D390DB8 / E470EE60FDF3D47D and the treads'): the
// sun's color and place as the pass binds them (B2E0DA00's in the shadow never under COD_SHADOW_GREYLEVEL and eased
// toward 1 by COD_SHADOW_FARZ x the view depth), the normal map's scale and the highlights' power as the material says
// (ngl_vk.h vehicle_bumped; ReadVehiclePass). Read from those shaders' microcode (work folder acct2-bro-shaders) and
// their constants at the game's draws (rn35b: B2E0DA00's c27 the sun's place, c28 its color 0.905 0.868 0.749, c29
// 0.001, c30 0.4, c31 1, c32 30).
// [rexglue-native] 2026-11-10 rn46m: the props (crates, boxes, merchandise: effect "standard_18", the game's pixel
// shader 9960D40B0F3CECA1, and "NoShadows_18", its pass beyond the sun's shadow range). Read at the game's draws
// (rn46w) and from the shader: the maps at (uv - 0.5) x c29 + 0.5; an "Overlay_Map_Texture" (stains) at its own scale
// (c32) and turn (c33, in turns) that darkens the color map (x a smoothstep of the overlay from c34 = 0.553 0.541
// 0.529 down to 0.059); the normal map's x and y x c30, its z from the unscaled ones; light = the nine rows + the
// pass's own sun (c28: the scene's sun as that object gets it, 0 0 0 for a crate in shade) x the shadow map x N.L +
// the nearest light; highlights of power c31 from the sun and that light, x the specular map. The light is the
// bumped vehicle parts' (ngl_vk's vehicle_bumped); the overlay is ngl_vk's overlay_map. Natively these were plain
// bumped draws under the scene's sun: lighter and more orange than the game's, lit where the game has them in shade.
// [rexglue-native] 2026-11-10 rn46p (a trial, off): the sun's shadow map drawn through the game's own shadow rows.
// rn46n: a prop's vertex shader takes c24-c27 (as drawn) as the rows from a world place to its shadow map: x, y,
// depth, w, the map read at (0.5 x / w + 0.5, 0.5 - 0.5 y / w), lit where depth / w >= the map's. The rows are all
// square to the sun's way but the depth's (so a place's x / w and y / w don't change along a sun ray), w grows along
// a level way, and the depth grows toward the sun: a light-space perspective map, fine near the camera. With this on,
// the frame's first prop's rows (when one is read) replace the native wide map's matrix for the whole frame (the
// depth turned to grow away from the sun, w - depth, as ngl_vk's map wants); without a prop in the frame, the wide map.
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_shadow_game, false, "cod3/Debug",
                    "With cod3_native_vulkan, a trial: the sun's shadow map is drawn through the game's own shadow "
                    "matrix (read from the first crate or box in view), not the native wide one")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native] 2026-11-11 rn46u (a trial within the trial, off): with cod3_debug_ngl_side_shadow_game, a lit
// draw whose pass binds no shadow rows (the NoShadows_N passes, the foliage) takes no shadow, as the game draws it
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_shadow_rowless, false, "cod3/Debug",
                    "With cod3_debug_ngl_side_shadow_game, a trial: objects whose own shader reads no shadow map "
                    "take no shadow")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native] 2026-11-11 rn47b: the width of a space in the game's text. Measured in the game's own picture
// against the native one (rn40/gaps.py, Saint-Lo's hint "Use ... to move and the mouse to look around.", frame 4200,
// 1280 wide): the gaps between words are 22 to 23 columns in the game's and 13 to 14 in the native one, every real
// space 8.8 columns wider, the letters and the line's start the same; the same is seen in St-Bert's "Find cover
// before taking more damage." (the game's gaps 20 to 21) and in Chambois' "MISSION FAILED" and its quotation. The
// native layout gave a space the space glyph's advance once (as Big Red One's lay_out does).
// rn47d: the rule, measured on two fonts: twice the space glyph's advance less one (font units, before the scale).
// The hint's font: the game's space is 8.6 columns wider than one advance of 9.67 columns (17/9 of it; with twice
// the advance, lvl x, the native gaps came out a column too wide, 23.3 against 22.4). The title's font (BE077A78,
// space advance 8, "PRESS START" at scale 0.45, 0.9 columns a unit): the gap is 12 columns with one advance, 19
// with two, 18 in the game's picture: 15 units, not 16. (The fonts' numbers: rn47c's lines in
// results/rexglue-native-nlog-b.txt: the space glyphs are w 9 xo -4 advance 8 and w 7 xo -3 advance 9.)
// [rexglue-native-render] 2026-11-11 rn48i (the release helper): the description says it acts only with
// cod3_native_vulkan, as the other cod3_debug_ngl_side_* switches' do.
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_text_space, true, "cod3/Debug",
                    "With cod3_native_vulkan, native text: a space is as wide as in the game's own picture (twice "
                    "the space glyph's advance less one)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native] 2026-11-11 rn47e (debug, off): the 2D quads that cover most of the screen (the hurt screen's red,
// fades, veils), each kind once: where, its colors, its +0x50..+0x5C words (z, flags, blend, the blend's argument),
// its scene and texture. The native side draws every quad alpha-blended in order; St-Bert's hurt screen comes out
// much heavier than the game's (pair-v-stbert-2400.jpg: mean green 15 against 26), so the game blends it otherwise.
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_screen_quads, false, "cod3/Debug",
                    "Log each kind of 2D quad that covers most of the screen (debug)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native-render] 2026-11-11 rn48k (debug, off until a run shows nothing of the world or the HUD is lost): the
// game's scene render (0x8214F770, decomp 82140000.c) draws a scene's lists, and its children, only when the scene has
// a color target (+0x328) or a depth target (+0x32C); a scene with neither is skipped whole (only 0x8213ECC0 runs).
// The native walk takes such a scene as one drawn to the screen ("a scene with no target counts too", at the top), so
// its quads show natively and not in the game. Suspect for Chambois' red flash drawn natively only (RENDER-NOTES.md,
// the section of 2026-11-11 10:37). The light's scenes (shadow casters) have a depth target only and stay taken.
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_scene_targets, false, "cod3/Debug",
                    "With cod3_native_vulkan, a scene with neither a color nor a depth target is left out with its "
                    "children, as the game's scene render does (debug)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native-render] 2026-11-11 rn48l: each 2D quad blended as the game's quad render sets it (0x82153BA0 ->
// 0x82153538, decomp 82150000.c; QuadBlendOf below): additive where the game adds (+0x5C 01C00000: source alpha, one;
// the compass's glow at a level's start, The Mace frames 1014-1019), opaque where its blending is off (the opaque
// list's quads). Needs ngl_vk's NGL_VK_QUAD_ADD; without it nothing changes.
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_quad_blend, true, "cod3/Debug",
                    "With cod3_native_vulkan, each 2D quad is blended as the game's quad render sets it (added where "
                    "it adds, opaque where its blending is off); off: every quad alpha-blended")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native] 2026-11-11 rn46v (debug, off): shows which draws those are, for a picture to be read by eye
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_shadow_rowless_mark, false, "cod3/Debug",
                    "With cod3_debug_ngl_side_shadow_game: objects whose pass binds no shadow rows are drawn in "
                    "plain magenta (debug)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_props, true, "cod3/Debug",
                    "With cod3_native_vulkan, the props with an overlay map (crates, boxes) take the game's look (the "
                    "sun as their pass has it for each object, the overlay's stains, their own normal scale and "
                    "highlight power); off: drawn as other bumped models")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native thread2 helper turretmg] 2026-12-07: NoteUntakenKind (the note there)
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_kinds, false, "cod3/Debug",
                    "With cod3_native_vulkan, log once each node kind the game draws that the native side takes into "
                    "no list (its vtable and Render; a check that no kind is left out without a word)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_vehicle, true, "cod3/Debug",
                    "With cod3_native_vulkan, the vehicles' bumped parts (the tank's treads and wheels) take the "
                    "game's look (the sun as their pass binds it, never under the shadow's grey level where the game "
                    "holds it there, highlights of their own power); off: drawn as other bumped models")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [acct2-bro] 2026-11-15 rn99a (owner 16:45: the Kar98k matte black natively, slightly shiny in the game)
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_k98, true, "cod3/Debug",
                    "With cod3_native_vulkan, the K98 shader's surfaces (the Kar98k, the BAR's wood) take the game's "
                    "look: its highlights' power and specular color, its tint where they face the eye, the light x "
                    "1.5; off: drawn as other bumped models")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native thread2 useglow] 2026-12-07 (owner: "the golden glowing effect is missing from the M1 within saint lo
// ... The Crane console and various other objects have it too"): the game's p_objective effect, the gold pulse on the
// objective models the level scripts put in (w_m1_OBJTV, w_ussmg_OBJTV, w_us_nade_OBJTV, w_us_smoke_grenade_OBJTV,
// helmet_us_objctv on Saint-Lo; the *_OBJCTV and *_objective models elsewhere; every MP map's archive carries the
// effect). Its pixel shaders (612A022894C08817; the NoShadows twin 181E10EC92CA3E8B) light the model as a bumped
// surface and then add Tint x (1 - TEMP2) x (0.5 + 0.5 sin(2 pi frac(Time x Pulse_Rate / (2 pi) + 0.5) - pi)) (its
// instructions 24-27, 35-41 and 75; literals c254 = (-pi, 1 / (2 pi), 2 pi, 0), c255 = (0.5, -1, 0, 1); the
// effect's defaults Tint 0.48 0.36 0, Pulse_Rate 5). Natively the K98 reader turned the pass down ("c31 is bound to
// the value block too": c31 is Tint) and the draw fell to the plain bumped look, without the added term.
// ObjectiveGlow reads the four by name from the draw's own pass and hands ngl_vk the frame's added color. Off: as before.
REXCVAR_DEFINE_BOOL(cod3_native_objective_glow, true, "cod3/Display",
                    "With cod3_native_vulkan, the objective models' gold pulse (the game's p_objective effect: the "
                    "M1 and other pickups the level points you to, use objects) is drawn as the game draws it; off: "
                    "left out, as before")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native thread2 useglow] 2026-12-07: a line, once per pixel shader (by its literal block's XXH64, as
// n1::VertexShaderId names vertex shaders) and up to 64, for each draw no shader reader took (drawn with the plain lit
// or bumped look, whatever its own shader adds): its effect, samplers and pixel constant names, so the next ports can
// be listed (the turret's and p_objective's kind of loss). Debug: off by default.
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_fallback_log, false, "cod3/Debug",
                    "With cod3_native_vulkan, log once per pixel shader each draw drawn with the plain look because "
                    "no reader took its shader (a check)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [acct2-bro] 2026-11-21 rn101 (the owner 09:01: "the baked-in letter depth on the M1 garand seems a little off like
// it might be backwards"; 15:06: "Gun and general models need another pass at their details"): the per-pixel
// models' normal maps bent along the game's own frame (ngl_vk.h game_bump_frame): T along dP/du and B = T x N
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_bump_frame, true, "cod3/Debug",
                    "With cod3_native_vulkan, the per-pixel lit models' normal maps (guns, arms, soldiers, props, "
                    "vehicles) bend along the game's own frame (a tangent along rising u, B = T x N), so stamped "
                    "letters read stamped; off: the two cotangents from the screen slopes, as before (the green "
                    "bend the other way where the coordinates aren't mirrored)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native] 2026-11-10 rn40t: the soldiers' helmets as the game's pixel shader 1D4725CEF0551EBB draws them
// (ReadHelmetPass); rn40x: and those with a woven swatch (and two soldiers' bodies) as ADC02DCE4FDC9253 does
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_helmets, true, "cod3/Debug",
                    "With cod3_native_vulkan, the soldiers' helmets take the game's look (the sun as their pass binds "
                    "it, never under the shadow's grey level, brighter edge-on, highlights of their own power, the "
                    "woven ones' swatch); off: drawn as other bumped models")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native] 2026-11-10 rn40y: the soldiers' heads drawn without a specular map as the game's 2340DF59702A9AD4
// draws them (ReadPlainHeadPass)
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_plain_heads, true, "cod3/Debug",
                    "With cod3_native_vulkan, the soldiers' heads drawn without a specular map take the game's look "
                    "(the sun as their pass binds it, never under the shadow's grey level, fading out softly where "
                    "the surface turns from the light); off: drawn as other bumped models")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [acct2-bro] 2026-11-12 rn60a: the soldiers' simpler bodies (the model of three surfaces the game draws a soldier
// with from some way off) as the game's D2B5785887F9C326 draws them (ReadPlainBodyPass)
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_plain_bodies, true, "cod3/Debug",
                    "With cod3_native_vulkan, the soldiers' simpler bodies (the model the game draws from some way "
                    "off) take the game's look (the sun as their pass binds it, never under the shadow's grey level, "
                    "the color map times the shader's own tint); off: drawn as other bumped models")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native] 2026-11-10 rn40: glass with an environment cube (the soldiers' goggle lenses) as the game's pixel
// shader FC767C09DBD34C2A draws it (ngl_vk.h lens_cube; ReadLensPass): blended by its alpha, the cube and the highlights
// where the glass is clear. Before rn40 it was drawn opaque and "shiny", the cube read as a 2D sphere map: white.
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_lens, true, "cod3/Debug",
                    "With cod3_native_vulkan, glass with an environment cube (the soldiers' goggle lenses) takes the "
                    "game's look (blended by its alpha, the cube's reflection and highlights where it is clear, the "
                    "sun as its pass binds it); off: drawn shiny as before")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native] 2026-11-10 rn40e: the soldiers' eyes with a Reflection_Cube_Map (The Mace's Polish infantry) as
// the game's pixel shader 5931940F174EA055 draws them (ngl_vk.h lens_opaque; ReadLensPass's kLensEyes). Before rn40e
// they were drawn as generic bumped models without the cube. (rn40e-rn40m took these draws for the helmets; rn40n
// painted them magenta and rn40p measured them: a thin piece at the front of the face, 74 corners. The helmets are
// 1D4725CEF0551EBB's: cod3_debug_ngl_side_helmets.)
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_eyes, true, "cod3/Debug",
                    "With cod3_native_vulkan, the soldiers' eyes with a reflection cube take the game's look (the "
                    "cube's reflection and highlights of power 500, the sun shadowed as the game holds it); off: drawn "
                    "as other bumped models")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native] 2026-11-10 rn40m: a check of the eyes' parts (and rn40r: of the helmets' place), to see which
// differs from the game's picture
REXCVAR_DEFINE_INT32(cod3_debug_ngl_side_eyes_show, 0, "cod3/Debug",
                     "With cod3_native_vulkan, the eyes drawn as the game's 5931940F174EA055: 0 as the game draws "
                     "them; 1 only their light (as if their color map were white, no highlights or reflection); 2 only "
                     "their color map (lit by 1); 3 magenta (where they are drawn); 4 that, and the watched maps' "
                     "generic bumped draws with a specular map flat white")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native] 2026-11-10 rn40j: the light the game handed a model's draws is kept by its object, but some objects
// are made anew each frame at another address (rn40i: the Polish infantry's helmet at one place was A9710140,
// A8B10100, A8B0FE40, A970FE80 ... on frames 2900-2904, so the native draw often found no light kept for it, or one
// 36-56 frames old, and drew it with no light rows: near black). With this on, a model with no recent light of
// its own takes the light the game handed lately to a model drawn where it stands (same light set first, else the
// nearest within kKeptLightNear).
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_light_by_place, true, "cod3/Debug",
                    "With cod3_native_vulkan, a model whose object has no recent light from the game's draws (objects "
                    "made anew each frame) takes the light the game handed lately to a model where it stands; off: "
                    "only its own object's light (else the light set's)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native] 2026-11-10 rn42v: the owner's "burnt slab" (09:03: the underside of our vehicle, with the NPCs' poses
// wrong in it). The scene SolidDraws leaves out as side83's third (drawn first, order 0, no color target of its own:
// +0x328 is 0, the game refills no model light for it) has a near plane of 0.23 to 4.6 units. Below kFrontNear x the
// world's (rn42q's census: 0.23-0.26 at St-Bert 1800-1951) it was taken as the gun's scene and drawn in front of
// everything, so it came and went (2100: near 4.6, left out). The gun's own scene draws into the world's target
// (8291100C at St-Bert, order 6, near 0.05). With this on, a scene is drawn in front of the world only if it draws
// into the world's target too.
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_front_target, true, "cod3/Debug",
                    "With cod3_native_vulkan, a scene is drawn in front of the world (as the gun's) only if it draws "
                    "into the world's own target; off: by its near plane alone (a scene without a target of its own "
                    "can then cover the picture)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native] 2026-11-10 rn42w: the lit models' lighting flicker (owner 10:29: "the grass/bushes flicker with
// lighting. There are a lot of other effects that also do this"). rn42u's live frames: a lit model's sun was its
// node's state sun, else the last node's (g_sun) or its light set's, so it changed with the order of the draws and the
// object read (Saint-Lo: 0.960, 1.148, 0.960 on frames in a row; The Mace: 0.773 to 0.373; the forest: 0.353 to
// 1.097). With this on, a lit model lit by the light the game handed it also takes that light's main light as its
// sun: the same object's light block (+0x00 its color, COD_SHADOW_PROJCOLOR; +0x10 its way), as the game's shaders
// get it. The draws whose pass binds their sun (uniforms, skin, helmets, metal, vehicles) and the front scene keep theirs.
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_model_sun, true, "cod3/Debug",
                    "With cod3_native_vulkan, a lit model takes the sun the game handed its draws (its light block's "
                    "main light, kept with its irradiance rows); off: its node's sun, else the last node's or its light "
                    "set's (which changed from frame to frame)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native] 2026-11-10 rn42z: a check, off: the draws whose pass binds their sun (the uniforms, skin, helmets,
// gun and detail metal, vehicles) take their light block's main light's color too. rn42z: their pass-bound sun, read
// from the state's value block after the game has written it again for other passes, read 0.773, 0.764 or 0.373 for
// some draws on some frames (The Mace's tank group) where their block's main light stayed 0.905 (the GPU's own
// COD_SHADOW_PROJCOLOR there, rn22); but at St-Bert 2101-2106 soldiers in shade have a block main light of 0.509,
// 0.103 or 0 where their pass binds the scene's 0.614 (those shaders take the scene's sun and shade it by the shadow
// map), so the block's value would darken them: off until the pass's own value is read when the game draws it.
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_model_sun_pass, false, "cod3/Debug",
                    "A check, with cod3_debug_ngl_side_model_sun: the draws whose pass binds their sun take the color "
                    "of their light block's main light too (off: the pass-bound color)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native] 2026-11-10 rn43a: the values a pass binds from its shader state's value block (the sun's color and
// place, the shadow's fade and floor, a material's numbers), as they were when the game drew the object. The pass's
// parameter fill (0x82142F20: shader state, object, surface) writes that block for each object it draws, and states
// are shared, so read later it holds the last object's: The Mace's tank read the sun of 0.773 another draw had (the
// lens notes' "0.905 ... and 0.773 ... for two soldiers"), on some frames only (rn42z). With this on, each lit draw
// keeps its object's values of the block at the offsets the native side reads (OnPass gives the state, KeepModelLight
// keeps them with the light), and the native draw of that object (or of the model its light is taken from, rn40j)
// reads them; off, or when none were kept, the block as it is now (as before).
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_drawn_values, true, "cod3/Debug",
                    "With cod3_native_vulkan, the values a model's pass binds from its shader state (its sun's color "
                    "and place, its shadow's fade and floor) are those the game drew the model with; off: read when "
                    "the native frame is built (the last object's, which changed from frame to frame)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [acct2-bro] 2026-11-13 rn85a: the forest's one-frame light pops (the owner, 17:00: "try to establish a pattern for
// those one frame blips"). fl1.py's patterns of the l86 to l89 burst checks: the lightmapped world and its plants lit
// brighter for one frame, every kind by the same amount (a draw's light 2.725 -> 3.865), on 45 frames in 1000 with
// the worker (w1a) and on none without it (w1b). A draw's sun is read from its shader state's parameters (StateSun),
// whose values sit in the state's value block; the game's parameter fill (0x82142F20) writes that block again for
// each object it draws (rn43a), and the worker builds the native frame while the game's render job draws the same
// list, so now and then it read another object's values. With this on, a state's sun changes only when it is read
// the same on two frames in a row (HeldStateSun): a real change shows one frame after the game's.
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_sun_hold, true, "cod3/Debug",
                    "With cod3_native_vulkan, a shader state's sun (the lightmapped world's light, and the sun of the "
                    "draws that take their node's) changes only when it is read the same on two frames in a row; off: "
                    "as read each frame (with the worker, now and then another object's for one frame)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native] 2026-11-23 rn117a v4: the one-frame light changes of lightmapped (world-lit) draws. x324's survey
// (per 1,000 frames at 60 / 144 / uncapped): the island 95 / 36 / 22, nearly all one ivy decal (decal$br_02_ivy02)
// lit 2.585 or 4.147 by turns. The native worker reads list N while the game's render job draws it, and the game fills
// a shader state's value block for each object it draws, so a draw read the sun of whichever object the state held
// then. x329-x331 kept the game's fills by the object's address (and scene), but an object is a record of one frame
// whose address comes round for another model, and the native draw's scene is not the one the game drew it in, so
// many lookups missed and took the state's sun instead: as drawn and the state's by turns (x331: the forest's beams
// 3.865 and 2.725, 63 per 1,000 uncapped; its count of two suns for one object in one frame stayed 0). With this on,
// the game's fill of a noted state is kept at the pass's first draw by what stays the same from frame to frame (the
// state, the object's model and its place) and by its turn in the frame (the k-th draw of that key), and a lightmapped
// native draw takes its own turn's: this frame's when the game has drawn it already, else the last frame's it drew. A
// key first kept less than 100 ms before (a model that moves gets a new key at each new place) or not kept for 2 s is
// not taken: the state's sun as before (cod3_debug_ngl_side_sun_hold).
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_sun_as_drawn, true, "cod3/Debug",
                    "With cod3_native_vulkan, a lightmapped draw's sun from its shader state is the one the game drew "
                    "that model with at that place; off: the state's as the native side reads it (the last object's "
                    "the game drew then, held by cod3_debug_ngl_side_sun_hold)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native] 2026-11-23 rn117a v4 (debug, 0 off): every this many frames a line of how the suns were taken
REXCVAR_DEFINE_INT32(cod3_debug_ngl_side_sun_as_drawn_log, 0, "cod3/Debug",
                     "With cod3_debug_ngl_side_sun_as_drawn, every this many frames a log line of how many lightmapped "
                     "draws took their state's sun as the game drew them (this frame, an earlier one) and why the "
                     "others did not (0: none)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native] 2026-11-10 rn43i: a model part on its first frame (no pass values kept as drawn yet) takes its light
// block's main light as its sun for that frame, in place of its state's block as another object left it.
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_late_sun_block, true, "cod3/Debug",
                    "With cod3_native_vulkan, a model whose pass's values were not kept as the game drew it (its "
                    "first frame) takes the sun of the light block found for it; off: its shader state's values as "
                    "they are when the native frame is built")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native] 2026-11-10 rn43c: objects are made anew each frame and their addresses come round again every few
// frames, so the light kept at a model's address may be another model's (rn43a's The Mace: a soldier's took 0.905 for
// one frame where his own was 0.832). With this on, a model takes the light kept at its address only when it was
// kept where the model stands now (within kKeptLightNear, both by the object's +0x30), else one kept by place.
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_own_light_place, true, "cod3/Debug",
                    "With cod3_native_vulkan, a model takes the light kept at its own address only when it was kept "
                    "where the model stands now (else another model's that had the address); off: any kept there "
                    "lately")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native] 2026-11-09 rn35: the tank (rn34's live split: its body darker natively than the game's). A check:
// the draws whose color map's own name holds this text (case ignored; The Mace's tank is "sherman_firefly_c", its
// treads and wheels "sherman_tread_c", "sherman_wheel1_c") are watched from frame 2900. The native side logs each color
// map's draw once (its material's maps, how the native side draws it, the light it gives it, its pass's binding); the
// host-draw log (cod3_debug_host_draws) logs which pixel shaders the game draws the same texture with, and their
// constants. Debug only (cod3_debug_ngl_side).
// [acct2-bro] 2026-11-14 rn88a (debug): the frame the per-draw logs start on (the watch above, the pick, the culling
// and light lines that use kWatchFrom; 2900 as before). The owner, 13:57: Saint-Lo's barbed wire, the papers on the
// crate by the jeep and a net canopy are missing natively, and they are in view only on the opening jeep ride.
REXCVAR_DEFINE_INT32(cod3_debug_ngl_side_watch_from, 2900, "cod3/Debug",
                     "With cod3_debug_ngl_side: the frame the watch, pick and other per-draw log lines start on (2900 "
                     "as before)")
    .range(0, 1000000)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_STRING(cod3_debug_ngl_side_watch, "", "cod3/Debug",
                      "With cod3_debug_ngl_side: log the native and the game's draws of the color maps whose own name "
                      "holds this text, or one of several with commas between them, from frame 2900 (empty: none; a "
                      "check)");
// [rexglue-native thread2 helper tess] 2026-12-01 (debug, off): the primitive-type census and the net watch (TESS.md,
// "Primitive types (all objects)"). The game draws a generic surface with the type at surface +0x64 and an index
// buffer when +0x58 isn't 0 (0x82143F70 -> 0x82141108 / 0x821410A0), and tessellates when the node's single pass has
// +0x7C other than -1 (level +0x80). The native side draws every index list as a triangle list (MeshFor). This counts
// each surface the native take sees by (type, indexed, tessellated) and what the native side did with it, the
// game's own Direct3D draws by type (with the emulated GPU running: cod3_native_compare), and, for the net and cloth
// materials (tessellated, or a "cloth_masked" map), each frame's issued / submitted / dropped counts.
// [rexglue-native thread2 helper frontband-nets] 2026-12-01 pt1: proof switch (removed at landing; namespace primtypes)
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_prim_types, true, "cod3/Debug",
                    "With cod3_native_vulkan, each surface drawn as the game's primitive type says (strips, fans, "
                    "quads and surfaces without an index buffer made into triangles, the e_nano nets and cloth "
                    "tessellated as the game's vertex shader curves them); off: every index list drawn as a triangle "
                    "list, as before")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_INT32(cod3_debug_ngl_side_prim_census, 0, "cod3/Debug",
                     "With cod3_native_vulkan: count the game's surfaces and draws by primitive type and what the "
                     "native side does with each, and watch the net and cloth materials per frame; a summary line "
                     "every this many frames (0: off; a check)")
    .range(0, 100000)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// side168: how a model with its own light set is lit. The game's per-pixel model shaders (7D4E7CAD9503762D and kin:
// IrradianceCoeffs_0..8 c18-c26, __1_COD_SHADOW_PROJCOLOR_cmn c28, position_Light0 c27, LIGHT_COLOR1 c17) light by
// the nine irradiance rows (the set's ambient and its other lights folded in) + the scene's sun (COD_SHADOW_PROJCOLOR
// x the shadow x N.L) + the nearest point light; side167's log: a soldier's set holds the sun at about half its color
// (Saint-Lo 0.595 against 1.148), a tank's a fixed light (0.55 from 45 degrees above, ambient 0.32), and natively those
// replaced the sun. 0: the set's lights alone, held to 1 (as before); 1: the scene's sun first (shadowed), then the
// set's own lights, not held to 1; 2: the scene's sun in place of the set's first light, not held. side168: 1 made
// Saint-Lo as bright as the game but further off (diff 16.2 -> 19.3: too bright where the sun meets them); 2 the closest
// (16.2 -> 14.8 at frame 1800; Black Burn 46 -> 52 there), so 2 is the default.
REXCVAR_DEFINE_INT32(cod3_debug_ngl_side_model_light, 2, "cod3/Debug",
                     "With cod3_native_vulkan, how models with their own light set are lit: 0 their set's lights (held "
                     "to 1), 1 the scene's sun plus their set's lights, 2 the scene's sun in place of their set's first")
    .range(0, 2)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// Half of those shaders (the ones with __COD_SHADOW_DEPTHMAP_cmn_Sampler: 26B1595E0EFD8234, 478FCC79268D229F ...) also
// take the sun's shadow map in the sun's part, so the soldiers' and props' shadows fall on the ground.
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_world_shadow, true, "cod3/Debug",
                    "With cod3_debug_ngl_side_world_light and the sun's shadow, the lightmapped world takes the "
                    "shadows of the soldiers and props in its sun (off: only the lightmap's own)");
// [rexglue-native thread2 helper fuelplnt] 2026-12-08: the sun's shadow casters are the game's own. The game puts a
// model into its sun shadow maps only on the ref-entity route (0x8242E450 R_AddModelToScene -> 0x8242D080 / 0x8242CB68
// -> 0x82427C10 / 0x82427D18 -> R_AddShadowCaster 0x82425BD0, decomp 82420000.c, campaign addresses): an entity whose
// +0xFB bit 0x40 is clear, with r_testshadow on and its model's +0x284 bit 4 clear, taken from the area lists within
// 700 units. Static map instances (cdSimpleInstance_AddListToScene 0x820D27E0 -> nglListAddMesh) never cast. The
// native wide map took every lit surface as a caster, so on mp_fuel a lamp post (a lit map prop) threw a stripe of
// moon shadow over the slab and the dirt that the game's picture doesn't have (helpers/fuelplnt/FUELPLNT.md). The
// game's choice is read from its own shadow scenes (depth target, no color target): a lit surface casts natively
// when an object of the game's shadow scenes this frame stands at its object's place.
REXCVAR_DEFINE_BOOL(cod3_native_game_casters, true, "cod3/Display",
                    "With the sun's shadow, a lit surface casts it only when the game's own shadow scenes take its "
                    "object in this frame, as the game does (off: every lit surface casts, as before 2026-12-08)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// side170: the game's "apsColorUVANode" render nodes (campaign vtable 0x820152E0, Render 0x8210FD10 -> 0x82110278; made
// every frame by 0x820FCD70 for a mesh drawn with a color and moving texture coordinates; three in Black Burn, where
// the middle of the native picture is about 40% darker than the game's). Not drawn natively yet. A check: this leaves
// them out of the game's own picture too, to see what they are; the log lists what they hold.
// side171: which of the sky's layers the native side draws, one bit each in the order the game draws them (-1: all), to
// see what each adds against the game's picture (Black Burn's far middle is near its fog color in the game).
REXCVAR_DEFINE_INT32(cod3_debug_ngl_side_sky_layers, -1, "cod3/Debug",
                     "The sky layers the native side draws, one bit each in the game's order (-1: all; a check)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// side174: the sky's first, opaque layer drawn through the blended pipeline instead (its picture and corners are opaque,
// so the result should be the same): Black Burn's opaque 16 x 16 base decodes to a light blue (side173) yet adds nothing.
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_sky_base_blended, false, "cod3/Debug",
                    "Draw the sky's first, opaque layer through the blended pipeline (a check)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// side174: a sky layer's drift through this frame's own corners (ngl_vk_frame_corners), or left still on the mesh's
// corners: Black Burn's base layer is the one layer that drifts, and the one drawn black.
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_sky_drift, true, "cod3/Debug",
                    "Move the sky layers' textures by their drift (off: they stay still; a check)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// side175: neither changed it (side174), so: the layers drawn in a flat magenta instead of their texture, one bit each
// in the game's order, to see where their triangles land.
REXCVAR_DEFINE_INT32(cod3_debug_ngl_side_sky_flat, 0, "cod3/Debug",
                     "The sky layers drawn in a flat magenta instead of their texture, one bit each in the game's order "
                     "(a check)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// side176: the color the native 3D starts from. Black Burn's sky layers (side171-175) cover a far middle the game
// shows near its fog color; the game clears each scene first (its clear color at scene +0x3C0), ngl_vk to black.
REXCVAR_DEFINE_INT32(cod3_debug_ngl_side_clear, 0, "cod3/Debug",
                     "The color the native 3D starts from: 0 black, 1 the world's scene's clear color, 2 its fog color "
                     "(a check)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// side179: two node kinds the native side doesn't draw (Black Burn: 28 and 10 of them), left out of the game's own
// picture to see what they bring to its far middle
REXCVAR_DEFINE_INT32(cod3_debug_skip_game_draws, 0, "cod3/Debug",
                     "Node kinds left out of the game's own picture, one bit each: 1 the kind 0x82001D2C (Render "
                     "0x820D4F70; cod3mp 0x820E7118), 2 the kind 0x82003454 (Render 0x820E0AB8), 4 cdDecal (Render "
                     "0x820EEE90, cod3mp only) (a check)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native] 2026-11-09 rn11: one effect flush drawn natively in a flat magenta, picked by its texture's address
// (as the "effect shaders" log lines give it), to see where its quads land (The Mace's rain, rn10b's squares)
REXCVAR_DEFINE_INT32(cod3_debug_ngl_side_effect_mark, 0, "cod3/Debug",
                     "The effect flushes whose texture is at this address are drawn natively in a flat magenta (0: "
                     "none; a check)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// rn12: the same flush left out of the game's own picture, to see what it brings there (rn11: 0x10444000, a 16x16
// DXT1 framed square, is drawn natively as white-edged squares the game's picture never shows)
REXCVAR_DEFINE_INT32(cod3_debug_skip_game_effect, 0, "cod3/Debug",
                     "The effect flushes whose texture is at this address are left out of the game's own picture (0: "
                     "none; a check)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// rn13: the game's draws from one call site (the return address of Direct3D's draw, as the "draws by call site" lines
// list them) left out of the game's own picture, to find what draws The Mace's rain. The address is given as a
// signed 32-bit number (the cvar's type): 0x820FAF80 is 0x820FAF80 - 0x100000000 = -2112901248.
REXCVAR_DEFINE_INT32(cod3_debug_skip_game_call_site, 0, "cod3/Debug",
                     "The game's draws from this call site (its address as a signed 32-bit number) are left out of its "
                     "own picture (0: none; a check)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// side191: the sky's layers left out of the game's own picture, one bit each in the order the game draws them in a
// list (the order cod3_debug_ngl_side_sky_layers counts natively), to compare the two pictures one layer at a time
REXCVAR_DEFINE_INT32(cod3_debug_skip_game_sky_layers, 0, "cod3/Debug",
                     "The sky layers left out of the game's own picture, one bit each in the game's order (a check)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// side192: where a texture's smaller levels come from. side191: with the sky's opaque base layer alone in both
// pictures, Island's is 1.4x brighter in the game, and Black Burn's (a 16 x 16 light blue) comes out nearly black
// natively, as if the levels the GPU samples at a distance were decoded wrong. 0: the game's own levels
// (DecodeLevelsFetch, as before); 1: each level made from the one above, 2 x 2 averaged (BoxLevels); 2: the top level
// alone. Read when a texture is made (a check).
REXCVAR_DEFINE_INT32(cod3_debug_ngl_side_texture_levels, 0, "cod3/Debug",
                     "Where the native textures' smaller levels come from: 0 the game's own, 1 made from the top "
                     "level, 2 none (a check)")
    .range(0, 2)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [acct2-bro] 2026-11-13 rn63a (the owner, 11-12 23:40: "the trees on Mace don't render in right"; 11-13 00:51: "You
// can see one on the right side of the tank. It's super blocky."): a cut-out's smaller levels as the game has them.
// KeepCoverage scaled every smaller level's alpha until as many texels passed the cut as in the top level. The game
// cuts its models' cut-outs at one half on its own levels (pixel shader C1F972CEED0F963B kills under c254.w; the
// foliage's 958A306F47544AEF under 0.502), and those levels thin like a box filter: far away a crown shows more sky
// between its leaves and a bare tree's twigs fade. Kept, The Mace's crowns were solid dark blocks and its far bare
// trees thick black (m34a, frame 3000: the crown's box 55 58 56 natively, 68 71 67 in the game's picture, the tank's
// hull and the sky the same in both). The trees' own leaf maps have been the game's since w1 (CutLikeTheGame). Off:
// the game's own levels; on: as before 2026-11-13. Read when a texture is made.
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_keep_coverage, false, "cod3/Debug",
                    "With cod3_native_vulkan, a cut-out texture's smaller levels keep the top level's share of solid "
                    "texels (far branches, nets and fences thicker than the game's); off: the game's own levels, as "
                    "the game's picture has them")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
// side183: the lightmapped world's two nearby lights (its shaders' LIGHT_POSITION1/2, LIGHT_COLOR1/2, LIGHT_INVFAR1/2),
// from each object's light set (side182)
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_world_nearby_lights, true, "cod3/Debug",
                    "With cod3_native_vulkan, light the lightmapped world by its two nearby point lights too, as the "
                    "game's shaders do")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// side195: the terrain's second layer (pixel shader 478FCC79268D229F and kin: DiffuseMapB at its own coordinates,
// mixed by a weight, diffuse = A x (1 - w) + B x w, where the vertex shader 0FE885A9ED8C96A7 takes w from the corners'
// color's alpha and B's coordinates from their third texture coordinates). Natively drawn again over the first layer,
// blended by w and lit the same way (the light and the fog are the same for both, so the sum is the game's mix).
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_world_second_layer, true, "cod3/Debug",
                    "With cod3_native_vulkan, mix the lightmapped world's second layer (DiffuseMapB) in by its "
                    "corners' weight, as the game's terrain shader does")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// side200: a check for the sky's factor: the game's own post effects left out of its picture (the native side still
// reads their parameters), one bit a type (1 << type: 2 the tint, 8 the color grading, ...).
REXCVAR_DEFINE_INT32(cod3_debug_skip_game_post_effects, 0, "cod3/Debug",
                     "A check: leave these post effect types out of the game's own picture, one bit each (1 << type: "
                     "2 the tint, 4 the brightness, 8 the color grading, 16 the motion blur); 0 none")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// side202: post effect 3 drawn natively (ColorLookup): a color look-up through the 64 x 64 table the game puts on
// texture stage 1. Campaign only for now (its addresses).
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_color_lookup, true, "cod3/Debug",
                    "Draw the game's post effect 3 (a color look-up through a 64 x 64 table) natively (side204: on; "
                    "with the table read a page on, Island's table is the identity with a slight blue curve and the "
                    "picture is as close to the game's as without it; side202's green came from the table read a page "
                    "early)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_INT32(cod3_debug_ngl_side_lookup_pages, 1, "cod3/Debug",
                     "Read post effect 3's table this many 4 KB pages after its fetch constant's address when that "
                     "address is in the 0xE0000000 view (side204: the view sits 4 KB into physical memory, and read at "
                     "the address itself the table's rows came out turned by 16, one page; 0: as before)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native] 2026-11-10 rn41b: post effect 7 drawn natively (Film, ngl_vk_set_film): the blur, grain and gray of a
// concussion, which the game starts at an explosion nearby and fades over seconds. In both games (cod3mp's dispatcher
// has the same branch; kPostEffect7Time).
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_film, true, "cod3/Debug",
                    "With cod3_native_vulkan, draw the game's post effect 7 natively: the blur, grain and gray of a "
                    "concussion after an explosion nearby; off: left out")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native] 2026-11-11 rn47g: post effect 4 drawn as the game draws it (MotionBlur, ngl_vk_set_afterimage): an
// afterimage with a kept picture of its own that streams outward, while the player is hurt or a shell bursts close by.
// [rexglue-native] 2026-11-11 rn48b: the game keeps that picture at 320 x 180 (its format word, rn47g's probe), a quarter of the screen's
// width and height; natively it was full size, so the trails were sharper than the game's.
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_afterimage_small, true, "cod3/Debug",
                    "With cod3_native_vulkan and cod3_debug_ngl_side_afterimage, keep the afterimage's picture at a "
                    "quarter of the screen's width and height as the game does (320 x 180 for 1280 x 720); off: full "
                    "size, as before rn48b")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native-render] 2026-11-11 rn48f: the menus' blur (post effect 10: the pause menu, the death screen) as the game draws it.
// (1) The game's blurred picture is darker than the picture it blurs: its two passes along a line (0x82148858, taps
// from 0x82146C20: 15 of them, exp(-k^2 / (2 x 4^2)) for k = -7..7) each come to 0.940 of it, 0.883 in all (the taps
// sum to 9.424, a sigma-4 Gaussian's integral is 10.027). Measured (render run d, Saint-Lo's death screen at amount 1):
// the game's picture 0.887-0.889 of the native one in red, green and blue alike, at amount 0.84 0.903 (predicted
// 0.902). Natively the brightness pass now takes 1 - amount x (1 - 0.883) (exact at amount 1; at 0.5 off by at most 3%
// of the difference between the blurred and the sharp picture). (2) The game blurs every pixel of the world (the gun's
// scene is drawn after its post effects); natively the blur skipped every pixel nearer than kFrontDepth, which a world
// object right at the near plane also is (the dead player's camera lies on the ground: a post stayed sharp, "the bright
// line"). With no scene in front drawn in the frame, nothing is kept sharp now. Off: as before.
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_menu_blur_game, true, "cod3/Debug",
                    "With cod3_native_vulkan, the menus' blur (pause menu, death screen) as the game draws it: as "
                    "dark as the game's and over every pixel of the world when no gun is drawn; off: as before rn48f")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [acct2-bro] 2026-11-13 rn64a (the owner, 11-13 01:18: "bug report with native renderer. DOF when ADS is super
// blurry."): the depth of field mixed as the game's own shader mixes it. The pass (0x82149C80) draws with pixel
// shader 257C1107399A3162 (falaise's dump), sharp picture tf0, blurred tf1, depth tf2:
//   z = c255.z - depth                         (the depth turned over: 0 near to 1 far)
//   amount = saturate(max((c0.z - z) x c255.y, (z - c0.w) x c255.y)),  and c255.x where z < c0.y
//   color = sharp + (blurred - sharp) x amount
// with c0 = (the near plane, then the depths at 10 units, at the near distance and at the far one). So the picture
// is sharp everywhere between the near distance and the far one and blurred outside them, the blur growing by c255.y
// per unit of depth; and what is nearer than 10 units takes c255.x. side125 mixed by a ramp from the near distance to
// the far one instead: none at the near distance, all of it at the far one. While aiming the game sets the near
// distance to 0 and the far one to somewhere in the scene (a36a to a36c on The Mace: 144 to 4420 units), and a depth
// buffer keeps most of its range for the first few units, so the ramp gave nearly everything nearly all of the blur
// (gd1-a36a.jpg: the tank and the soldier beside it blurred natively, sharp in the game's picture; sh1.py on a36a's
// 42 aimed frames: the tank's box has 0.10 of the game's sharpness, the soldier's 0.11, the far tree line's 0.07,
// and the whole picture 0.90 when not aiming). On: the game's mix; off: the ramp, as before 2026-11-13.
// With it and rn64c (a37a, the same boxes): 0.87, 0.94 and 0.87, the whole picture 0.89.
// rn64c: and with the game's mix the blur is the game's as well (ngl_vk's record_dof). The pass shrinks the scene 4 x
// 4 (0x82147608: 16 taps from 0x82145C78, pixel shader BAE9722F15251C86) and blurs that once with 13 taps
// (0x82147458: the taps from 0x82146E90, the texels where |x| + |y| <= 2 weighted exp(-(x^2 + y^2) / 2) over their
// sum; pixel shader 019C0B5CF349676A): a Gaussian of sigma 0.83 quarter texels each way. The native blur was two
// lines of nine taps 1.5 texels apart, sigma 2.5: three times as wide.
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_dof_bands, true, "cod3/Debug",
                    "With cod3_native_vulkan, the depth of field while aiming is mixed as the game's shader does it: "
                    "sharp between its near and far distances, blurred outside them; off: a ramp from the near "
                    "distance to the far one, as before 2026-11-13")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// rn64a (a check): other values in place of the game's shader's two own numbers (100 and 0)
REXCVAR_DEFINE_STRING(cod3_debug_ngl_side_dof_try, "", "cod3/Debug",
                      "With cod3_debug_ngl_side_dof_bands: two numbers with a comma between them to try in place of "
                      "the built-in ones: the blur's growth per unit of depth, then the blur (0 to 1) of what is "
                      "nearer than 10 units, as in 100,0 (empty: the built-in ones; a check)");
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_afterimage, true, "cod3/Debug",
                    "With cod3_native_vulkan, draw the game's post effect 4 (the afterimage of a hit or a concussion) "
                    "as the game does, with a kept picture of its own that streams outward; off: as before rn47g, a "
                    "plain blend with the last finished frame")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native] 2026-11-11 rn47i, rn47l: which 2D lies under post effects 4 and 7. The game asks for its post
// effects from a scene's callback (rn47k: the function 0x82426500 sits at +0x300 of one scene, called after that
// scene's children are drawn and before its own lists; in The Mace that scene is the 9th of 17). So the 2D of the
// scenes drawn before it is under the effects, and the 2D of that scene and the later ones (the HUD: compass,
// crosshair, damage arc) over them. Natively all the 2D was drawn over them. (rn47i put all of it under them: the
// HUD vanished in the concussion's gray, which the game's does not.)
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_effects_over_hud, true, "cod3/Debug",
                    "With cod3_native_vulkan, in a frame with the game's post effect 4 or 7 (a hit, a concussion) "
                    "draw the 2D of the scenes the game draws before its post effects under them, as the game does; "
                    "off: all the 2D over them, as before rn47i")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native] 2026-11-11 rn47j, rn47n: the tint, the brightness and the color look-up (post effects 1 to 3) over
// the scenes drawn in front of the world too (the gun). The game asks for all its post effects from one scene's
// callback, after every scene with 3D has been drawn (rn47k: the gun's scene comes before it), so they cover the gun;
// the native side had kept them off it since side132. The trial (lvl aj against lvl ad, the two steady levels): the
// Forest 9.8 to 10.0 -> 9.4 to 9.7, Saint-Lo 6.70 to 6.80 -> 6.66 to 6.76. On since rn47n.
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_tint_front, true, "cod3/Debug",
                    "With cod3_native_vulkan, the game's tint, brightness and color look-up also over the scenes "
                    "drawn in front of the world (the gun), as the game draws them; off: the world alone, as before "
                    "rn47n")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native] 2026-11-11 rn47n: the screen drawn back over itself in a concussion. The game adds a whole-screen
// quad to its HUD's scene whose texture is one of its two screen buffer textures (0x82911068 and 0x8291103C, which
// its list send takes in turns: the one named is the picture shown last), set 4 pixels right and down, gray A5 and
// alpha B2 fading out together over seconds (blend E with the alpha in its argument): 0.30 of the frame + 0.45 of
// the last picture, fed back. Natively that texture's memory is never drawn into, so the quad came out black and
// only dimmed the frame to 0.30: the concussion at half the game's brightness (The Mace: 42 against 85) and no echo
// of the HUD. Since rn47n it takes ngl_vk's last finished frame (NGL_VK_LAST_FRAME): the whole picture, the HUD and
// the last echo in it, so the echo feeds itself: each frame 0.30 of the frame + 0.45 of the last picture 4 pixels
// over, which settles at 0.545 of the frame's brightness with a fading trail of copies down and right of everything
// (the game's picture of The Mace, lvl al frame 2400: the compass at 0.55 of its brightness with three rings trailing
// it, the crosshair and the grenade arrow with theirs).
// rn47o tried this frame's picture so far instead (NGL_VK_THIS_FRAME), read from the game's code: the list send
// (82130000.c) swaps DAT_82912ce0 between the two textures every frame, the texture a scene is drawn into stands
// for the one it names (82150000.c:2433) and every such scene copies the screen into it when it ends
// (82140000.c:10123). The picture says no: one copy at 0.75 and no trail (lvl al: 39 against the game's 30). The
// quad names the texture that holds the last frame. What had made rn47n look wrong in lvl ak was the picture taking
// itself: a saved frame was drawn twice, the 3D alone first, and that first draw took the kept frame's place (see
// cod3_debug_ngl_side_shot_3d), so in saved frames alone the echo was of this frame's bare 3D.
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_screen_echo, true, "cod3/Debug",
                    "With cod3_native_vulkan, a 2D quad the game draws with its last screen picture (a concussion's "
                    "echo) takes the native renderer's last finished frame; off: as before rn47n (black)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [acct2-bro] 2026-11-22 rn47y (owner 13:15: "when a overlay like hit feedback, falling, or explosion the overlay
// doesn't cover the whole screen there's a noticeable bar border"): the echo above is the screen's picture drawn 4
// units right and down, (4, 4) to (644, 484), so the screen's top 3 rows and left 4 columns of units (6 and 8 pixels
// at 1280x720) get none of it. They stay at the frame's full brightness while the rest settles at 0.545, and since
// the echo feeds itself each frame's bare strip is copied 4 units further in: a staircase of bands along the top and
// the left (x272's shots: 24 of 80 of The Mace, 13 of 80 of Saint-Bert, none before the first echo; the same with
// the afterimage off). The console's TV overscan hid them. In cod3mp the echo was black (its textures weren't known),
// which dimmed the screen to 0.30 but for a full-bright strip along the top and the left. On: a whole-screen echo's
// sides that stop short of an edge are drawn 2 units past it with its picture's corners moved along, so the strip
// takes the last frame's edge (ngl_vk's sampler clamps there) as its neighbours take the picture 4 units over; and
// cod3mp's echo takes the last frame as the campaign's does (one view; split screen as before). Off: as before.
REXCVAR_DEFINE_BOOL(cod3_native_echo_edges, true, "cod3/Display",
                    "With cod3_native_vulkan, a concussion's echo of the screen (hit, fall, explosion) covers the "
                    "whole screen: no bands along its top and left edges, and in multiplayer the echo itself "
                    "rather than a dark screen with a bright border; off: as before")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [clock-effects-audit] 2026-12-22 (owner 12-22: "there seems to be missing effects when using split-screen"): rn47y
// gave cod3mp's echo the last frame for one local player only. With two to four players the quad kept the game's own
// screen texture, which nothing native draws into: black, so a hit, a fall or an explosion dimmed that player's view
// to 0.30 and showed no echo at all. The cause was a guess that a view's echo would need a picture of its own. It
// doesn't: the game's texture is the whole screen at every player count (its scene end copies the frame buffer with
// no rectangle, cod3mp 82160000.c: FUN_822bed10(0, device, 0, 0, texture, 0, 0, 0, 0)), the quad is drawn in
// whole-screen 640x480 coordinates like the rest of a view's 2D, and its list's viewport keeps the part inside the
// view (CutToViewports, which moves the picture's corners with the cut). So the last finished frame with the quad's
// own corners is each view's own part of the last picture, as on the console. On: split screen takes it too, and the
// quad is carried to the screen's edges (rn47y) while it is still whole, before its view's cut. Off: as before.
REXCVAR_DEFINE_BOOL(cod3_native_split_screen_echo, true, "cod3/Display",
                    "With cod3_native_vulkan and two to four players on one screen, a concussion's echo (hit, fall, "
                    "explosion) is drawn in that player's view as it is with one player; off: as before (the view "
                    "goes dark and shows no echo)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_fix_mp_afterimage_inset, true, "cod3/Video",
                    "Multiplayer's motion blur is drawn as the console draws it, in each view's own part and not "
                    "streaming outward (no player's colors in another's view); off: streaming toward the screen's "
                    "middle, as before")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_fix_screen_echo_rate, true, "cod3/Video",
                    "The screen echo's trail (a hit, a fall, an explosion) lasts and moves the same at any frame rate, "
                    "as at the console's 60; off: per drawn frame, as the game (shorter above 60, longer below)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_screen_echo_this, false, "cod3/Debug",
                    "With cod3_debug_ngl_side_screen_echo, the quad takes this frame's picture so far (rn47o's "
                    "trial) instead of the last finished frame, for comparing")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native] 2026-11-11 rn47p: a saved frame (cod3_debug_ngl_side_shots) used to be drawn twice, the 3D alone
// first for a second picture (ngl-side-<frame>-3d-vk.ppm). That first draw is a frame to ngl_vk like any other: it
// moved the afterimage's kept picture on a second time, took the count of quads under the post effects and the
// kept last frame with it, so the saved frames, the ones compared with the game, were not the frames shown. Off by
// default now; on brings the second picture back, for looking at the 3D without the 2D.
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_shot_3d, false, "cod3/Debug",
                    "With cod3_debug_ngl_side_shots, each saved frame is drawn once more before it, the 3D alone "
                    "(ngl-side-<frame>-3d-vk.ppm); that extra draw disturbs the afterimage and the echo in the "
                    "saved frame")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native] 2026-11-11 rn47w: the moving point lights (The Mace's lightning, muzzle flashes, blasts). The game's
// lighting (0x82142360) finds each object's two nearest point lights when it draws it and leaves them in its light
// block (+0x30 / +0x60 the colors, +0x40 / +0x70 the places, +0x50 / +0x80 1 / the radius), for the models and for
// the lightmapped world alike (rn47v's probe, lvl at: 214 world draws a frame carry the lightning, from 0x820C78C4
// and 0x820C7940). The native side gave the world only its object's light set's lights (The Mace has none) and a
// model only the light kept for it, which is often an older one taken by place: in a flash the ground, the crates,
// the tank and most soldiers stayed dark (lvl ar frame 2400: 23.0). rn47u's probe: the lightning is a light at about
// (-104, -8344, 1937), 1 / radius 0.000001, color 10 fading over ten frames; a muzzle flash 1 / radius 0.000833 or
// 0.001538, color 11.67 9.08 6.00, two to five frames.
// With this on, a native frame hands the frame's point lights to its draws: a lightmapped world draw up to two
// (after its set's own; the strongest first), a lit model one when it has none (chosen as the game chooses,
// rn47x). The lights are read from the scenes' light sets when the frame is built (rn47x); those seen in the
// block at the game's draws are kept as well (rn47w) and used only when no set can be read.
// rn47z: the choice is the game's own, object by object (0x82142360): the object's place is its matrix times its
// surface's first three floats; of the lights that reach it (0x82150050: within the range + 500 of that place) the
// one with the smallest squared distance over the range is the first, the next the second. The world takes both,
// a model the first. Before, a world draw whose own set already held two lights took no other (the lightning never
// reached the ground beside two lanterns) and a model with a kept light kept it (lvl ba frame 5500: the ground,
// the fence and the gun in hand dark in a flash).
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_moving_lights, true, "cod3/Debug",
                    "With cod3_native_vulkan, the point lights the game hands its draws (lightning, muzzle flashes, "
                    "blasts) light the lightmapped world and the models that have none kept; off: as before rn47w")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [acct2-bro] 2026-11-13 rn84a (the owner, 13:54, the BAR's rear sight on the island: "red circles those flicker";
// 14:10, the Forest: "The leaves are flickering"): rn47z hands the frame's moving point lights to every lit draw
// without a lightmap as a model, and the foliage shader's draws (the bushes) and the trees' leaves are such draws: a
// muzzle flash lit them by their cards' normals for its two to five frames. lb86's l86a (the BAR aimed, 30 live
// frames from 6200): the bushes right of the aperture at brightness 155 and warmth (R - B) 40 on 11 of the 30
// frames, 70 to 82 and 8 to 9 on the others; t88's c88 (the game's picture of the same frames): 72 to 81, never
// brighter; k86's marks: those bushes are the foliage shader's draws. The game's foliage shader adds a nearby light
// only by its height (c23, 0 at every draw read: rn46g), and rn47z left the trees out by intent (its probe counts
// the lit draws with a lightmap of their own "left as they were"); the leaves have no lightmap, so they slipped
// through. Bit 1: the foliage shader's draws take no moving light; bit 2: nor the trees' parts. 0: as rn47z.
REXCVAR_DEFINE_INT32(cod3_debug_ngl_side_moving_lights_skip, 3, "cod3/Debug",
                     "With cod3_debug_ngl_side_moving_lights, the draws the frame's moving point lights leave out: 1 "
                     "the foliage shader's (bushes), 2 the trees' parts, 3 both; 0: as before 2026-11-13")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native flicker 2026-11-17] fl6 (main 09:46, the stlo helper's chain24: on The Mace's flash frames 1740
// and 1860 the native picture is 85-96 where the game's is 77; rn48q: the game's block held flash lights no native set
// had): the
// moving lights frame by frame, both sides. fl6n: each frame's lights from the scenes' sets as the native frame takes
// them (place, range, color, the scenes whose sets hold it) and the draws it went to (lightmapped world draws and lit
// models, their places counted as objects, those it reached but lost to nearer lights, the plants left out, its
// falloff at the nearest and strongest draw). fl6g: each light the game's block held at its draws, by the game frame
// whose picture they made (the objects that took it in the block's first and second slot, its color there). Lines
// for lights that fall off (not the lightning), at most this many a run; 0: off. Debug, off by default.
REXCVAR_DEFINE_INT32(cod3_debug_ngl_side_flash_probe, 0, "cod3/Debug",
                     "With cod3_debug_ngl_side_moving_lights, log the frame's moving point lights on both sides, "
                     "native (fl6n) and the game's light block (fl6g), at most this many lines; 0: off")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native flicker 2026-11-17] fl7 (main 09:46; fl6's paired fs_fire runs on The Mace, E1 and Ew): the
// scenes' sets and the game's block hold the same flash lights on the same frames with the same colors, but the gun
// is lit a frame late:
// on a flash frame its box is darker than the game's (Ew 1455: -17.4, 1370: -6.6; E1 1366: -6.3) and on the next one
// brighter (Ew 1456: +17.5, 1328: +17.7; E1 1367: +8.7, 1491: +12.6), where the game's block no longer holds the light
// (fl6g: one object at most). A lit model takes the light the game handed its object at the game's last draw
// (side184), which holds the frame before's flash; rn47z replaces it only on draws a light of this frame reaches.
// With this on, a point light that was in the scenes' sets in the last frames and is in none now leaves every
// lightmapped world draw and lit model, as it leaves the game's block. Off: as before.
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_moving_lights_drop_ended, true, "cod3/Debug",
                    "With cod3_debug_ngl_side_moving_lights, a point light that left the scenes' sets (a muzzle "
                    "flash that ended) no longer lights the draws that kept it from the game's last draw; off: as "
                    "before 2026-11-17")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native] 2026-11-10 rn41q: the game's unlit effects, by the effect a node's pass was compiled from
// (PassEffect): the lanterns' glass (standard_7_1: both its passes 5DD7AA099EE15C4F, the color map x the corners'
// colors with the map's alpha, blended, no light, no fog) and their flames (standard_10: 1DF1E9465C1429B4, the same
// from the map's 8-frame strip at 24 frames a second, by the scene's time). Natively they were lit as plain surfaces
// (dim, and the flames' whole strip at once).
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_unlit_effects, true, "cod3/Debug",
                    "With cod3_native_vulkan, draw the game's unlit effects as it does (the lanterns' glass, "
                    "standard_7_1, and their animated flames, standard_10); off: lit as plain surfaces")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native] 2026-11-10 rn41x: the SpeedTree leaves lit as the game lights them (sub_823F5028's effect: vertex
// shader 51732ACF1B6A87C5, pixel shader 6189945E43D7FBC8). Per leaf: light = ambient (c17) + max(N . toward the sun
// (c60), 0) x the sun's color (c58) x the leaf's dimming (its vertex's float at +76, 0 to 1), N its normal (the float3
// at +96, turned with the tree); out = saturate(the leaf map x light), cut out where the map's alpha is under the
// level's fade (c18); no sun shadow and no other light (c59, c61 are 0 on St-Bert). Natively they were the map times
// a fixed dark green (0x3C6432), so the sunlit crowns came out dark. Read once, as the leaf meshes are made once.
// rn41y: the ambient, the sun's color and its way are the ones the game hands the leaf effect (ReadLeafLight).
REXCVAR_DEFINE_BOOL(cod3_debug_ngl_side_leaf_light, true, "cod3/Debug",
                    "With cod3_native_vulkan, light the trees' leaves as the game does (the scene's ambient plus the "
                    "sun by each leaf's normal and dimming, no shadow); off: a fixed dark green, as before")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

