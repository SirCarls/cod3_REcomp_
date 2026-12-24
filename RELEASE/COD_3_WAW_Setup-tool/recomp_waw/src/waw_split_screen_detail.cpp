// waw - World at War's campaign and zombies: both players of a split screen see full detail. [split-detail] 2026-12-22
//
// The console draws less in split screen. The places where the game decides that, each hooked in config/default.toml:
//   822C5E08  the settings of a level: simpler models twice as near, 65 % of the models and brushes, no glow or blur,
//             water sheeting or streamed textures, and particles at half size
//   8215C2C0  every second small object of the level is left out on the player's side,
//   821608D8  and on the server's: the two must agree
//   82181F80  half as many bodies stay on the ground
//   82418A78  no heat haze
//   821694A8  half as many bullet and blast marks for each player
//   8243C170  the 24 model shadows are shared out among the players
// What the level scripts leave out: waw_split_screen_scripts.cpp. Each player's own fog: waw_split_screen_fog.cpp.
// There is room for 24 shadows in every view: SCR_UpdateFrame (821456E8) hands each view to the renderer and empties
// the lists (82417428) before the next, so the 28 places for views and shadows (824176C8) are for one view at a time.

#include <array>
#include <cstdint>

#include <rex/cvar.h>
#include <rex/hook.h>

#include "generated/default/waw_pch.h"
#include "guest_memory/guest_words.h"
#include "split_screen/detail_log.h"
#include "waw_split_screen.h"

REXCVAR_DEFINE_BOOL(waw_split_screen_full_detail, true, "waw",
                    "In split screen every player sees the same detail as a single player. Off: as on the console, "
                    "with simpler models, fewer objects, shadows, bodies and marks, no heat haze, glow or blur. "
                    "Needs a restart")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
REXCVAR_DEFINE_BOOL(waw_debug_split_detail, false, "waw",
                    "Debug: log every 5 seconds what detail split screen has and how full the lists behind it get, and "
                    "at a level's start how many small objects it has")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

namespace waw::split_detail {

const split_screen::FullDetail& Detail() {
  static const split_screen::FullDetail detail(REXCVAR_GET(waw_split_screen_full_detail));
  return detail;
}

// The game knows two local players; a byte each says whether one is there, as its own count (822CB700) reads them.
int Players(const guest_memory::GuestWords& words) {
  return (words.Byte(0x842F35E0) != 0) + (words.Byte(0x842F3604) != 0);
}

namespace {

using split_screen::DetailLog;
using split_screen::ViewPool;
using split_screen::ObjectList;

// Sizes are the ones the game's own code checks, but for two: the view records, which it doesn't check (28 fit before
// the next list), and the moving models' points, which it takes for nearly full at 85 % of this.
constexpr std::array kPools{
    ViewPool{"view records", 0xDB80C, 28},
    ViewPool{"surface words", 0xDB884, 0x10000},
    ViewPool{"scene bytes", 0xD1B88, 0x40000},
    ViewPool{"draws", 0xD1B84, 0x8000},
    ViewPool{"effect meshes", 0xD2794, 0x800},
    ViewPool{"moving model bytes", 0xDB800, 0x600000, true},
};

constexpr split_screen::DetailPlaces kPlaces{
    .game = "waw",
    .setting_value = 0xC,
    .lod_scale_rigid = 0x84E4B254,
    .lod_scale_skinned = 0x84E4B1CC,
    .model_limit = 0x84E4B070,
    .brush_limit = 0x84E4B0C0,
    .bodies_allowed = 0x82AA359C,
    .view_data = 0x84C5CA00,
    .pools = kPools,
};
constexpr ObjectList kPlayersObjects{.count = 0x83160786, .first = 0x831607A0, .place_bytes = 16, .mark = 4};
constexpr ObjectList kServersObjects{.count = 0x8316078A, .first = 0x831607A8, .place_bytes = 8, .mark = 0};

DetailLog& Log() {
  static DetailLog log(kPlaces);
  return log;
}

}  // namespace
}  // namespace waw::split_detail

// Right after the game has read whether the screen is split.
void waw_split_screen_for_detail(PPCRegister& split) {
  split.u64 = waw::split_detail::Detail().SplitScreenForDetail(split.u8 != 0);
}

// Right after the game has counted the players on this screen.
void waw_players_for_detail(PPCRegister& players) {
  players.s64 = waw::split_detail::Detail().PlayersForDetail(players.s32);
}

// Empties the renderer's lists for the next view.
REX_EXTERN(__imp__sub_82417428);
REX_HOOK_RAW(sub_82417428) {
  if (REXCVAR_GET(waw_debug_split_detail)) {
    const guest_memory::GuestWords words(base);
    waw::split_detail::Log().SawView(words, waw::split_detail::Players(words));
  }
  __imp__sub_82417428(ctx, base);
}

// Sets up a level's small objects for the players.
REX_EXTERN(__imp__sub_8215C2C0);
REX_HOOK_RAW(sub_8215C2C0) {
  __imp__sub_8215C2C0(ctx, base);
  if (REXCVAR_GET(waw_debug_split_detail)) {
    waw::split_detail::Log().SawObjects(guest_memory::GuestWords(base), "players", waw::split_detail::kPlayersObjects);
  }
}

// Sets them up for the server.
REX_EXTERN(__imp__sub_821608D8);
REX_HOOK_RAW(sub_821608D8) {
  __imp__sub_821608D8(ctx, base);
  if (REXCVAR_GET(waw_debug_split_detail)) {
    waw::split_detail::Log().SawObjects(guest_memory::GuestWords(base), "server", waw::split_detail::kServersObjects);
  }
}
