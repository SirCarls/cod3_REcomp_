// cod3 - SPRINT BUTTON, USE ON CONTROLLER and USE ON KEYBOARD (see menu_hold_rows.h).

#include "game/menu_hold_rows.h"

#include <algorithm>

#include "game/menu_port_rows.h"
#include "game/movement/sprint_choice.h"
#include "game/use_hold.h"
#if !defined(COD3_MP)
#include "game/movement/settings.h"  // the campaign can have sprint off
#endif

namespace cod3::portrows {
namespace {

using movement::SprintChoice;
using movement::SprintMode;
using use_hold::Device;

// Use's scale: a press, then 50 ms steps to a second. The game's own hold (g_useholdtime with every controller layout)
// is one of the steps and is stored as "the game's own", not as its number.
constexpr int kStepMs = 50, kMostMs = 1000, kGameMs = 250;
constexpr int kAsPlayer1 = -1;  // a place before the scale, for players 2 to 4

int NextPlace(int ms, bool right) {
  const int next = right ? (ms / kStepMs + 1) * kStepMs : (ms + kStepMs - 1) / kStepMs * kStepMs - kStepMs;
  return std::clamp(next, 0, kMostMs);
}

// use_hold.h's stored values to a place on the scale and back.
int PlaceOf(int player, int stored) {
  if (player > 0 && stored == -1) return kAsPlayer1;
  return stored < 0 ? kGameMs : stored;
}
int StoredFor(int player, int place) {
  if (place == kAsPlayer1) return -1;
  if (place == kGameMs) return player > 0 ? -2 : -1;
  return place;
}

int KeyboardPlace() {
  const int ms = use_hold::KeyboardSettingMs();
  return ms < 0 ? kGameMs : ms;
}

}  // namespace

std::string HoldRows::Milliseconds(int ms) {
  if (ms == 0) return Words("COD3_PORT_V_PRESS", "PRESS");
  std::string text = Words("COD3_PORT_V_HOLD_MS", "HOLD {0} MS");
  if (const size_t at = text.find("{0}"); at != std::string::npos) text.replace(at, 3, std::to_string(ms));
  return text;
}

std::string HoldRows::Value(int player, int row) {
  const std::string player1 = Words("COD3_PORT_V_PLAYER1", "PLAYER 1'S");
  switch (row) {
    case kSprintButton:
      if (SprintChoice::OwnOf(player) == SprintChoice::kAsPlayer1) return player1;
      return SprintChoice::For(player) == SprintMode::kTapOrHold ? Words("COD3_PORT_V_TAP_OR_HOLD", "TAP OR HOLD")
                                                                 : Words("COD3_PORT_V_HOLD", "HOLD");
    case kUseController: {
      const int place = PlaceOf(player, use_hold::OwnSettingMs(player));
      return place == kAsPlayer1 ? player1 : Milliseconds(place);
    }
    case kUseKeyboard: return Milliseconds(KeyboardPlace());
  }
  return {};
}

std::string HoldRows::Note(int player, int row) {
  const char* const player1 = "PLAYER 1'S CHOICE UNTIL CHANGED HERE";
  switch (row) {
    case kSprintButton:
#if !defined(COD3_MP)
      if (!movement::SprintSetting()) return Words("COD3_PORT_N_SPRINT_OFF", "ONLY WITH SPRINT ON");
#endif
      if (SprintChoice::OwnOf(player) == SprintChoice::kAsPlayer1) return Words("COD3_PORT_N_PLAYER1", player1);
      return SprintChoice::For(player) == SprintMode::kTapOrHold
                 ? Words("COD3_PORT_N_SPRINT_TAP",
                         "A TAP KEEPS YOU SPRINTING UNTIL YOU STOP, AIM OR FIRE. HOLDING WORKS TOO")
                 : Words("COD3_PORT_N_SPRINT_HOLD", "YOU SPRINT WHILE THE BUTTON IS HELD");
    case kUseController: {
      const int place = PlaceOf(player, use_hold::OwnSettingMs(player));
      if (place == kAsPlayer1) return Words("COD3_PORT_N_PLAYER1", player1);
      return place == 0 ? Words("COD3_PORT_N_USE_PRESS",
                                "A PRESS TAKES THE WEAPON, GUN OR VEHICLE IN REACH. WITH NOTHING IN REACH IT RELOADS")
                        : Words("COD3_PORT_N_USE_HOLD",
                                "HOLD IT FOR A WEAPON, GUN OR VEHICLE. A SHORTER PRESS RELOADS (THE GAME'S OWN: 250 "
                                "MS)");
    }
    case kUseKeyboard:
      return KeyboardPlace() == 0 ? Words("COD3_PORT_N_KEY_PRESS",
                                          "A PRESS OF THE USE KEY TAKES THE WEAPON, GUN OR VEHICLE IN REACH")
                                  : Words("COD3_PORT_N_KEY_HOLD",
                                          "HOW LONG THE USE KEY IS HELD FOR A WEAPON, GUN OR VEHICLE");
  }
  return {};
}

bool HoldRows::StepController(int player, bool right) {
  const int stored = use_hold::OwnSettingMs(player);
  const int place = PlaceOf(player, stored);
  int next;
  if (place == kAsPlayer1) {
    next = right ? 0 : kAsPlayer1;
  } else {
    next = place == 0 && !right && player > 0 ? kAsPlayer1 : NextPlace(place, right);
  }
  const int store = StoredFor(player, next);
  return store != stored && use_hold::PickMs(player, Device::kController, store);
}

bool HoldRows::StepKeyboard(bool right) {
  const int place = KeyboardPlace(), next = NextPlace(place, right);
  return next != place && use_hold::PickMs(0, Device::kKeyboard, next == kGameMs ? -1 : next);
}

bool HoldRows::Step(int player, int row, bool right) {
  switch (row) {
    case kSprintButton: return SprintChoice::Step(player, right);
    case kUseController: return StepController(player, right);
    case kUseKeyboard: return StepKeyboard(right);
  }
  return false;
}

}  // namespace cod3::portrows
