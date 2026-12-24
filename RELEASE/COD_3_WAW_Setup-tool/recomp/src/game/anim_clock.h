// cod3 - [claude-9b] animation clocks that ran with the frame rate (anim_clock.cpp), both programs.
#pragma once

#include <cstdint>

namespace cod3::anim_clock {

// After BeginNextFrame (0x82130808, cod3mp 0x82143838) copied the vblank count into its snapshot: the fallback
// animation clock in real time (cod3_fix_ui_clock), and the debug log (cod3_debug_anim_clock).
void AfterBeginNextFrame(uint8_t* base);

// [thread2 clockalign] 2026-12-07 debug (cod3_debug_sway_trace): the last frame's world scene time as RE_BeginFrame
// left it and the draw moment it was locked to (moment_ms -1: none), with a count of those frames. Any thread.
struct SceneMoment {
  uint64_t frame = 0;
  double moment_ms = -1.0;
  double scene_s = 0.0;
};
SceneMoment LastSceneMoment();

}  // namespace cod3::anim_clock
