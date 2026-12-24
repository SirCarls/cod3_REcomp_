// waw - World at War: each player of a split screen has their own fog. [split-detail] 2026-12-22
//
// A level's fog areas (maps/_load.gsc, trigger_fog) change the fog of the player who walks into one, and the server
// keeps a fog for each player (G_setfog, 821B0E50). But the players' side has room for one: whoever's fog came last
// would be in every view, and the scripts leave the areas out in split screen. Here that record, with the fog now and
// the ones it changes from and to, is kept for each player. All that writes it or draws with it works for one player at
// a time, and each view takes its own copy of it for the renderer (82401350, to the view's data + DB810).

#include <cstdint>

#include <rex/hook.h>

#include "generated/default/waw_pch.h"
#include "guest_memory/guest_words.h"
#include "split_screen/record_per_player.h"
#include "waw_split_screen.h"

namespace waw::split_detail {
namespace {

using guest_memory::GuestWords;

// The players' side's fog record, turned to one player at a time.
class FogOfPlayers {
 public:
  void TurnTo(const GuestWords& words, int player) {
    if (Detail().On()) fog_.TurnTo(words, player);
  }
  void GiveToAll(const GuestWords& words) {
    if (Detail().On()) fog_.GiveToAll(words);
  }

 private:
  static constexpr uint32_t kFog = 0x84A85004, kWords = 0x90 / 4;
  static constexpr int kMostPlayers = 2;
  split_screen::RecordPerPlayer fog_{kFog, kWords, kMostPlayers};
};

FogOfPlayers& Fog() {
  static FogOfPlayers fog;
  return fog;
}

}  // namespace
}  // namespace waw::split_detail

// CG_ParseFog: the server has a new fog for this player.
REX_EXTERN(__imp__sub_821223F8);
REX_HOOK_RAW(sub_821223F8) {
  waw::split_detail::Fog().TurnTo(guest_memory::GuestWords(base), ctx.r3.s32);
  __imp__sub_821223F8(ctx, base);
}

// CG_SetConfigValues: a level begins for this player, without fog.
REX_EXTERN(__imp__sub_821225B8);
REX_HOOK_RAW(sub_821225B8) {
  waw::split_detail::Fog().TurnTo(guest_memory::GuestWords(base), ctx.r3.s32);
  __imp__sub_821225B8(ctx, base);
}

// CG_DrawActiveFrame: this player's view.
REX_EXTERN(__imp__sub_8212C8A8);
REX_HOOK_RAW(sub_8212C8A8) {
  waw::split_detail::Fog().TurnTo(guest_memory::GuestWords(base), ctx.r3.s32);
  __imp__sub_8212C8A8(ctx, base);
}

// setVolFog of the players' scripts (.csc): it is for the whole screen.
REX_EXTERN(__imp__sub_822FBF10);
REX_HOOK_RAW(sub_822FBF10) {
  __imp__sub_822FBF10(ctx, base);
  waw::split_detail::Fog().GiveToAll(guest_memory::GuestWords(base));
}

// The renderer starts: no fog.
REX_EXTERN(__imp__sub_82419ED8);
REX_HOOK_RAW(sub_82419ED8) {
  __imp__sub_82419ED8(ctx, base);
  waw::split_detail::Fog().GiveToAll(guest_memory::GuestWords(base));
}

// Writes the fog to a saved game or reads it from there. A saved game has room for one: the first player's.
REX_EXTERN(__imp__sub_8241A030);
REX_HOOK_RAW(sub_8241A030) {
  const guest_memory::GuestWords words(base);
  const bool writes = words.Byte(ctx.r3.u32 + 0x24) != 0;
  waw::split_detail::Fog().TurnTo(words, 0);
  __imp__sub_8241A030(ctx, base);
  if (!writes) waw::split_detail::Fog().GiveToAll(words);
}
