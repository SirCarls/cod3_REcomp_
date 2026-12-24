// cod3 - test switches for the mouse at any polling rate (helpers/mousehz/MOUSEHZ.md, the proof plan). Both programs.
// [rexglue-native thread2 mousehz] 2026-12-01. All empty or off by default; then nothing here runs but two reads.
//   cod3_test_mouse_feed    a thread pushes SDL mouse motion events at a set rate, so they take the whole path a
//                           mouse's do from SDL_PushEvent on (the filter or the queue, MouseLook, inputkit, the view);
//   cod3_debug_mouse_audit  a line a second: the events, the filter, inputkit's counts, SDL's queue, the view angles;
//   cod3_test_hitch_ms      the game thread waits once at set times (a hitch, a load), from CL_AdjustAngles;
//   cod3_mouse_queue_legacy inputkit's motion queue batches as before 2026-12-01 (a batch per event; the 1 ms join
//                           off); command line or environment only. [mouse8k] A full ring folds either way.
#pragma once

namespace cod3::mousetest {

// UI thread, every UI frame (the HUD's on_frame): starts the feed, writes the audit lines, applies the legacy switch.
void UiTick();
// Game thread, at the top of the CL_AdjustAngles hook (game/mouse_look.cpp): cod3_test_hitch_ms.
void GuestTick();
// [rexglue-native thread2 mousehitch] 2026-12-07 cod3_test_mouse_virtual_capture: the apps' UpdateMouseCapture holds
// the mouse for aiming without the window's focus and without grabbing the pointer (no relative mode, no cursor
// change): the motion filter consumes, MouseLook takes. Test runs open their window unfocused on a desktop in use.
bool VirtualCapture();
// [mousehitch] 2026-12-07 (coordinator: "the wine runs are grabbing my mouse"): the feed's events carry
// kFeedMouseBase + its `which` (1..1000) as their mouse id; no real device uses that range (SDL's X11 ids are XInput2
// device numbers, under 256; Windows' are 0 or raw-input handles, which are pointers). With the virtual capture on,
// the motion filter hands over only these, so a person moving the real mouse over a test window turns nothing.
inline constexpr unsigned kFeedMouseBase = 0x7EED0000u;
bool IsFeedMouse(unsigned sdl_mouse_id);

}  // namespace cod3::mousetest
