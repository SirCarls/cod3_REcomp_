// cod3mp: [claude-9b] automated tests' helpers (test_autojoin_mp.cpp).
#pragma once

#include <cstdint>
#include <string>

namespace cod3::mp_test {

// Once a drawn frame (after BeginNextFrame): the front end's page trace (cod3_debug_menu_pages).
void EachFrame(uint8_t* base);

// [claude-9b-think] 2026-11-02 UNTESTED (test_syslink_mp.cpp), called by EachFrame: while cod3_test_syslink is
// set, queues one step of the system link driver on the game's main thread (Engine::QueueGuestTask).
void SyslinkFrame(uint8_t* base);

// [rexglue-native thread2] 2026-12-01 tr2 (cod3_debug_menu_route, debug, off; PAGE11.md's cheapest check). The
// in-match menu system's draw (pc_menu.cpp's InGameMenuSystem__vfunc_14 hook) calls Begin before the game's draw and
// End with Begin's result after it; FEText::Draw (button_prompts.cpp's hook) calls MenuRouteText with the text.
uint32_t MenuRouteDrawBegin(uint8_t* base, uint32_t system);
void MenuRouteDrawEnd(uint32_t outer);
void MenuRouteText(uint8_t* base, uint32_t text);
// [rexglue-native thread2 land] 2026-12-01: the in-match system's update (InGameMenuSystem__vfunc_16, 0x824DBAA8),
// hooked by post_effects.cpp (P16), calls this before the game's update with r3 (the system).
void MenuRouteUpdate(uint8_t* base, uint32_t system);

// [rexglue-native thread2] 2026-12-01 src3 (cod3_debug_menu_route, debug, off). pc_menu.cpp's HandleButton hook
// (FEMenuSystem__vfunc_17 = cod3mp FEMenuSystem__HandleButton 0x824D5A08) calls MenuRouteButton first with r3 (the
// system), r4 (the button code) and r5 (the player), uncapped. Its Press (our keyboard and mouse presses) calls
// MenuRoutePress after the press with the pages before and after; `source` says key or mouse.
void MenuRouteButton(uint8_t* base, uint32_t system, uint32_t code, uint32_t player);
void MenuRoutePress(uint8_t* base, uint32_t system, uint32_t code, uint32_t player, const char* source,
                    uint32_t page_before, uint32_t page_after, int32_t id_before);

// [rexglue-native thread2] 2026-12-01 autojoin-fe (tests only): cod3mp_app.cpp. An SDL keyboard or mouse entry as
// cod3_test_sdl_input takes it, without its time ("key:W:down", "mouse:left:up"), pushed to the game window by the UI
// thread's next frame. Any thread; false: not understood (logged) or too many waiting. Used by cod3_test_after_spawn.
bool QueueSdlTestEntry(const std::string& entry);

// The tests' one clock: real time in milliseconds, the same at any frame rate.
int64_t TestClockMs();

// Ends a test run at once with this exit code, the log written out (the SDK's teardown waits on game threads that
// never stop).
[[noreturn]] void EndTestProcess(int code);

}  // namespace cod3::mp_test
