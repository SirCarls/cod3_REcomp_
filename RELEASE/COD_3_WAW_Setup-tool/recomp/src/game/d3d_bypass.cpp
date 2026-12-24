// cod3 - [native1201] 2026-12-01 the game's Direct3D in its own bypass mode while the native renderer draws.
//
// [native1201] 2026-12-01 Why: with cod3_native_vulkan the picture is ngl_vk's, yet the game's Direct3D still wrote
// every frame's commands into the GPU ring, and the SDK's command processor ("GPU Commands", 20% of a core in
// w1p144) read them only to write back the fences Direct3D then waited for (32 ms a second, mostly reason 3: the
// last swap's fence). Direct3D has its own mode for running without a GPU: dev+0x2A39 bit 1, which it sets when
// VdIsHSIOTrainingSucceeded fails (D3D_InitializeDevice 0x822FE358) or after a GPU hang (0x822FDB70). In it:
//  - D3D_SubmitIndirectBuffers 0x822F1E68 writes nothing to the ring and never stores CP_RB_WPTR;
//  - D3D_WriteSegmentEpilogue 0x822F21E0 writes the fence (wb[0]) and the progress (wb[1]) on the CPU;
//  - D3D_SubmitTilingRecord 0x82302E88 never wakes the tiling workers;
//  - D3D_WaitSpinCheckHang 0x822EC168 skips the hang watchdog; GetData 0x822ED590 answers from its sentinel.
// So every Direct3D wait (fences, swaps, locks, release, command memory, ring space) passes at its first check and
// the ring stays empty. (cod3mp's Direct3D has the same tests: mp decomp 822C0000.c 777, 945, 1346, 2776, 7815.)
//
// [native1201] 2026-12-01 Where: right after ring init (0x822F2CF0; cod3mp 0x822C1A10), which has just written
// wb[0] = next fence - 2 and wb[1] = the current progress, so no wait is needed first (Direct3D's own null-hardware
// path would block on a fence once at the first kick). Ring init runs twice: in D3D_InitializeDevice and from
// Sys_Main (0x8240030C); both are covered. Only with the native renderer on (g_native) and no PIX object.
//
// cod3_native_d3d_bypass: on by default in native mode; off is the old path (the host backend's command processor
// answers the fences), kept only for the A/B proof (native1201 C-gpuwaits/PLAN.md) and then removed.

#include <cstdint>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>

#include "game/guest.h"
#include "game/ngl_side.h"
#include "game/program.h"
#include "game/render_job.h"
#include "x360_native/gpu/d3d_no_hardware.h"  // [x360-native-gpu-mem] 2026-12-16 shared X360 no-hardware bypass

REXCVAR_DEFINE_BOOL(cod3_native_d3d_bypass, true, "cod3/Display",  // [native1201] 2026-12-01
                    "With cod3_native_vulkan, the game's Direct3D runs in its own no-GPU mode: no GPU commands are "
                    "sent and nothing waits for them (off: the GPU command thread answers them, for a check)")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

namespace {

using cod3::guest::ReadU32;

constexpr uint32_t kDevicePointer = COD3_ADDR(0x8290F24C, 0x82A8C0FC);  // IDirect3DDevice9* [native1201] 2026-12-01
iw::x360::gpu::D3dNoHardware g_d3d_no_hw(iw::x360::gpu::kRingCod3);     // [x360-native-gpu-mem] 2026-12-16

}  // namespace

// D3D ring (re)initialization (SetRingBufferParameters?, 0x822F2CF0 / cod3mp 0x822C1A10): the game's own, then the
// bypass bit, as D3D_OnGpuHang sets it (0x822FDB70: flags |= 3, wb[0] = next - 2, deferred list 0), minus the
// "hang happened" bit 0 and the PIX crash dump request.
REX_EXTERN(__imp__sub_822F2CF0);
REX_HOOK_RAW(sub_822F2CF0) {  // [native1201] 2026-12-01
  __imp__sub_822F2CF0(ctx, base);
  // [land] native-only's NativeStarted() (the same g_native the draft's NativeActive() read)
  if (!cod3::ngl_side::NativeStarted() || !REXCVAR_GET(cod3_native_d3d_bypass)) return;
  const uint32_t device = ReadU32(base, kDevicePointer);
  if (device == 0) return;
  const auto snap = g_d3d_no_hw.Snapshot(base, device);
  if (!snap.readable || snap.writeback_ptr == 0 || snap.pix_capture != 0) {
    REXLOG_WARN("cod3: d3d bypass: not set (write-back block {:08X}, PIX object {:08X})",
                snap.writeback_ptr, snap.pix_capture);
    return;
  }
  const bool already = snap.bypass_active;
  if (g_d3d_no_hw.OnRingInit(base, device) && !already) {
    REXLOG_INFO("cod3: d3d bypass: Direct3D sends no GPU commands and waits for none (device {:08X}; "
                "cod3_native_d3d_bypass)", device);
  }
}

// [native1201] 2026-12-01 H2: Direct3D's BlockUntilIdle on the native timeline. With the bypass, the game's
// "unbind and idle" (live_video::kUnbindAndIdle 0x82130CC8; cod3mp 0x82143CF8: unbind streams and textures, then
// D3DDevice_BlockUntilIdle) returns at once, and its callers free textures, meshes and render targets right after:
// memory the native worker may still be reading. The callers that free, by their call site (the return address):
//   campaign  cod3mp    caller                                   reached from (all on the game's main thread)
//   821345F0  8214C4B0  AssetUnload_TEX_2 0x82134550            asset chunk unload walkers 0x82128E98 / 0x82128F20
//   8214CA10  821648B8  AssetUnload_MESH_2 0x8214C970           (type list 0x8290E810): SV_SpawnServer, CL_Shutdown,
//   82457B6C  82471C54  AssetUnload_MESH 0x82457AE8             Com_Frame streaming (Broc_Teleport, ClientSpawn),
//   82457C0C  82471CF4  AssetUnload_TEX 0x82457B90              the bonus-content menus
//   8213F8E0  821576C0  kReleaseTexture 0x8213F8A0              SV_SpawnServer, SV_Map_f, RE_Shutdown, front-end menus
//   8214DB0C  821659FC  render-target free 0x8214DAD0           0x824183A8 <- 0x82536690 <- SV_Frame <- Com_Frame
// Not fenced (nothing native to protect): the device setup 0x821540E8 / 0x821542F8 (call sites 82154114, 82154340,
// 8215441C; cod3mp 8216C00C, 8216C238, 8216C314; from R_Init 0x82130668 and Sys_Main, before any native frame) and
// cod3mp's screenshot paths (8241201C in 0x82412008, 824183A8 in Sys_Main; "sshot%d"). The project's own calls
// (game_api.cpp, render_resolution.cpp's video switch) come from 0 or unknown return addresses and aren't fenced.
// S1 already fences SV_SpawnServer, SV_Reboot_f, SV_LoadMpExe_f, SV_Map_f and the cod3mp match leave at their entry,
// before these unloads run. What only this covers: streaming unloads inside a level, the front-end menus' unloads,
// RE_Shutdown and the render-target frees from SV_Frame. A batch of unloads (dozens of assets) fences once a guest
// frame (the frame counter 0x8290F28C / cod3mp 0x82A8C1A0, counted at each swap), so a burst right after an S1 fence,
// or a long unload, waits and logs once. Main thread only (the thread that posts native frames, as S1 requires).
// [native1201] 2026-12-07 FPS-CHECK F3: keyed on the list sends (ngl_side::ListSends), not on the guest frame
// counter. That counter is advanced by the render job on a worker (0x82130570 inside 0x82130980), so a list sent
// before the job counted it, or a send with no swap (a loading screen), let a later unload skip its fence while the
// native worker had a new frame. Between two sends the worker gets no new frame, so one fence per send interval
// covers every unload in it, however many game updates or draws a frame has.
// OnLevelExit honors cod3_debug_level_exit_fence_off itself.
namespace {
bool FencedCallSite(uint32_t call_site) {
  switch (call_site) {
#if defined(COD3_MP)
    case 0x8214C4B0: case 0x821648B8: case 0x82471C54: case 0x82471CF4: case 0x821576C0: case 0x821659FC:
#else
    case 0x821345F0: case 0x8214CA10: case 0x82457B6C: case 0x82457C0C: case 0x8213F8E0: case 0x8214DB0C:
#endif
      return true;
    default:
      return false;
  }
}
uint64_t g_fenced_send = ~uint64_t(0);  // main thread only: ngl_side::ListSends() at the last fence
}  // namespace

REX_EXTERN(__imp__sub_82130CC8);
REX_HOOK_RAW(sub_82130CC8) {  // [native1201] 2026-12-01 H2
  if (cod3::ngl_side::NativeStarted() && FencedCallSite(uint32_t(ctx.lr))) {  // [land] NativeStarted
    const uint64_t sends = cod3::ngl_side::ListSends();
    if (sends != g_fenced_send) {
      g_fenced_send = sends;
      // [split-speed] 2026-12-22: the list's render job may still run (render_job.h). The frame waits for its effects,
      // so the job comes first: without this the frame would be drawn with only some of them.
      cod3::RenderJob::Shared().WaitUntilDone(ctx, base);
      // [native1201] 2026-12-01 H2b: the targeted free (cod3_native_targeted_free; off: OnLevelExit's whole drop)
      cod3::ngl_side::OnUnloadFence("unbind and idle");
    }
  }
  __imp__sub_82130CC8(ctx, base);
}

// [native1201] 2026-12-01 H2b: what the game frees, noted for the targeted free (ngl_side.cpp FreedApply).
// D3D_DestroyResource (0x822F0DA0; cod3mp 0x822BFAC0), from D3DResource_Release at the last reference: the header is
// read before the game's own code frees it and its data. Any thread.
REX_EXTERN(__imp__sub_822F0DA0);
REX_HOOK_RAW(sub_822F0DA0) {  // [native1201] 2026-12-01 H2b
  cod3::ngl_side::NoteFreedResource(base, ctx.r3.u32);
  __imp__sub_822F0DA0(ctx, base);
}

// kReleaseTexture (0x8213F8A0; cod3mp 0x82157680): an NGL texture, before its Direct3D textures and itself are freed
// (it calls itself for an animated texture's frames, so each is noted).
REX_EXTERN(__imp__sub_8213F8A0);
REX_HOOK_RAW(sub_8213F8A0) {  // [native1201] 2026-12-01 H2b
  cod3::ngl_side::NoteFreedTexture(base, ctx.r3.u32);
  __imp__sub_8213F8A0(ctx, base);
}

// The pack unload (0x82128F20; cod3mp 0x82140C80, the same 396 bytes, user of the asset-type list 0x82A8B724 as the
// campaign's of 0x8290E814): its data areas noted before its items' unloads and the areas' free.
REX_EXTERN(__imp__sub_82128F20);
REX_HOOK_RAW(sub_82128F20) {  // [native1201] 2026-12-01 H2b
  cod3::ngl_side::NoteFreedChunk(base, ctx.r3.u32);
  __imp__sub_82128F20(ctx, base);
}

// RE_Shutdown (0x82419700; cod3mp 0x824316B0): the renderer shuts down; every native object made from its memory
// goes, S1's whole drop (thread2: the full drop stays for real level exits and the renderer's shutdown).
REX_EXTERN(__imp__RE_Shutdown);
REX_HOOK_RAW(RE_Shutdown) {  // [native1201] 2026-12-01 H2b
  if (cod3::ngl_side::NativeStarted()) cod3::ngl_side::OnLevelExit("renderer shutdown");
  __imp__RE_Shutdown(ctx, base);
}
