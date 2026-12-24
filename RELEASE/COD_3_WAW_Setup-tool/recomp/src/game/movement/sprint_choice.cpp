// cod3 - each player's choice for the sprint button (see sprint_choice.h).

#include "game/movement/sprint_choice.h"

#include <algorithm>

#include <rex/cvar.h>

#include "game/program.h"

REXCVAR_DEFINE_BOOL(cod3_sprint_toggle, false, "cod3/Movement",
                    "The sprint button: false = hold (you sprint while it is held); true = tap or hold (a short tap "
                    "keeps you sprinting until you stop moving forward, aim, fire or tap again; holding it works as "
                    "before). Player 1's; split-screen players 2 to 4 have cod3_sprint_toggle_p2 .. _p4. How long Use "
                    "is held is another setting (cod3_use_hold_ms) and changes nothing here")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
#if defined(COD3_MP)
#define COD3_SPRINT_BUTTON_OF_PLAYER(n)                                                                       \
  REXCVAR_DEFINE_INT32(cod3_sprint_toggle_p##n, -1, "cod3/Movement",                                          \
                       "Split screen: player " #n "'s own sprint button. -1 = as player 1 "                   \
                       "(cod3_sprint_toggle); 0 = hold; 1 = tap or hold")                                     \
      .range(-1, 1)                                                                                           \
      .lifecycle(rex::cvar::Lifecycle::kHotReload)
COD3_SPRINT_BUTTON_OF_PLAYER(2);
COD3_SPRINT_BUTTON_OF_PLAYER(3);
COD3_SPRINT_BUTTON_OF_PLAYER(4);
#undef COD3_SPRINT_BUTTON_OF_PLAYER
#endif

namespace cod3::movement {

SprintChoice::Own SprintChoice::OwnOf(int player) {
  int own = kAsPlayer1;
  switch (player) {
#if defined(COD3_MP)
    case 1: own = REXCVAR_GET(cod3_sprint_toggle_p2); break;
    case 2: own = REXCVAR_GET(cod3_sprint_toggle_p3); break;
    case 3: own = REXCVAR_GET(cod3_sprint_toggle_p4); break;
#endif
    case 0: return REXCVAR_GET(cod3_sprint_toggle) ? kTapOrHold : kHold;
    default: break;
  }
  return static_cast<Own>(std::clamp<int>(own, kAsPlayer1, kTapOrHold));
}

SprintMode SprintChoice::For(int player) {
  Own own = OwnOf(player);
  if (own == kAsPlayer1) own = OwnOf(0);
  return own == kTapOrHold ? SprintMode::kTapOrHold : SprintMode::kHold;
}

const char* SprintChoice::SettingName(int player) {
  static constexpr const char* kNames[kPlayers] = {"cod3_sprint_toggle", "cod3_sprint_toggle_p2",
                                                   "cod3_sprint_toggle_p3", "cod3_sprint_toggle_p4"};
  const int players = cod3::kMultiplayer ? kPlayers : 1;
  return player >= 0 && player < players ? kNames[player] : nullptr;
}

bool SprintChoice::Pick(int player, Own own) {
  const char* name = SettingName(player);
  if (!name || own == OwnOf(player) || (player == 0 && own == kAsPlayer1)) return false;
  if (player == 0) return rex::cvar::SetFlagByName(name, own == kTapOrHold ? "true" : "false");
  return rex::cvar::SetFlagByName(name, std::to_string(int(own)));
}

bool SprintChoice::Step(int player, bool right) {
  const int first = player == 0 ? kHold : kAsPlayer1, count = kTapOrHold - first + 1;
  const int place = OwnOf(player) - first;
  return Pick(player, static_cast<Own>(first + (place + (right ? 1 : count - 1)) % count));  // round and round
}

}  // namespace cod3::movement
