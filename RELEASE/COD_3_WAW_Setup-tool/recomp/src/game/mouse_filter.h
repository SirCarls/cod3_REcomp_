// cod3 - mouse motion straight from SDL to MouseLook while the game holds the mouse, outside SDL's event queue
// (game/mouse_filter_core.h says why and how). Both programs.
// [rexglue-native thread2 mousehz M3] 2026-12-01, after [waw-decomp/bro1]'s bro_pad.c filter (tree46).
#pragma once

#include "game/mouse_filter_core.h"

namespace cod3::mousefilter {

// UI thread, once the window exists: sets the SDL event filter (a filter set before is kept and asked first).
void Install();
// UI thread, from UpdateMouseCapture: the game holds the mouse in relative mode now (false: it doesn't, or only by
// re-centering the pointer, which the window's listener measures itself).
void SetCapturing(bool relative_capture);
// Any thread: motion is being handed over by the filter, so the window's listener must not add it again.
bool Consuming();
// The counts so far (the audit line, game/mouse_test.h).
Counters Read();

}  // namespace cod3::mousefilter
