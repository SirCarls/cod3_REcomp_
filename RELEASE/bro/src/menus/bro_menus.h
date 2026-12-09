/* [menus-native] 2026-11-30 Big Red One's native in-game Options, on menukit (COD_3_WAW_Setup-tool/recomp/src/menukit/,
 * the core
 * every port shares): Finest Hour's (fh/src/menus/fh_menus.h, [acct2-fh] 2026-11-29) for Big Red One.
 *
 * The rows are bro/menus/bro/pause_options.toml, each "setting:<key>" a bro.toml setting described in settings.toml
 * beside it (label, kind, range, values; both made by dev/agents/acct2-fh/menus/genmenus2.py from the F2 window's
 * rows), their words in bro/menus/common/text_en.toml: the copies beside the program (menus/..., put there by the
 * build) are read first, so a change needs no build; else the ones built in. A row goes through the same calls F2's
 * rows make (f2::Get, rex::cvar::SetFlagByName: bro_f2_store.cpp), so what it changes applies as F2's does and is
 * written into bro.toml when the page closes. A row whose setting this build doesn't have is left out and logged.
 *
 * Drawn as Call of Duty 3's and Finest Hour's are, with the F2 window's Dear ImGui over the game's picture: the modern
 * look, or the original one with BRO_MENU_STYLE=original. The picture behind is the game's color for now.
 *
 * Where it opens (step 1, as Finest Hour's first landing): over the game's pause menu, Back on the controller (a tap,
 * not with Start), or O on the keyboard, while the pause menu is up (bro_ui_paused, bro_menu_mouse.c: the in-game
 * screen manager's active screen has items; the HUD has none). Back on its first level (B, Escape) closes it and the
 * pause menu is the game's again.
 *
 * [menus-native] 2026-11-30 step 2: it also takes over the game's own Pause > Options. The pause menu is the in-game
 * manager's screen 0 (vtable 0x008289F8, made at 0x003316AE; items Resume, Options, XBoxLive, Restart, Quit by the
 * builder 0x00329C80). Its item-chosen method (vtable +0x38) is 0x00336670, thiscall(index), ret 4; index 1 runs
 * manager->vtable[+0x0C](1), which pushes screen 1, the game's Options (vtable 0x0082A388). recomp_manual.c hands back
 * a stand-in for 0x00336670 while this page can open (bro_menus_take_over_ready): for index 1 the page opens at the
 * next frame instead and the pause menu stays under it; any other index is the game's. BRO_NATIVE_OPTIONS=0 keeps the
 * game's own Options page.
 *
 * Every call on the game's thread, which also draws (bro_f2.h). Single player: one page, player 1's. */
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

/* 1 while the page is up, and after it closed until every key and button that was down is let go: the game then
 * gets no input (bro_f2_game_gets_input). */
int bro_menus_hold_input(void);

/* [menus-native] 2026-11-30 Pause > Options (recomp_manual.c): 1 when the game's Options item should open this page
 * instead (the pause menu is up, the menu files are usable, BRO_NATIVE_OPTIONS isn't 0); then _take_over_options()
 * asks for it, and the page opens at the next frame (Frame, on the same thread). */
int bro_menus_take_over_ready(void);
void bro_menus_take_over_options(void);

#ifdef __cplusplus
}

#include <string>

union SDL_Event;
struct ImGuiIO;

namespace bro::menus {

// bro_f2_events, before F2 sees them: the opening key while the game is paused, and the page's keys and clicks while
// it is up (peeked events: the keys, the text, the mouse's buttons and wheel).
void Events(const SDL_Event* events, int count, bool f2_open);

// bro_f2_events, inside the ImGui frame, after F2's window: the controller, the pointer (in ImGui's display; `over`
// false when it is outside the picture), the layout and the draw.
void Frame(const ImGuiIO& io, float pointer_x, float pointer_y, bool over);

bool Up();
void Close();  // F2 opened, or the game stopped being paused

// For the headless test (BRO_F2_TEST): "options" opens the page (paused or not), "options <input>" presses one of
// up, down, left, right, accept, back, prev, next, default. False when it can't (nothing usable, an unknown word).
bool TestStep(const std::string& words);

}  // namespace bro::menus
#endif
