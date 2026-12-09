/* [acct2-fh] 2026-11-29 Finest Hour's native in-game Options, on menukit (COD_3_WAW_Setup-tool/recomp/src/menukit/,
 * the core every port shares), copied from Call of Duty 3's (recomp/src/ui/menus/cod3_menukit.*; owner 02:09 "Copy
 * cod3's", "Also it'll be native menu's").
 *
 * The rows are fh/menus/fh/pause_options.toml, each "setting:<key>" a fh.toml setting described in settings.toml beside
 * it (label, kind, range, values), their words in fh/menus/common/text_en.toml: the copies beside the program
 * (menus/..., put there by the build) are read first, so a change needs no build; else the ones built in. A row goes
 * through the same calls F2's rows make (f2::Get, rex::cvar::SetFlagByName: fh_f2_store.cpp over fh_settings.c), so
 * what it changes applies as F2's does and is written into fh.toml when the page closes.
 *
 * Drawn as Call of Duty 3's are, with the F2 window's Dear ImGui over the game's picture: the modern look (a category
 * list on the left, then the page's rows), or the original one (one page at a time, the bumpers between pages) with
 * FH_MENU_STYLE=original. The picture behind is the game's color (menus' [menu.backdrop] fallback) until the setup
 * tool rips the disc's picture.
 *
 * Where it opens: Call of Duty 3's takes over the game's own Pause > Options page. Finest Hour's pause menu hasn't been
 * read yet (its Options page is still to be found in the game's code), so for now the page opens over the game's
 * pause menu: Back on the controller (a tap, not with Start), or O on the keyboard, while the game is paused. Back on
 * its first level (B, Escape) closes it and the pause menu is the game's again. The takeover is step 2 (README).
 *
 * Every call on the game's thread, the one that draws (fh_f2.cpp's frame). Single player: one page, player 1's. */
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

/* 1 while the page is up, and after it closed until every key and button that was down is let go: the game then
 * gets no input (fh_f2_game_gets_input). */
int fh_menus_hold_input(void);

#ifdef __cplusplus
}

#include <string>

union SDL_Event;
struct ImGuiIO;

namespace fh::menus {

// fh_f2_events, before F2 sees them: the opening key while the game is paused, and the page's keys and clicks while
// it is up (peeked events: the keys, the text, the mouse's buttons and wheel).
void Events(const SDL_Event* events, int count, bool f2_open);

// fh_f2_events, inside the ImGui frame, after F2's window: the controller, the pointer (in ImGui's display; `over`
// false when it is outside the picture), the layout and the draw.
void Frame(const ImGuiIO& io, float pointer_x, float pointer_y, bool over);

bool Up();
void Close();  // F2 opened, or the game stopped being paused

// For the headless test (FH_F2_TEST): "options" opens the page (paused or not), "options <input>" presses one of
// up, down, left, right, accept, back, prev, next, default. False when it can't (nothing usable, an unknown word).
bool TestStep(const std::string& words);

}  // namespace fh::menus
#endif
