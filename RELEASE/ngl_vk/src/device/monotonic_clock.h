// A clock that only runs forward, in nanoseconds, for measuring how long something took.
// (The wall clock can be set, and so can step.) Windows: the performance counter; elsewhere CLOCK_MONOTONIC.
#pragma once

#include <stdint.h>

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

uint64_t monotonic_clock_ns();

}  // namespace
