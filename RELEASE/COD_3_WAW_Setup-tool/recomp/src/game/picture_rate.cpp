// cod3 - the frame rate limit for pictures outside the game's frames (FrameRate::PictureSent, game/frame_rate.h).
//
// Who draws them (campaign addresses):
//   0x824EF308, 0x824EEBA0  films, each in a loop of its own on the main thread
//   0x82527B70              the loading screen's thread: draw, sleep 1 ms, again
//   0x82525308              the loader's picture between two steps of a level start, and while it waits for a file
//   0x82526240, 0x824EECF8  the loader's callback: the plain loading screen (at most 30 a second) or the briefing
// Films and the thread have nothing else to do, so they wait. The loader has: its pictures only show that the load goes
// on, so one that comes too early is left out, as the plain loading screen does by itself.

#include "game/frame_rate.h"
#include "game/program.h"

#include <rex/hook.h>

// The end of a picture: sends its list to the renderer and opens the next one. Every picture passes here, except in the
// campaign those of 0x82525190, which holds the render lock around its own copy of this (hooked in watchdog.cpp).
REX_EXTERN(__imp__sub_8212DED0);
REX_HOOK_RAW(sub_8212DED0) {
  __imp__sub_8212DED0(ctx, base);
  cod3::FrameRate::Get().PictureSent();
}

REX_EXTERN(__imp__sub_82526240);
REX_HOOK_RAW(sub_82526240) {
  if (cod3::FrameRate::Get().PictureIsDue()) __imp__sub_82526240(ctx, base);
}

#ifndef COD3_MP
REX_EXTERN(__imp__sub_82525308);
REX_HOOK_RAW(sub_82525308) {
  const bool sends_picture = (ctx.r3.u32 & 0xFF) != 0;  // otherwise it only adds to the picture in the making
  if (!sends_picture || cod3::FrameRate::Get().PictureIsDue()) __imp__sub_82525308(ctx, base);
}

REX_EXTERN(__imp__sub_824EECF8);
REX_HOOK_RAW(sub_824EECF8) {
  if (cod3::FrameRate::Get().PictureIsDue()) __imp__sub_824EECF8(ctx, base);
}
#endif
