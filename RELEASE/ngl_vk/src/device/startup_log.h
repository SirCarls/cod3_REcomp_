// The timed log of the renderer's start: the steps of ngl_vk_init and ngl_vk_init_on_device, on stderr.
//
// [rexglue-native thread2] 2026-12-01 vkstart (from waw-decomp/bro1's draft, its step names and NGL_VK_START_LOG):
// BRO's Windows build under Wine hung at the start once in 22 runs, its log ending at "Vulkan loader", and nothing
// in ngl_vk_init said which call it was in. Each line names the step about to run (so the last line of a hung start
// is the call it hangs in), with the time since the start began on a monotonic clock and the wall time (local, to
// line up with the game's own log). One line each, flushed at once: a hung start never returns to flush.
//
// Lines are printed only between begin() and end(): the same functions called later (Swapchain::make when the window
// changes) print nothing. NGL_VK_START_LOG=0 turns the log off: then the only thing done is one getenv per start;
// no clock is read, nothing is allocated, and no Vulkan call is made differently.
#pragma once

#include <stdint.h>

#include "monotonic_clock.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

class StartupLog {
public:
    // The first call of a start. which: "ngl_vk_init" or "ngl_vk_init_on_device".
    void begin(const char *which, uint32_t width, uint32_t height);

    // Names the step about to run: "[ngl_vk] start: <step> at <ms> ms (<hh:mm:ss.mmm>)", flushed. The wall time is
    // local, as the games' own logs stamp theirs (ngl_vk's stderr goes to stdout.txt, which has no stamps).
    // Nothing when the log is off or no start runs.
    void step(const char *what);

    // The last call of a start. result: what the start gives back (0 when it worked).
    void end(int result);

private:
    bool on_ = false;        // between begin() and end(), and not turned off
    uint64_t began_ns_ = 0;  // monotonic_clock_ns() at begin()
};

}  // namespace
