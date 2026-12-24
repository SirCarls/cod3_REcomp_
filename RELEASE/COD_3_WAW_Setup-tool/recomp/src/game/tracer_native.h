// cod3 - [rexglue-native thread2 clocksweep b3] 2026-12-08 every bullet tracer drawn natively at its view's render
// instant R (cod3_draw_tracers_at_frame; campaign only). Design, addresses and proof:
// helpers/clocksweep/b3/B3.md. tracer_native.cpp keeps a copy of each tracer the game spawns (read only), works out
// the game's own streak for each drawn frame at that frame's R, and hands its corners to ngl_side.cpp, which draws
// them; the game's own tracer draw (whose nodes no native path draws) is skipped for the tracers copied.

#pragma once

#include <cstdint>

namespace cod3::tracer_native {

// The game's streak 0x82435810 section 0: eight corners, a strip (0..7) of six triangles.
constexpr uint32_t kCornersPerTracer = 8;
// Tracers drawn in one frame at most. The game's local entity pool holds 20 (0x82430F08), so 64 leaves room for the
// native copies kept a little longer than the game's (their end in the R domain, B3.md 5).
constexpr uint32_t kMaxTracers = 64;

// One list's tracers, as the game thread worked them out for it (the list being made when CG_AddLocalEntities ran).
struct ListTracers {
  uint64_t list = 0;      // ngl_side::ListSends() then: the frame that draws this list sees ListSends() == list + 1
  uint32_t count = 0;     // tracers in corners
  uint32_t texture = 0;   // the game's tracer texture, an NGL texture object (0x82A96E58's value), for TextureFor
  bool animated = false;  // that texture has frames (TextureFor takes the first; B3.md 6, not exact)
  float corners[kMaxTracers][kCornersPerTracer][3] = {};  // world places, 0x82435810's v0..v7 order
};

// The tracers kept for `list` copied into out (a fixed record: no allocation). False when none were kept for it (no
// tracer that frame, the switch off, or the list already dropped from the four kept). Any thread (the native worker).
bool TakeForList(uint64_t list, ListTracers* out);

// The count of tracers ngl_side.cpp drew in its last frame (shown in the tr3 log line). Any thread.
void NoteDrawnNatively(uint32_t count);

}  // namespace cod3::tracer_native
