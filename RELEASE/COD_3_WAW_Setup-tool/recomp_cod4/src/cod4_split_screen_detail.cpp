// cod4mp - Call of Duty 4's multiplayer: every player of a split screen sees full detail. [split-detail] 2026-12-22
// Only the multiplayer program builds this; the campaign has no split screen.
//
// Hooked in mp/config/default.toml, right after the game has counted the players on this screen:
//   8216BC48  no heat haze with more than one player
//   82139A88  the 24 model shadows are shared out among the players
// Nothing of this shows yet, also with one player: the native renderer draws neither, and the game's own code leaves
// these shadows off in multiplayer (sc_enable starts at 0). See docs/SPLIT_SCREEN_DETAIL.md.
// There is room for 24 shadows in every view: the game (822C3980) hands each view to the renderer and empties the lists
// (8216A9B8) before the next, so the 28 places for views and shadows (82139780) are for one view at a time.

#include <array>
#include <cstdint>

#include <rex/cvar.h>
#include <rex/hook.h>

#include "generated/default_mp/cod4mp_pch.h"
#include "guest_memory/guest_words.h"
#include "split_screen/detail_log.h"
#include "split_screen/full_detail.h"

REXCVAR_DEFINE_BOOL(cod4_split_screen_full_detail, true, "cod4",
                    "In split screen every player sees the same detail as a single player. Off: as on the console, "
                    "without heat haze and with fewer model shadows, if those are turned on (sc_enable). The "
                    "native renderer draws neither yet, also with one player, so for now both look the same. "
                    "Needs a restart")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
REXCVAR_DEFINE_BOOL(cod4_debug_split_detail, false, "cod4",
                    "Debug: log every 5 seconds what detail split screen has and how full the lists behind it get")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

namespace cod4::split_detail {
namespace {

using split_screen::DetailLog;
using split_screen::ViewPool;

const split_screen::FullDetail& Detail() {
  static const split_screen::FullDetail detail(REXCVAR_GET(cod4_split_screen_full_detail));
  return detail;
}

// Sizes are the ones the game's own code checks, but for the view records, which it doesn't check (28 fit before the
// next list).
constexpr std::array kPools{
    ViewPool{"view records", 0xB6008, 28},
    ViewPool{"surface words", 0xB6078, 0x10000},
    ViewPool{"scene bytes", 0xAFB88, 0x20000},
    ViewPool{"draws", 0xAFB84, 0x8000},
    ViewPool{"moving model bytes", 0xB5FFC, 0x480000, true},
};

// The console's multiplayer has no settings for the most models and brushes, and no count of bodies.
constexpr split_screen::DetailPlaces kPlaces{
    .game = "cod4mp",
    .setting_value = 0xC,
    .lod_scale_rigid = 0x85009C64,
    .lod_scale_skinned = 0x85009C00,
    .model_limit = 0,
    .brush_limit = 0,
    .bodies_allowed = 0,
    .view_data = 0x84CD363C,
    .pools = kPools,
};

DetailLog& Log() {
  static DetailLog log(kPlaces);
  return log;
}

// A byte for each local player says whether the player is there, as the game's own count (822C8918) reads it.
int Players(const guest_memory::GuestWords& words) {
  constexpr uint32_t kFirst = 0x82435770, kStep = 0x24, kMostPlayers = 4;
  int players = 0;
  for (uint32_t i = 0; i < kMostPlayers; ++i) players += words.Byte(kFirst + i * kStep) != 0;
  return players;
}

}  // namespace
}  // namespace cod4::split_detail

// Right after the game has counted the players on this screen.
void cod4_players_for_detail(PPCRegister& players) {
  players.s64 = cod4::split_detail::Detail().PlayersForDetail(players.s32);
}

// Empties the renderer's lists for the next view.
REX_EXTERN(__imp__sub_8216A9B8);
REX_HOOK_RAW(sub_8216A9B8) {
  if (REXCVAR_GET(cod4_debug_split_detail)) {
    const guest_memory::GuestWords words(base);
    cod4::split_detail::Log().SawView(words, cod4::split_detail::Players(words));
  }
  __imp__sub_8216A9B8(ctx, base);
}
