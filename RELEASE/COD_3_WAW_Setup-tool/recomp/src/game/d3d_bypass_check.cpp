// cod3 - [native1201] 2026-12-01 proof check for d3d_bypass.cpp (C-gpuwaits PROOF; removed at landing).
//
// [native1201] 2026-12-01 Every cod3_debug_d3d_bypass_check seconds (0 = off), at the end of the game's frame
// (0x82130570, which swaps; cod3mp 0x821435A0, the only caller of its Swap 0x822C3948), one log line with the
// device's flag byte (dev+0x2A39: bit 1 bypass, bit 6 command-memory overflow, in which Direct3D drops commands
// silently), the next fence (dev+0x2A1C), the fence write-back wb[0] and the ring write index (dev+0x2A44, which must
// stay put in bypass). An overflow is logged as a warning the first time it is seen, so the proof's result line can
// count it.

#include <cstdint>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>

#include <chrono>

#if defined(COD3_NGL_VK) && __has_include("ngl_vk.h")
#include "ngl_vk.h"  // [native1201] 2026-12-01 ngl_vk_mesh_pool (H2c), when this ngl_vk has it
#endif

#include "game/guest.h"
#include "game/program.h"

REXCVAR_DEFINE_INT32(cod3_debug_d3d_bypass_check, 0, "cod3/Debug",  // [native1201] 2026-12-01
                     "Every N seconds, log Direct3D's bypass state (bypass, command overflow, fences, ring index); "
                     "0 = off. A check for cod3_native_d3d_bypass")
    .range(0, 3600)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

// [native1201] 2026-12-01 H2c proof (C-gpuwaits PROOF.md section 6): every N seconds the native meshes' room as
// ngl_vk's pool has it. Read on the game's main thread while the worker may make or give back meshes: plain
// counters, a debug line whose numbers may be a frame apart, nothing acts on them.
REXCVAR_DEFINE_INT32(cod3_debug_mesh_pool_log, 0, "cod3/Debug",  // [native1201] 2026-12-01
                     "Every N seconds, log the native meshes' room (ngl_vk_mesh_pool: top, free, waiting, reused, "
                     "lost); "
                     "0 = off. A check for ngl_vk_mesh_free")
    .range(0, 3600)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

namespace {
constexpr uint32_t kDevicePointer = COD3_ADDR(0x8290F24C, 0x82A8C0FC);  // [native1201] 2026-12-01
std::chrono::steady_clock::time_point g_last{};
bool g_overflow_seen = false;
}  // namespace

REX_EXTERN(__imp__sub_82130570);
REX_HOOK_RAW(sub_82130570) {  // [native1201] 2026-12-01 the frame's end (swap), main thread
  __imp__sub_82130570(ctx, base);
#if !defined(NGL_VK_MESH_FREE)
  if (REXCVAR_GET(cod3_debug_mesh_pool_log) > 0) {  // review N7: said once, not silently nothing
    static bool said = false;
    if (!said) {
      said = true;
      REXLOG_INFO("cod3: mesh pool: this build's ngl_vk has no ngl_vk_mesh_free (H2c); nothing to log");
    }
  }
#else
  if (const int32_t pool_every = REXCVAR_GET(cod3_debug_mesh_pool_log); pool_every > 0) {
    static std::chrono::steady_clock::time_point last_pool{};
    const auto now = std::chrono::steady_clock::now();
    if (now - last_pool >= std::chrono::seconds(pool_every)) {
      last_pool = now;
      ngl_vk_mesh_counts c{};
      ngl_vk_mesh_pool(&c);
      REXLOG_INFO("cod3: mesh pool: corner_top {} of {}, free_corners {}, index_top {} of {}, highest {}, waiting {}, "
                  "free numbers {}; made {}, freed {}, reused blocks {}, refused {}, lost blocks {}",
                  c.corner_top, c.corner_room, c.free_corners, c.index_top, c.index_room, c.highest, c.waiting,
                  c.free_numbers, c.made, c.freed, c.reused_blocks, c.refused, c.lost_blocks);
    }
  }
#endif
  const int32_t every = REXCVAR_GET(cod3_debug_d3d_bypass_check);
  if (every <= 0) return;
  const uint32_t device = cod3::guest::ReadU32(base, kDevicePointer);
  if (device == 0) return;
  const uint8_t flags = cod3::guest::ReadU8(base, device + 0x2A39);
  if ((flags & 0x40) != 0 && !g_overflow_seen) {
    g_overflow_seen = true;
    REXLOG_WARN("cod3: d3d bypass check: command memory overflow (dev+0x2A39 = {:02X}): Direct3D drops commands",
                flags);
  }
  const auto now = std::chrono::steady_clock::now();
  if (now - g_last < std::chrono::seconds(every)) return;
  g_last = now;
  const uint32_t write_back = cod3::guest::ReadU32(base, device + 0x2A10);
  REXLOG_INFO("cod3: d3d bypass check: flags {:02X} (bypass {}, overflow {}), next fence {}, wb[0] {}, ring index {}",
              flags, (flags & 0x02) ? 1 : 0, (flags & 0x40) ? 1 : 0, cod3::guest::ReadU32(base, device + 0x2A1C),
              write_back ? cod3::guest::ReadU32(base, write_back) : 0, cod3::guest::ReadU32(base, device + 0x2A44));
}
