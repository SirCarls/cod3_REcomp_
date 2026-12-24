# cod3mp - Call of Duty 3's multiplayer program (codmp_xenonf.xex), the
# second ReXGlue target next to cod3 (docs/MULTIPLAYER.md).
#
# Added by the top-level CMakeLists.txt (add_subdirectory). Its own folder
# because the codegen writes generated/rexglue.cmake next to the manifest:
# this folder's glue builds cod3mp, the top folder's builds cod3. The game
# code is the top folder's src/.

project(cod3mp LANGUAGES C CXX)

include(generated/rexglue.cmake)

set(COD3_SRC ${CMAKE_CURRENT_SOURCE_DIR}/../src)
include(${COD3_SRC}/game/camo/sources.cmake)  # [camo converter] 2026-12-22 COD3_CAMO_SOURCES: the camo classes, one list for both programs
include(${COD3_SRC}/game/gloves/sources.cmake)  # [camo converter] 2026-12-22 COD3_GLOVES_SOURCES: the glove classes, one list for both programs

# The campaign's port code (F2, the ~ console, raw mouse aim, the frame
# limiter, FOV, native resolution ...) and this program's own. A shared
# file's hooks and addresses become this program's through
# game/mp/mp_aliases.h and game/mp/addresses_mp.h, which tools/mp_aliases.py
# makes from config/campaign_map.tsv (every campaign function and address
# a shared file uses, checked in both images); campaign-only code (films,
# battle actions, the campaign's own menu pages) is left out or bound to
# nothing (game/mp/campaign_only.cpp).
set(COD3MP_SOURCES
    ${COD3_SRC}/main_mp.cpp
    ${COD3_SRC}/cod3mp_app.cpp
    ${COD3_SRC}/game/button_prompts.cpp  # [mp-menus] keys and controller buttons in the game's prompts, per player; its pad state hook calls the keybinds' too
    ${COD3_SRC}/game/use_hold.cpp  # [acct2-decomp] how long Use is held, and the hints' words (cod3_use_hold_ms)
    ${COD3_SRC}/game/use_hold_check.cpp  # the hold in real time (both programs)
    ${COD3_SRC}/game/use_hold_clock.cpp
    ${COD3_SRC}/game/binoc_timing.cpp  # [rexglue-native thread2] 2026-11-24 the player's per-step timers at any frame rate
    ${COD3_SRC}/game/seat_yaw.cpp  # [rexglue-native thread2] 2026-12-01 the vehicle seat turn, one per local player (VEHICLES V5; V1 probe)
    ${COD3_SRC}/game/cheat_guard.cpp
    ${COD3_SRC}/game/cheat_watch.cpp
    ${COD3_SRC}/game/color_output.cpp
    ${COD3_SRC}/game/crt_native.cpp  # [native-crt] the C runtime's busiest functions as native code
    ${COD3_SRC}/game/fmod_native.cpp  # [native-fmod] FMOD's reverb kernel as native code
    ${COD3_SRC}/game/lzo_native.cpp  # [native-lzo] the game's LZO1X decompressor as native code
    ${COD3_SRC}/game/grass_native.cpp  # [native1201] 2026-12-01 the grass cull (ultrawide.cpp's hook calls it)
    ${COD3_SRC}/game/native_capture.cpp  # [native1201] 2026-12-01 real-call captures (testing)
    ${COD3_SRC}/game/crt_math_native.cpp  # [native-math] the C runtime's math and character functions as native code
    ${COD3_SRC}/game/fmod_resampler_native.cpp  # [native-resampler] FMOD's linear resampler as native code
    ${COD3_SRC}/game/fmod_mix_native.cpp  # [native-fmod-mix] FMOD's channel mix kernels as native code
    ${COD3_SRC}/game/fmod_resampler.cpp  # [native-resampler] its arithmetic
    ${COD3_SRC}/game/fmod_resampler_check.cpp  # [native-resampler] compared with the game's own code
    ${COD3_SRC}/game/fmod_mix_kernels.cpp  # [native-fmod-mix] sounds added into the mix
    ${COD3_SRC}/game/fmod_mix_ramp.cpp  # [native-fmod-mix] the same while a volume or pan changes
    ${COD3_SRC}/game/fmod_mix_connection.cpp  # [native-fmod-mix] which of them a sound takes
    ${COD3_SRC}/game/fmod_mix_check.cpp  # [native-fmod-mix] compared with the game's own code
    ${COD3_SRC}/game/native_check.cpp  # how a native version is compared with the game's own code, at start and in play
    ${COD3_SRC}/game/native_guest_access.cpp  # guest memory for the native versions
    ${COD3_SRC}/game/crt_printf_native.cpp  # [native-printf] the C runtime's formatted output, sprintf and the like, as native code
    ${COD3_SRC}/game/crt_strtol_native.cpp  # [native-strtol] the C runtime's atoi, strtol and strtoul as native code
    ${COD3_SRC}/game/text_copy_check.cpp  # [acct2-main] 2026-11-21 dev check: the game's copies of our translated text (cod3_text_copy_check)
    ${COD3_SRC}/game/text_buffers.cpp  # [acct2-main] 2026-11-21 texts longer than the game's fixed buffers, whole (cod3_text_whole)
    ${COD3_SRC}/game/diagnostics.cpp
    ${COD3_SRC}/game/engine.cpp
    ${COD3_SRC}/game/anim_clock.cpp  # [claude-9b] animation clocks in real time (cod3_fix_ui_clock, cod3_fix_frame_param)
    ${COD3_SRC}/game/coronas.cpp  # [claude-9b] light coronas fade at the same speed at any frame rate (cod3_fix_corona_fade)
    ${COD3_SRC}/game/fx_timing.cpp  # [acct2-cod3-fx] the effects frame by frame (cod3_debug_fx_frames), smoke flicker
    ${COD3_SRC}/game/muzzle_light.cpp  # [claude-9b-think] muzzle-flash lights held for a time, not one drawn frame (cod3_muzzle_light_ms)
    ${COD3_SRC}/game/tracer_start.cpp  # [split-sky] 2026-12-23 a tracer is drawn only once its flight has started (cod3_fix_early_tracers)
    ${COD3_SRC}/game/fov.cpp
    ${COD3_SRC}/game/gun_approach.cpp  # [rexglue-native thread2] V2: the gun's stance offset at the console's speed at any fps (cod3_debug_gun_approach_old; both programs)
    ${COD3_SRC}/game/frame_rate.cpp
    ${COD3_SRC}/game/picture_rate.cpp  # the frame rate limit in films and loading screens (both programs)
    ${COD3_SRC}/game/game_time.cpp  # the game's one clock and Sys_Milliseconds (both programs)
    ${COD3_SRC}/game/function_profiler.cpp
    ${COD3_SRC}/game/game_api.cpp
    ${COD3_SRC}/game/gpu_wait.cpp
    ${COD3_SRC}/game/d3d_bypass.cpp  # [native1201] 2026-12-01
    ${COD3_SRC}/game/d3d_bypass_check.cpp  # [native1201] 2026-12-01 proof check
    ${COD3_SRC}/x360_native/gpu/d3d_no_hardware.cpp  # [x360-native-gpu-mem] 2026-12-16 shared X360 D3D no-hardware bypass
    ${COD3_SRC}/x360_native/gpu/d3d_gamma.cpp  # [x360-native-gpu-mem] 2026-12-16 shared X360 D3D 256-entry gamma ramp
    ${COD3_SRC}/x360_native/gpu/xenos_texture.cpp  # [x360-native-gpu-mem] 2026-12-16 shared Xenos texture fetch decoder
    ${COD3_SRC}/x360_native/gpu/xenos_vertex.cpp  # [x360-native-gpu-mem] 2026-12-16 shared Xenos packed vertex decoder
    ${COD3_SRC}/x360_native/gpu/d3d_queries.cpp  # [x360-native-gpu-mem-w2] 2026-12-16 shared X360 D3D query responder
    ${COD3_SRC}/x360_native/gpu/d3d_skip_draws.cpp  # [x360-native-gpu-mem-w2] 2026-12-16 shared X360 D3D draw-skip gate
    ${COD3_SRC}/x360_native/mem/native_arena64.cpp  # [x360-native-gpu-mem] 2026-12-16 cross-platform 64-bit virtual arena
    ${COD3_SRC}/x360_native/mem/handle_table64.cpp  # [x360-native-gpu-mem] 2026-12-16 generation-checked 32->64 handle bridge
    ${COD3_SRC}/game/hd_textures.cpp
    ${COD3_SRC}/game/job_wait.cpp
    ${COD3_SRC}/game/job_wake.cpp
    ${COD3_SRC}/game/keybinds/binds.cpp  # [keybinds] keys that call the game's own actions
    ${COD3_SRC}/game/keybinds/model.cpp  # [keybinds]
    ${COD3_SRC}/game/keybinds/pad_model.cpp  # [acct2-main] the controller's own binds per player (split screen)
    ${COD3_SRC}/game/keybinds/pad_binds.cpp  # [acct2-main]
    ${COD3_SRC}/game/level_hooks.cpp
    ${COD3_SRC}/game/machine_profile.cpp
    ${COD3_SRC}/game/mouse_look.cpp
    ${COD3_SRC}/game/addmesh_native.cpp  # [native1201] nglListAddMesh as native code
    ${COD3_SRC}/game/blend_native.cpp  # [native1201] 2026-12-01 quaternion blend and 4x4 cofactor as native code
    ${COD3_SRC}/game/mouse_filter.cpp  # [rexglue-native thread2 mousehz M3] motion outside SDL's queue
    ${COD3_SRC}/game/mouse_test.cpp  # [rexglue-native thread2 mousehz] the mouse's test switches
    ${COD3_SRC}/f2/f2_accel.cpp  # [f2-menus] 2026-11-11 mouse acceleration, sensitivity randomizer and scales (the ports' shared file)
    ${COD3_SRC}/f2/f2_crosshair_cs2.cpp  # [acct2-ocr] 2026-11-14 CS2's crosshair, every option, one per split-screen player
    ${COD3_SRC}/f2/crosshair_cs2_code.cpp  # [acct2-decomp] CS2's share codes (copied in by acct2-ocr)
    ${COD3_SRC}/game/pc_menu.cpp  # [mp-menus] mouse and keyboard in the game's menus, shared with the campaign
    ${COD3_SRC}/game/perf_stats.cpp
    ${COD3_SRC}/game/menu_blur.cpp  # [menu-flicker] the blurred picture behind an open menu, in both programs
    ${COD3_SRC}/game/post_effects.cpp  # [post-effects] depth of field and motion blur on or off, in both programs
    ${COD3_SRC}/game/menu_video_rows.cpp  # [menus-categories] the video rows of Pause > OPTIONS > VIDEO
    ${COD3_SRC}/game/options_pages.cpp  # [menus-categories] which rows each Options category page has
    ${COD3_SRC}/game/print_hooks.cpp
    ${COD3_SRC}/game/relaunch.cpp
    ${COD3_SRC}/game/native_input.cpp  # [native1201] the game's XInput wrappers natively (cod3_native_input)
    ${COD3_SRC}/game/rumble.cpp  # [rumble] the first controller doesn't vibrate while the keyboard and mouse are in use
    ${COD3_SRC}/game/render_resolution.cpp
    ${COD3_SRC}/game/list_memory.cpp  # [claude-9b-think] the render lists' frame memory: room past its end, measured; scene nodes checked (split screen's 2-4 views share one frame's lists)
    ${COD3_SRC}/game/native_memory.cpp  # [memory-360] 2026-11-11 the game's memory past the Xbox 360's limits: a report (cod3_native_memory_report) and more streaming banks (cod3_native_stream_banks_extra), both off; both programs
    ${COD3_SRC}/game/native_memory_shadow.cpp  # [memory-360] 2026-11-11 stage 3's test: which arena-0 allocations reach the graphics side (cod3_native_memory_shadow, off; moves nothing); both programs
    ${COD3_SRC}/game/ngl_census.cpp  # [acct2-bro] cod3_debug_ngl_census: what NGL draws a frame (logging only)
    ${COD3_SRC}/game/ngl_side.cpp  # [acct2-bro] cod3_debug_ngl_side: the frame drawn by ngl_vk beside the GPU emulation (a check)
    ${COD3_SRC}/game/picture_queue.cpp  # [microstutter] 2026-12-22 finished pictures wait in line for their show time
    ${COD3_SRC}/game/window_pictures.cpp  # [microstutter] 2026-12-22 the images of the pictures the window shows
    ${COD3_SRC}/game/texture_announcements.cpp  # [hd-textures] 2026-12-22 the game's word that a texture arrives or leaves
    ${COD3_SRC}/game/texture_loading/texture_loader.cpp  # [hd-textures] 2026-12-22 reads and unpacks pictures on helper threads
    ${COD3_SRC}/game/texture_loading/texture_memory.cpp  # [hd-textures] 2026-12-22 how much memory the loaded pictures may take
    ${COD3_SRC}/game/texture_loading/worker_priority.cpp  # [hd-textures] 2026-12-22 helper threads give way to the game's own
    ${COD3_SRC}/game/model_light.cpp  # [rexglue-native thread2] 2026-12-01 fix A: the model light, with cod3mp's addresses (fixa-p1/MP-DIFF.md)
    ${COD3_SRC}/game/pass_values.cpp  # [rexglue-native thread2] 2026-12-01 fix A phase A2: cod3mp's per-pass fill (0x8215ACD8), pass_fill.inc made below
    ${COD3_SRC}/game/ngl_camo.cpp  # [acct2-bro] 2026-11-22 Camo lane: camos on the first-person guns (native)
    ${COD3_CAMO_SOURCES}  # [camo converter] 2026-12-22 the camo classes ngl_camo.cpp hands the work to (src/game/camo/sources.cmake)
    ${COD3_SRC}/game/ngl_gloves.cpp  # [camo converter] 2026-12-22 other games' first-person arms and gloves (native)
    ${COD3_GLOVES_SOURCES}  # [camo converter] 2026-12-22 the glove classes ngl_gloves.cpp hands the work to (src/game/gloves/sources.cmake)
    ${COD3_SRC}/game/ngl_renderer_textures.cpp  # [camo converter] 2026-12-22 the renderer's textures, as the camos and gloves ask for them
    ${COD3_SRC}/game/ngl_renderer_meshes.cpp  # [camo converter] 2026-12-22 the renderer's shapes, as the gloves ask for them
    ${COD3_SRC}/game/screenshot.cpp
    ${COD3_SRC}/game/script_fiber.cpp
    ${COD3_SRC}/game/script_threads.cpp
    ${COD3_SRC}/game/settings_sync.cpp
    ${COD3_SRC}/game/cgame_view_shape.cpp  # [thread2 V11] the same, per split-screen view
    ${COD3_SRC}/game/sound_stall.cpp  # [voice] voices played twice: the sound library's stuck-sound check, in both programs
    ${COD3_SRC}/game/shadows.cpp
    ${COD3_SRC}/game/package_stack_per_thread.cpp  # [world-gaps] 2026-12-22 each thread keeps its own stack of asset packages (cod3_package_stack_per_thread)
    ${COD3_SRC}/game/speedtree_fix.cpp  # [speedtree] the trees' buffers released once, and only those made
    ${COD3_SRC}/game/thread_profiler.cpp
    ${COD3_SRC}/game/ultrawide.cpp
    ${COD3_SRC}/game/hud_area.cpp  # [thread2 hudarea] 2026-12-01 each player's HUD area, per split-screen view
    ${COD3_SRC}/game/view_cull.cpp  # [acct2-bro] 2026-11-29 D14: the game's on-screen check as wide as each view
    ${COD3_SRC}/game/world_pass.cpp  # [thread2 widescreen] 2026-12-07 the native world pass, each view its own (cod3_native_world_pass, off)
    ${COD3_SRC}/game/model_draw.cpp  # [thread2 widescreen] 2026-12-07 the world pass's static models: the game's draw 0x82440358 (model_draw.inc, made below)
    ${COD3_SRC}/game/console_budgets.cpp  # [acct2-decomp] 2026-11-22 detail and grass drawn farther than on the 360
    ${COD3_SRC}/game/voice_language.cpp  # [acct2-ocr] Voices from another disc (mp/ banks), heard from the next map
    ${COD3_SRC}/game/text_language.cpp  # [acct2-ocr] the game's text in another language, switchable (its own hook of cod3mp's lookup)
    ${COD3_SRC}/game/text_rekey.cpp  # [acct2-main] 2026-11-15 a text set from a key follows a change of the text language
    ${COD3_SRC}/game/font_fill.cpp  # [acct2-ocr] the glyphs the game's fonts lack, added in memory
    ${COD3_SRC}/ui/text_overlay.cpp  # [acct2-ocr] Russian/Chinese/Japanese/Korean text, drawn by us
    ${COD3_SRC}/ui/text_native.cpp  # [acct2-ocr] the same text drawn through the game's own text path
    ${COD3_SRC}/game/color_text.cpp  # [acct2-ocr] color codes inside a line (names)
    ${COD3_SRC}/game/viewmodel.cpp  # [claude-9b] weapon offsets with Counter-Strike 2's commands
    ${COD3_SRC}/game/viewmodel_flip.cpp  # [claude-9b] the weapon in the left hand (cod3_viewmodel_flip, _2 to _4)
    ${COD3_SRC}/game/surface_passes.cpp  # [split-speed] 2026-12-22 leaves out surface values that nobody reads
    ${COD3_SRC}/game/render_job.cpp  # [split-speed] 2026-12-22 the render job beside the main thread
    ${COD3_SRC}/game/aim_sensitivity.cpp  # [claude-9b] sensitivity per weapon class, per player
    ${COD3_SRC}/game/pad_settings.cpp  # [acct2-ocr] 2026-11-07 the controller settings as console settings
    ${COD3_SRC}/game/menu_controller.cpp  # [acct2-ocr] 2026-11-07 Pause > OPTIONS > CONTROLLER's port rows
    ${COD3_SRC}/game/menu_hold_rows.cpp  # SPRINT BUTTON, USE ON CONTROLLER, USE ON KEYBOARD (both programs)
    ${COD3_SRC}/game/menu_port_rows.cpp  # [acct2-ocr] 2026-11-07 the port's settings rows of Pause > OPTIONS
    ${COD3_SRC}/game/sticky_aim.cpp  # [claude-9b] Sticky Aim at a fixed 60 Hz
    ${COD3_SRC}/game/movement/finished_commands_mp.cpp  # the one hook on a finished usercmd
    ${COD3_SRC}/game/movement/sprint_choice.cpp  # each player's Sprint button choice (both programs)
    ${COD3_SRC}/game/movement/sprint_latch.cpp  # what a tap of the sprint button does (both programs)
    ${COD3_SRC}/game/movement/sprint_log.cpp  # tests: cod3_debug_sprint (both programs)
    ${COD3_SRC}/game/movement/tap_sprint.cpp  # one player's sprint button, joined to the game (both programs)
    ${COD3_SRC}/game/movement/sprint_mp.cpp  # each split-screen player's sprint button
    ${COD3_SRC}/game/movement/rules.cpp  # [claude-9b-think] the movement rules' plain logic (stage 1: the match decision)
    ${COD3_SRC}/game/movement/hooks_mp.cpp  # [claude-9b-think] stage 1: movement settings, decision and logs; moves nothing
    ${COD3_SRC}/game/movement/touch_pace_mp.cpp  # [acct2-ocr] the touches after a move, 60 a game second per player
    ${COD3_SRC}/game/movement/levitate_probe_mp.cpp  # [acct2-ocr] dev: the levitation glitch probe (cod3_debug_levitate, off)
    ${COD3_SRC}/game/movement/stuck_fix_mp.cpp  # [acct2-ocr] the levitation fix: the stuck fix frees players from walls only (levitation_fix)
    ${COD3_SRC}/game/protected_dvars.cpp  # [acct2-bro] for stuck_fix_mp.cpp's levitation_fix rule (only the campaign built it)
    ${COD3_SRC}/game/vehicle_fixes.cpp  # [rexglue-native thread2] 2026-12-01 vehicles: a freed vehicle lets its riders out, 18-bit handle generations (GAMEPLAY_PATCHES 10)
    ${COD3_SRC}/game/watchdog.cpp
    ${COD3_SRC}/game/mp/campaign_only.cpp
    ${COD3_SRC}/game/mp/campaign_stubs.cpp
    ${COD3_SRC}/game/mp/controls_mp.cpp
    ${COD3_SRC}/game/mp/hud_mp.cpp
    ${COD3_SRC}/game/mp/map_packs_mp.cpp  # [acct2-main] map packs copied in by hand: their folder name and header at start
    ${COD3_SRC}/game/mp/menus_mp.cpp
    ${COD3_SRC}/game/mp/options_mp.cpp  # [mp-menus] FIELD OF VIEW and FOV SCALE on Options > Gameplay; [menus-categories] Pause > OPTIONS as category pages
    ${COD3_SRC}/game/mp/session.cpp
    ${COD3_SRC}/game/mp/packet_sizes_mp.cpp  # [online-tests] damaged network packets are refused
    ${COD3_SRC}/game/mp/player_places_mp.cpp  # [online-tests] damaged network messages are refused
    ${COD3_SRC}/game/mp/peer_guard_mp.cpp  # [acct2-main] peer messages the game's handlers don't check (a position update for another console's player)
    ${COD3_SRC}/game/mp/test_autojoin_mp.cpp  # [claude-9b] tests: each local player joins a team and picks a class (cod3_test_autojoin)
    ${COD3_SRC}/game/mp/test_team_gate_mp.cpp  # [mp-teamdeath] tests: nobody is in play before choosing a team, or hurt right after (cod3_test_team_gate)
    ${COD3_SRC}/game/mp/test_late_session_mp.cpp  # [mp-teamdeath] tests: a session that comes late, for the wait in round_start_mp.cpp (cod3_test_late_session)
    ${COD3_SRC}/game/mp/test_syslink_mp.cpp  # [claude-9b-think] tests: host or join a system link match from the front end (cod3_test_syslink)
    ${COD3_SRC}/game/mp/test_match_timelimit_mp.cpp  # [rexglue-native thread2] tests: a split-screen match ends by the create page's shortest time limit (cod3_test_match_timelimit)
    ${COD3_SRC}/game/mp/pose_debug_mp.cpp  # [claude-9b] rival players' poses between draws, measurement (cod3_debug_pose_mp)
    ${COD3_SRC}/game/frame_step.cpp  # a frame's game time: none lost in long frames or slow motion (both programs)
    ${COD3_SRC}/game/sound_start.cpp  # every sound starts in the frame that asks for it (both programs)
    ${COD3_SRC}/game/sound_mixer.cpp  # after a freeze the sounds go on where they would be without it (both programs)
    ${COD3_SRC}/game/sound_sync_log.cpp  # a check that scenes stay in step with their sound (both programs)
    ${COD3_SRC}/game/sound_pace_log.cpp  # a log of how fast the sound output runs (both programs)
    ${COD3_SRC}/game/client_look.cpp  # in long frames sounds, effects and messages are handled between the updates too
    ${COD3_SRC}/game/mp/mode_clock_mp.cpp  # timers on the screen keep real time in slow motion
    ${COD3_SRC}/game/mp/long_frame_input_mp.cpp  # below 10 fps the stick turns for the whole frame
    ${COD3_SRC}/game/mp/server_step_mp.cpp  # [claude-9b] the host's game in fixed updates (cod3mp_server_hz, off until tested)
    ${COD3_SRC}/game/pose_blend.cpp  # [acct2-main] 2026-11-28 round K: the host's soldiers drawn between updates (cod3_blend_pose_bones, both programs)
    ${COD3_SRC}/game/ride_test.cpp  # [rexglue-native thread2 helper] 2026-12-01 tests: a vehicle ride through the game's use (cod3_test_ride), vehicle counters (both programs)
    ${COD3_SRC}/game/ride_bones.cpp  # [rexglue-native thread2] 2026-12-01 VEHICLES V4: each split-screen player's ridden vehicle's turret between updates (cod3_blend_ride_bones, both programs)
    ${COD3_SRC}/game/effects_clock.cpp  # [clock-effects-audit] smoke, fire, sparks and rain keep the game's time (cod3_fix_effects_clock)
    ${COD3_SRC}/game/vehicle_camera.cpp  # [clock-effects-audit] the camera behind a vehicle at any frame rate (cod3_fix_vehicle_camera_speed)
    ${COD3_SRC}/game/flickering_lights.cpp  # [clock-effects-audit] lights flicker at one speed at any frame rate (cod3_fix_light_flicker)
    ${COD3_SRC}/game/split_screen/local_players.cpp  # [clock-effects-audit] who plays on this screen
    ${COD3_SRC}/game/level_areas/loaded_areas.cpp  # [nglvk-classes] 2026-12-22 which areas of the level are in memory
    ${COD3_SRC}/game/level_areas/area_assets.cpp  # [nglvk-classes] 2026-12-22 what one area of a level brought along
    ${COD3_SRC}/game/level_areas/model_copies.cpp  # [nglvk-classes] 2026-12-22 the same model from an area that stays
    ${COD3_SRC}/game/level_areas/model_user.cpp  # [nglvk-classes] 2026-12-22 a thing in the level and the models it uses
    ${COD3_SRC}/game/level_areas/unloaded_area_models.cpp  # [nglvk-classes] 2026-12-22 nothing keeps using an unloaded area's models (cod3_fix_unloaded_models)
    ${COD3_SRC}/game/split_screen/own_value.cpp  # [clock-effects-audit] one value of the game, kept apart for each player
    ${COD3_SRC}/game/split_screen/view_clock_watch.cpp  # [clock-effects-audit] logs whether all views show one moment (cod3_debug_split_screen_values)
    ${COD3_SRC}/game/split_screen/view_values.cpp  # [clock-effects-audit] gun sprint, concussion fade and gun tint for each player (cod3_split_screen_own_values)
    ${COD3_SRC}/game/split_screen/tracer_count.cpp  # [clock-effects-audit] counts tracers (cod3_debug_split_screen_values)
    ${COD3_SRC}/game/mp/motion_steps_mp.cpp  # [acct2-cod3-motion] how drawn things and the camera move frame to frame, measurement (cod3mp_debug_entity_steps)
    ${COD3_SRC}/game/mp/title_update_hq_mp.cpp  # [rexglue-native] title update 3's Headquarters radio fix, redone on the disc code: cod3_tu_hq_radio
    ${COD3_SRC}/game/mp/command_guard_mp.cpp  # [waw-decomp] 2026-11-16 no command from a map name or an unshipped .cfg
    ${COD3_SRC}/game/mp/map_change_mp.cpp  # [rexglue-native thread2] a map change closes the local players' menus first
    ${COD3_SRC}/game/mp/map_session_mp.cpp  # [rexglue-native thread2 mp-nosession] a map command with no lobby session gets one, the lobby's way (cod3mp_debug_map_session)
    ${COD3_SRC}/game/mp/refill_alive_mp.cpp  # [mp-teamdeath] a peer whose player was freed is no longer marked alive, so the next level start asks for a team
    ${COD3_SRC}/game/mp/new_gun_start_mp.cpp  # [world-gaps] 2026-12-22 a new first-person gun starts its animation (cod3_new_gun_starts_animation)
    ${COD3_SRC}/game/mp/running_gun_animation_mp.cpp  # [world-gaps] 2026-12-22 each player's gun waits only for its own animations (cod3_gun_animation_per_player)
    ${COD3_SRC}/game/mp/split_screen_lights.cpp  # [split-speed] 2026-12-23 every split-screen view gets the light of shots (cod3_split_screen_lights)
    ${COD3_SRC}/game/test_player_mover.cpp  # [world-gaps] 2026-12-22 tests only: a player at an exact place
    ${COD3_SRC}/game/split_screen/full_detail.cpp  # [world-gaps] 2026-12-22 what the console leaves out in split screen is drawn (cod3_split_screen_full_detail)
    ${COD3_SRC}/game/split_screen/gun_effect_views.cpp  # [world-gaps] 2026-12-22 who sees a gun's flash and smoke in split screen (cod3_debug_split_screen_guns)
    ${COD3_SRC}/game/split_screen/tracer_views.cpp  # [world-gaps] 2026-12-22 the tracers of the players' bullets in the views of the others
    ${COD3_SRC}/game/split_screen/test_meeting.cpp  # [world-gaps] 2026-12-22 tests only: cod3_test_meeting
    ${COD3_SRC}/game/split_screen/test_fall.cpp  # [world-gaps] 2026-12-22 tests only: cod3_test_fall
    ${COD3_SRC}/game/mp/round_start_mp.cpp  # [mp-teamdeath] a match's first round starts once this PC's players have their places in the session
    ${COD3_SRC}/game/mp/vehicle_exit_mp.cpp  # [rexglue-native thread2] V20: leaving a tank resets the leaver's HUD mode; vehicle-exit trace (cod3mp_debug_vehicle_exits)
    ${COD3_SRC}/render/rust_renderer.cpp  # [rust-renderer] the Rust renderer's library, checked at start
    ${COD3_SRC}/render/native_compare.cpp  # [rexglue-native] 2026-11-09 ngl_side.cpp's live compare (cod3mp doesn't attach it yet: off)
    ${COD3_SRC}/test_input.cpp
    ${COD3_SRC}/ui/announcement_feed.cpp
    ${COD3_SRC}/ui/console_pages.cpp
    ${COD3_SRC}/ui/console_view.cpp
    ${COD3_SRC}/ui/dvar_domain.cpp
    ${COD3_SRC}/ui/dvar_help.cpp
    ${COD3_SRC}/ui/game_console.cpp
    ${COD3_SRC}/ui/f2_tour.cpp  # [rexglue-native-f2] 2026-11-11 f2t1 the F2 window's test-only tour (cod3_debug_f2_tour, off)
    ${COD3_SRC}/ui/hud_overlay.cpp
    ${COD3_SRC}/ui/f2_hold_or_press.cpp  # F2 > CONTROLS > Controller > Hold or press (both programs)
    ${COD3_SRC}/ui/crosshair_texture.cpp  # [acct2-ocr] the game's crosshair drawn sharp (task 125)
    ${COD3_SRC}/ui/problem_log.cpp
    ${COD3_SRC}/ui/server_tab.cpp  # [acct2-ocr] F2 > Game > Server in cod3mp (matches this PC plays alone)
    ${COD3_SRC}/ui/camo_tab.cpp  # [acct2-bro] 2026-11-22 Camo lane: F2 > Game > Camos, per player and per gun
    ${COD3_SRC}/ui/gun_choice_section.cpp  # [camo converter] 2026-12-22 the rows camo_tab.cpp shows twice, for camos and for arms
    ${COD3_SRC}/ui/theme.cpp
    ${COD3_SRC}/ui/waw_dvars.cpp
    ${COD3_SRC}/menukit/menukit_data.cpp  # [waw-decomp/menus2] 2026-11-23 menukit, the native menus' core
    ${COD3_SRC}/menukit/menukit_nav.cpp  # [waw-decomp/menus2]
    ${COD3_SRC}/ui/menus/cod3_menukit.cpp  # [waw-decomp/menus2] native menus: Pause > OPTIONS
    ${COD3_SRC}/ui/menus/cod3_menukit_draw.cpp  # [waw-decomp/menus2] native menus: both looks
)

if(WIN32)
    add_executable(cod3mp WIN32 ${COD3MP_SOURCES})
else()
    add_executable(cod3mp ${COD3MP_SOURCES})
endif()

# Both programs in one folder: each starts the other (game/relaunch.h), and
# the setup tool packs them together.
set_target_properties(cod3mp PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})

# COD3_MP: shared files pick this program's generated headers and values
# (game/program.h, game/addresses.h). The alias header goes into this
# target's own sources only, never into the generated code (cod3mp_recomp),
# where it would rename this program's functions.
target_compile_definitions(cod3mp PRIVATE COD3_MP=1)
target_include_directories(cod3mp PRIVATE ${COD3_SRC})
# [pkg-1215] 2026-12-15 xplat/game_title.h (XPLAT_DIR: the top folder's)
target_include_directories(cod3mp PRIVATE "${XPLAT_DIR}/include")

# [rexglue-native thread2] 2026-12-01 fix A phase A2: cod3mp's pass_fill.inc (0x8215ACD8 and its helpers), made at
# build time from this machine's recompiler output into the build folder, as the campaign's (../CMakeLists.txt). The
# two ports round exactly as the generated code does: nothing fused, nothing moved across a flush switch.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(COD3MP_PASS_FILL_DIR "${CMAKE_CURRENT_BINARY_DIR}/pass_fill")
file(GLOB COD3MP_RECOMP_OUTPUT CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/generated/codmp/cod3mp_recomp.*.cpp")
add_custom_command(
    OUTPUT "${COD3MP_PASS_FILL_DIR}/pass_fill.inc"
    COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/../tools/gen_pass_fill.py" --program cod3mp
            --generated "${CMAKE_CURRENT_SOURCE_DIR}/generated/codmp" --out "${COD3MP_PASS_FILL_DIR}/pass_fill.inc"
            ${COD3_PASS_FILL_FLAGS}
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/../tools/gen_pass_fill.py" ${COD3MP_RECOMP_OUTPUT}
    COMMENT "Making cod3mp's pass_fill.inc (the game's per-pass fill, from the recompiler output)"
    VERBATIM)
target_sources(cod3mp PRIVATE "${COD3MP_PASS_FILL_DIR}/pass_fill.inc")
set_source_files_properties("${COD3MP_PASS_FILL_DIR}/pass_fill.inc" PROPERTIES HEADER_FILE_ONLY ON GENERATED ON)
set_source_files_properties(${COD3_SRC}/game/pass_values.cpp PROPERTIES
    OBJECT_DEPENDS "${COD3MP_PASS_FILL_DIR}/pass_fill.inc"
    COMPILE_OPTIONS "-ffp-contract=off;$<$<CXX_COMPILER_ID:Clang,AppleClang>:-ffp-model=strict>;$<$<CXX_COMPILER_ID:GNU>:-frounding-math>")
set_source_files_properties(${COD3_SRC}/game/model_light.cpp PROPERTIES COMPILE_OPTIONS
    "-ffp-contract=off;$<$<CXX_COMPILER_ID:Clang,AppleClang>:-ffp-model=strict>;$<$<CXX_COMPILER_ID:GNU>:-frounding-math>")
target_include_directories(cod3mp PRIVATE "${COD3MP_PASS_FILL_DIR}")
# [thread2 widescreen] 2026-12-07 cod3mp's model_draw.inc (0x82440358, its callees and the AddNodes), made at build
# time from this machine's recompiler output into the build folder, as the campaign's (../CMakeLists.txt).
set(COD3MP_MODEL_DRAW_DIR "${CMAKE_CURRENT_BINARY_DIR}/model_draw")
add_custom_command(
    OUTPUT "${COD3MP_MODEL_DRAW_DIR}/model_draw.inc"
    COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/../tools/gen_model_draw.py" --program cod3mp
            --generated "${CMAKE_CURRENT_SOURCE_DIR}/generated/codmp" --out "${COD3MP_MODEL_DRAW_DIR}/model_draw.inc"
            ${COD3_PASS_FILL_FLAGS}
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/../tools/gen_model_draw.py" ${COD3MP_RECOMP_OUTPUT}
            "${CMAKE_CURRENT_SOURCE_DIR}/generated/codmp/cod3mp_init.cpp"
    COMMENT "Making cod3mp's model_draw.inc (the game's static-model draw, from the recompiler output)"
    VERBATIM)
target_sources(cod3mp PRIVATE "${COD3MP_MODEL_DRAW_DIR}/model_draw.inc")
set_source_files_properties("${COD3MP_MODEL_DRAW_DIR}/model_draw.inc" PROPERTIES HEADER_FILE_ONLY ON GENERATED ON)
set_source_files_properties(${COD3_SRC}/game/model_draw.cpp PROPERTIES
    OBJECT_DEPENDS "${COD3MP_MODEL_DRAW_DIR}/model_draw.inc"
    COMPILE_OPTIONS "-ffp-contract=off;$<$<CXX_COMPILER_ID:Clang,AppleClang>:-ffp-model=strict>;$<$<CXX_COMPILER_ID:GNU>:-frounding-math>")
target_include_directories(cod3mp PRIVATE "${COD3MP_MODEL_DRAW_DIR}")
target_link_libraries(cod3mp PRIVATE inputkit::inputkit)  # [input-port] 2026-11-24 (the top folder adds it)
# [waw-decomp/menus2] 2026-11-23 the native menus' file, built in and copied as the campaign's CMakeLists.txt does
# [rexglue-native] 2026-11-23 22:10 normalised, so ninja sees one spelling of the path (fresh configures failed with
# "multiple rules generate .../pause_options.toml"); board 21:52.
# [win-builds] 2026-11-24 recomp/menus/, not recomp/assets/ (left out of the release: the 2.55.1 configure stopped here)
cmake_path(SET COD3MP_MENUS_TOML NORMALIZE "${COD3_SRC}/../menus/cod3/pause_options.toml")
file(READ "${COD3MP_MENUS_TOML}" COD3_MENU_PAUSE_OPTIONS)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${COD3MP_MENUS_TOML}")
configure_file("${COD3_SRC}/ui/menus/cod3_menus_data.inc.in"
               "${CMAKE_CURRENT_BINARY_DIR}/menus_data/cod3_menus_data.inc" @ONLY)
add_custom_command(TARGET cod3mp POST_BUILD
                   COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:cod3mp>/menus/cod3"
                   COMMAND ${CMAKE_COMMAND} -E copy_if_different "${COD3MP_MENUS_TOML}"
                           "$<TARGET_FILE_DIR:cod3mp>/menus/cod3/pause_options.toml")
target_include_directories(cod3mp PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/menus_data")
if(MSVC OR CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
    target_compile_options(cod3mp PRIVATE "/FI${COD3_SRC}/game/mp/mp_aliases.h")
else()
    target_compile_options(cod3mp PRIVATE "-include${COD3_SRC}/game/mp/mp_aliases.h")
endif()

rexglue_setup_target(cod3mp GPU_PLUGINS xenos)
cod3_render_link(cod3mp)  # [rust-renderer] made by the top folder's cmake/cod3_render.cmake

# [acct2-bro] ngl_vk, the native renderer's Vulkan library, when the top folder found it (cod3_debug_ngl_side; without
# it the check only counts).
if(TARGET ngl_vk)
    target_link_libraries(cod3mp PRIVATE ngl_vk)
    target_compile_definitions(cod3mp PRIVATE COD3_NGL_VK=1)
    # [rexglue-native thread2] 2026-12-01 tr8 (grass-long): as the campaign's (../CMakeLists.txt), the grass sized
    # per level; the ngl_vk library itself gets the define there
    target_compile_definitions(cod3mp PRIVATE NGL_VK_GRASS_SIZED=1)
    if(COD3_RENDERDOC_INCLUDE_DIR)  # the SDK's renderdoc_app.h, found by the top folder (ngl_side.cpp needs it)
        target_include_directories(cod3mp PRIVATE "${COD3_RENDERDOC_INCLUDE_DIR}")
    endif()
endif()

# [rexglue-native-io] 2026-11-16: the campaign's application manifest (UTF-8 code page, long paths; src/win/).
# [rexglue-native-platform-fix] 2026-11-23: through xplat_windows_app, as for cod3 (the top folder includes xplat).
xplat_windows_app(cod3mp WMAIN MANIFEST ${COD3_SRC}/win/app.manifest RC ${COD3_SRC}/win/app.rc)

if(WIN32)
    # winmm: timeBeginPeriod; shell32: CommandLineToArgvW (game/relaunch.cpp).
    target_link_libraries(cod3mp PRIVATE winmm shell32)
endif()

# Linux: librexruntime.so next to the executable, as for cod3.
if(UNIX AND NOT APPLE)
    add_custom_command(TARGET cod3mp POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:rex::runtime> $<TARGET_FILE_DIR:cod3mp>
        VERBATIM)
    if(TARGET rex::amd_fidelityfx_vk)
        add_custom_command(TARGET cod3mp POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                $<TARGET_FILE:rex::amd_fidelityfx_vk> $<TARGET_FILE_DIR:cod3mp>
            VERBATIM)
    endif()
endif()

# [native1201] 2026-12-01 grass_native.cpp: strict floating point (see the campaign's CMakeLists.txt).
set_source_files_properties(${COD3_SRC}/game/grass_native.cpp PROPERTIES COMPILE_OPTIONS
    "-ffp-contract=off;$<$<CXX_COMPILER_ID:Clang,AppleClang>:-ffp-model=strict>;$<$<CXX_COMPILER_ID:GNU>:-frounding-math>")

# [native1201 F-addmesh, land] the strict float model, as model_light.cpp
set_source_files_properties(${COD3_SRC}/game/addmesh_native.cpp PROPERTIES COMPILE_OPTIONS
    "-ffp-contract=off;$<$<CXX_COMPILER_ID:Clang,AppleClang>:-ffp-model=strict>;$<$<CXX_COMPILER_ID:GNU>:-frounding-math>")

# [native1201] 2026-12-01 blend_native.cpp rounds exactly as the generated code does (thread2 1201b BL3).
set_source_files_properties(${COD3_SRC}/game/blend_native.cpp PROPERTIES COMPILE_OPTIONS
    "-ffp-contract=off;$<$<CXX_COMPILER_ID:Clang,AppleClang>:-ffp-model=strict>;$<$<CXX_COMPILER_ID:GNU>:-frounding-math>")
