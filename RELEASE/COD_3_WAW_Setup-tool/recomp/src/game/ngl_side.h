// cod3 - [acct2-bro] 2026-11-05 the frame's 2D drawn natively by ngl_vk, beside the GPU emulation (a check; see
// ngl_side.cpp and dev/agents/acct2-bro/COD3-NGL-PLAN.md, step 3).

#pragma once

#include <cstdint>
#include <string>  // [acct2-bro] 2026-11-28 pools1128: OnLevelLoaded(map)

#include <rex/runtime.h>

namespace cod3::ngl_side {

// side124: the GPU emulation off. In OnPreSetup, once the GPU plugin's name is settled and before anything loads the
// plugin: checks that this PC's Vulkan can draw the game, then loads the plugin with its host backend (the game's GPU
// commands run, nothing is drawn by them) into config.graphics, so the native renderer (ngl_vk) draws every frame
// and the window shows it. [rexglue-native thread2] 2026-12-01 native-only: there is no other renderer, so when
// native Vulkan can't start it says what is missing (a message box; on Linux also stderr and the log) and ends the
// program (exit code 4): it never returns false for that. False only with cod3_no_gpu (no GPU at all, a debugging
// start: nothing draws).
bool StartNativeVulkan(rex::RuntimeConfig& config);

// Whether StartNativeVulkan started the native renderer (false before it, and with cod3_no_gpu). Any thread.
bool NativeStarted();

// [native1201] 2026-12-07 FPS-CHECK F3: how many lists the game has sent (OnListSend calls; each may post a native
// frame to the worker). d3d_bypass.cpp's unload fence fences again only after a send: between two sends the worker
// gets no new frame, so one fence covers every unload in between, at any frame rate. Main thread.
uint64_t ListSends();

// [native1201] 2026-12-01 H2b targeted free (ngl_side.cpp, namespace freed): the game frees a Direct3D resource (any
// thread, before its memory goes) or an NGL texture (kReleaseTexture); and the main thread's unload fence (the game's
// "unbind and idle" before such a free): the worker's frame finishes; only what was made from the freed memory is
// forgotten (cod3_native_targeted_free; off: OnLevelExit's whole drop).
void NoteFreedResource(uint8_t* base, uint32_t resource);
void NoteFreedTexture(uint8_t* base, uint32_t texture);
void NoteFreedChunk(uint8_t* base, uint32_t chunk);
void OnUnloadFence(const char* why);

// At the start of nglListSend (0x8213DAA0), on the main thread, before the frame's lists go to the render job.
// Does nothing unless cod3_debug_ngl_side is on.
void OnListSend(uint8_t* base);
// [rexglue-native thread2 clocksweep] 2026-12-08 batch 2 (cod3_native_effects_same_list): OnListSend left this list's
// frame to be posted after the game's send and its render job; OnListSent posts it. EffectListCounts: the last drawn
// frame's effect flushes of its own list / an older one / moved to another camera (dm4).
bool DrawAfterRenderJob();
void OnListSent(uint8_t* base);
void EffectListCounts(uint64_t* same, uint64_t* older, uint64_t* remapped);

// side224: asked by nglListSend's hook before OnListSend: whether to wait for the game's render job first
// (cod3_native_effects_whole_list in native mode), so the last list's effect flushes are all in before the next counts.
bool WaitForRenderJobFirst();

// At Direct3D's draws (0x822F3A28 indexed, 0x822F3620 plain), on the render job's threads, before the draw; call_site
// is the draw's return address. Reads Direct3D's device only for a frame after some dumps (see ngl_side.cpp,
// kDevicePointer); otherwise does nothing.
void OnDraw(uint8_t* base, uint32_t call_site);

// side191: right after OnDraw, whether that draw is left out of the game's own picture (a check: one of the sky's
// layers named by cod3_debug_skip_game_sky_layers); false otherwise.
bool SkipGameDraw();

// The render job of the last list sent has ended (game/render_job.h), on whichever thread ran it: the native frame of
// that list has its effects now. Does nothing for a frame that doesn't wait for this.
void OnRenderJobEnd();

// Whether nothing reads what the game's own draws of its surfaces leave behind: the native renderer makes the picture
// and no check compares it with the game's (game/surface_passes.h).
bool GameSurfacesUnseen();

// At the generic surface draw's pass setup (0x82142F20: shader state, object, surface), on the render job's threads,
// before that pass's draws. side91: notes the object, so a draw of the first-person gun can be probed. Does nothing
// unless cod3_debug_ngl_side is on.
// [rexglue-native] 2026-11-10 rn43a: and the shader state (0 when not given), whose value block the pass fills for its
// object: the lit draws that follow keep the values the native side reads (cod3_debug_ngl_side_drawn_values).
void OnPass(uint8_t* base, uint32_t object, uint32_t state = 0);

// [rexglue-native thread2] 2026-12-01 fix A phase A2 (thread2 flicker1130/fixa-a2/A2.md): the parity hook
// (cod3_debug_pass_values_parity, ngl_census.cpp) hands the kept sun record the game has just before a fill call it
// checks; the native take's walk of the game's draw order gave that (object, state) a value, and they are counted
// as equal or not (the "pass values take" line). On the render job's thread.
void CheckPassSunBefore(uint32_t object, uint32_t state, uint32_t game_sun_before);
// The game cleared its kept sun record (shadow setup 0x82419098, shutdown 0x824171A0; cod3mp 0x82430E70,
// 0x8242F208), on its own thread: the next take's walk starts from the record itself.
void OnSunRecordReset();
// [rexglue-native thread2] 2026-12-01 P16 root (post_effects.cpp, the render job's thread): a view's scene ended in
// the list being drawn (the game's view: the scene's r3 + 40, the campaign 0); the depth of field pass was drawn in it
// with these distances. Kept by the list (ngl_side.cpp p16) for the native frame that draws it.
void NoteSceneEnd(uint8_t* base, int view);
void KeepDepthOfFieldPass(float near_distance, float far_distance);

// side230 [acct2-bro] 2026-11-08: a level finished loading (diag::LevelLoadEnd calls it, on the game's main thread).
// With cod3_native_forget_level, the next native frame forgets every native texture and mesh of the level before.
void OnLevelLoaded();
// [acct2-bro] 2026-11-28 pools1128: the same with the level's name (the map diag::LevelLoadBegin was given), which
// keys and names that forget in the log.
void OnLevelLoaded(const std::string& map);

// The game has loaded a texture and will keep it (texture_announcements.cpp; the game's own thread): its HD picture, if
// there is one, is made ready before anything shows it. And: the game is about to give the texture's memory back.
void OnTextureArrived(uint8_t* base, uint32_t texture);
void OnTextureLeaves(uint32_t texture);

// [rexglue-native thread2] 2026-12-01 stuck0fix (AUDIT32 S1): the game is about to leave its level (`why` names the
// exit, for the log). On the game's main thread, before the game frees the level: waits for the native worker's frame,
// drops a held list, and forgets every native texture, mesh and cache keyed by a guest address. Called by the level
// exits' hooks: SV_SpawnServer and SV_Reboot_f (game/cheat_watch.cpp), SV_LoadMpExe_f (game/multiplayer.cpp), and in
// cod3mp SV_Map_f and the match leave 0x825349E8 (game/mp/map_change_mp.cpp).
void OnLevelExit(const char* why);
// [rexglue-native thread2] 2026-12-01 addmesh-wire: waits until the native worker has no frame (at once when there is
// no worker or it is idle). On the game's main thread, the only thread that posts frames, so the worker stays idle
// until this thread sends its next list. For level-load work that needs the worker out of guest memory even when
// OnLevelExit's fence is switched off (cod3_debug_level_exit_fence_off): F-addmesh's self-test (game/cheat_watch.cpp).
void WaitForWorkerIdle();

// [microstutter] 2026-12-21 Before the window's presenter goes: no more pictures are shown, the waiting ones are let go.
void StopPictureQueue();

// [native1201] 2026-12-01 (E-movies): the PC's film player (game/native_movies.cpp, SDK 0336). TakesFilmPictures:
// whether the native picture is the window's, so a film's pictures go to the native side (drawn under the game's own
// quads) instead of the ImGui film layer. KeepFilmPicture: one RGBA picture, rows top to bottom; game thread.
bool TakesFilmPictures();
void KeepFilmPicture(const uint8_t* rgba, uint32_t width, uint32_t height);

// [rexglue-native thread2] 2026-11-24: the light coronas' depth probes (game/coronas.cpp, cod3_corona_depth_probe;
// ngl_side.cpp depthprobe::). In native mode the corona pass asks, on the game's main thread, whether the corona
// `key` (its view << 32 | its record) at world place `pos`, seen from `eye`, is hidden by the native scene's depth:
// AskCoronaDepth files the ask for the native frame that draws this list (false: no native renderer with depth
// probes in this run, nothing filed). The answer comes 1 or 2 frames later: CoronaDepthAnswer gives the latest one
// for `key` in *visible when it is no older than max_age_s seconds (false: none; the caller's ray answers).
bool AskCoronaDepth(uint64_t key, const float pos[3], const float eye[3]);
bool CoronaDepthAnswer(uint64_t key, double max_age_s, bool* visible);

// [rexglue-native thread2] 2026-11-24 (debug, cod3_debug_corona_trace): what decided the latest answer for `key`:
// the probed depth (0 near .. 1 far) and the depth the corona had to beat (its place moved 8 units toward the eye),
// where it was probed (Direct3D's normalized device coordinates), and the world point that depth came from (the
// probed (ndc x, ndc y, depth) through the inverse of the same view-projection; occluder_ok false when singular).
// False when there is no answer for `key`.
struct CoronaDepthDetail {
  float depth = 0.0f, near_depth = 0.0f;
  float ndc[2] = {};
  float occluder[3] = {};
  bool occluder_ok = false;
};
bool CoronaDepthDetails(uint64_t key, CoronaDepthDetail* out);

}  // namespace cod3::ngl_side
