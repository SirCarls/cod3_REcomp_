// codclassic - native renderer, step 1: a census of the game's back end. [codclassic] 2026-12-08
//
// Off by default (codclassic_debug_census). The native renderer plan (dev/agents/codclassic/NATIVE.md, after
// W/results/waw-decomp-native-gaps/BO1-CLASSIC-DRAFT.md section 2) starts like Call of Duty 2's: hook the batch point
// and the frame end, count what goes through, and check the counts before keeping any draw. Campaign program only.
//
//   RB_EndSurface  0x821C5F58  flushes the tess batch (names from dev/x360-family/codclassic_360/sp/names.tsv).
//   RB_SwapBuffers 0x8218C238  the frame end.
//   tess           0x83579A60  the batch, set up and cleared by R_Init 0x82184A88 (memset 0x210070 bytes; its
//                              "tess.xyz not 16 byte aligned" test reads tess + 0x18000, so xyz is there and the
//                              indexes before it). RB_EndSurface returns early when tess + 0x1D0044 is 0, so that word is
//                              the index count. tess + 0x1D0020 is NOT the vertex count: it read 3 in every batch of the
//                              census run (2026-12-08 12:21), and RB_EndSurface multiplies it by 32764 to pick a slot
//                              in xyz for its end-of-buffer check. It is the xyz component count (3); the
//                              vertex count is tess + 0x1D0048 (the Generic stage iterator 0x821C4AA0 locks 0..n).
// Read in the generated code 2026-12-08; offsets beyond these are still unknown.

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>

#include "guest_addr.h"  // (same folder)

REXCVAR_DEFINE_BOOL(codclassic_debug_census, false, "codclassic/Debug",
                    "Native renderer step 1: count the back end's batches and indexes, logged every 5 seconds");

#if !defined(CODCLASSIC_MP)

REX_EXTERN(__imp__sub_821C5F58);  // RB_EndSurface()
REX_EXTERN(__imp__sub_8218C238);  // RB_SwapBuffers(data r3) -> r3
REX_EXTERN(__imp__sub_82189C68);  // qglDrawElements(mode, count, type, indexes): the GL-shaped layer's draw (NATIVE.md)

namespace {

constexpr uint32_t kTess = 0x83579A60;
constexpr uint32_t kTessNumIndexes = kTess + 0x1D0044;
constexpr uint32_t kTessNumVertexes = kTess + 0x1D0048;

std::atomic<uint64_t> g_batches{0}, g_empty{0}, g_indexes{0}, g_vertexes{0}, g_draws{0}, g_draw_indexes{0}, g_frames{0};
std::chrono::steady_clock::time_point g_last_log;

uint32_t LoadBE32(uint8_t* base, uint32_t address) {
  uint32_t v;
  std::memcpy(&v, codclassic::guest::At(base, address), 4);
  return __builtin_bswap32(v);
}

}  // namespace

REX_HOOK_RAW(sub_821C5F58) {
  if (REXCVAR_GET(codclassic_debug_census)) {
    const uint32_t indexes = LoadBE32(base, kTessNumIndexes);
    if (indexes == 0) {
      g_empty.fetch_add(1, std::memory_order_relaxed);
    } else {
      g_batches.fetch_add(1, std::memory_order_relaxed);
      g_indexes.fetch_add(indexes, std::memory_order_relaxed);
      g_vertexes.fetch_add(LoadBE32(base, kTessNumVertexes), std::memory_order_relaxed);
    }
  }
  __imp__sub_821C5F58(ctx, base);
}

REX_HOOK_RAW(sub_82189C68) {
  if (REXCVAR_GET(codclassic_debug_census)) {
    g_draws.fetch_add(1, std::memory_order_relaxed);
    g_draw_indexes.fetch_add(ctx.r4.u32, std::memory_order_relaxed);
  }
  __imp__sub_82189C68(ctx, base);
}

REX_HOOK_RAW(sub_8218C238) {
  if (REXCVAR_GET(codclassic_debug_census)) {
    const uint64_t frames = g_frames.fetch_add(1, std::memory_order_relaxed) + 1;
    const auto now = std::chrono::steady_clock::now();
    if (g_last_log == std::chrono::steady_clock::time_point{}) g_last_log = now;
    if (now - g_last_log >= std::chrono::seconds(5)) {
      const double f = static_cast<double>(frames);
      REXLOG_INFO("codclassic: census: {} frames; a frame: {:.1f} batches ({:.1f} empty), {:.0f} indexes, "
                  "{:.0f} vertexes; {:.1f} draw calls, {:.0f} indexes drawn",
                  frames, g_batches.exchange(0) / f, g_empty.exchange(0) / f,
                  g_indexes.exchange(0) / f, g_vertexes.exchange(0) / f, g_draws.exchange(0) / f,
                  g_draw_indexes.exchange(0) / f);
      g_frames.store(0);
      g_last_log = now;
    }
  }
  __imp__sub_8218C238(ctx, base);
}

#endif
