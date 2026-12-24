// cod3 - see game/mouse_filter.h and game/mouse_filter_core.h.
// [rexglue-native thread2 mousehz M3] 2026-12-01, after [waw-decomp/bro1]'s bro_pad.c filter (tree46).

#include "game/mouse_filter.h"
#include "game/mouse_test.h"  // [mousehitch] VirtualCapture, IsFeedMouse

#include <SDL3/SDL_events.h>

#include <rex/cvar.h>
#include <rex/logging.h>

#include "game/mouse_look.h"

// Proof switch (A/B): false brings back the motion events in SDL's queue, one a mouse report, as before.
REXCVAR_DEFINE_BOOL(cod3_mouse_event_filter, true, "cod3/Mouse",
                    "Hand the mouse's motion to the game as SDL makes it, outside SDL's event queue, while aiming "
                    "(a high polling rate can't fill the queue and lose keys or clicks); false: through the queue, "
                    "one event a mouse report, as before")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

namespace cod3::mousefilter {
namespace {

// Any thread (Windows: SDL's raw-input thread). The event's own SDL timestamp goes along for acceleration's timing
// (MouseLook::AddDeltaAt, mousehz M2).
void ToMouseLook(float dx, float dy, uint64_t sdl_timestamp_ns) {
  cod3::MouseLook::Get().AddDeltaAt(dx, dy, sdl_timestamp_ns);
}

FilterCore g_core(&ToMouseLook);
SDL_EventFilter g_earlier = nullptr;  // a filter set before ours, asked first
void* g_earlier_userdata = nullptr;
bool g_installed = false;

bool SDLCALL Filter(void* userdata, SDL_Event* event) {
  (void)userdata;
  if (g_earlier && !g_earlier(g_earlier_userdata, event)) return false;
  g_core.SetEnabled(REXCVAR_GET(cod3_mouse_event_filter));
  // [rexglue-native thread2 mousehitch] 2026-12-07 test only: while cod3_test_mouse_virtual_capture holds the mouse
  // without grabbing it, a real mouse moving over the window still sends motion; only the test feed's turns the view.
  // It goes on as a menu pointer event, and the listener ignores it (Consuming()).
  if (event->type == SDL_EVENT_MOUSE_MOTION && cod3::mousetest::VirtualCapture() &&
      !cod3::mousetest::IsFeedMouse(event->motion.which))
    return true;
  return g_core.Filter(event);
}

}  // namespace

void Install() {
  if (g_installed) return;
  g_installed = true;
  // The earlier filter and the core are ready before SDL can call ours (SDL_SetEventFilter takes SDL's watcher lock).
  SDL_GetEventFilter(&g_earlier, &g_earlier_userdata);
  g_core.SetEnabled(REXCVAR_GET(cod3_mouse_event_filter));
  SDL_SetEventFilter(&Filter, nullptr);
  REXLOG_INFO("cod3: mouse event filter on (cod3_mouse_event_filter {}){}", REXCVAR_GET(cod3_mouse_event_filter),
              g_earlier ? ", after an earlier filter" : "");
}

void SetCapturing(bool relative_capture) { g_core.SetCapturing(relative_capture); }

bool Consuming() { return g_installed && g_core.Consuming(); }

Counters Read() { return g_core.Read(); }

}  // namespace cod3::mousefilter
