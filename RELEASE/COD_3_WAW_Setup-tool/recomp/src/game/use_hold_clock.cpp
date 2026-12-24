// cod3 - how long each player has really held the Use button (see use_hold_clock.h).

#include "game/use_hold_clock.h"

#include <algorithm>

namespace cod3::use_hold {
namespace {
// A press is handed over in the frame after it, and no frame is this long. A press "older" than this came without a
// time of its own (+activate typed in the console).
constexpr int32_t kOldestPressMs = 5000;
}  // namespace

std::optional<HoldClock::Press>* HoldClock::LastOf(int player) {
  return player >= 0 && player < static_cast<int>(last_.size()) ? &last_[static_cast<size_t>(player)] : nullptr;
}

void HoldClock::ButtonDown(int player, int key, int32_t time, int32_t now) {
  std::lock_guard lock(mutex_);
  if (auto* last = LastOf(player)) {
    const int32_t age = now - time;
    *last = Press{key, age >= 0 && age <= kOldestPressMs ? time : now, std::nullopt};
  }
}

void HoldClock::ButtonUp(int player, int key, int32_t time) {
  std::lock_guard lock(mutex_);
  if (auto* last = LastOf(player); last && *last && (*last)->key == key && !(*last)->up) (*last)->up = time;
}

std::optional<int> HoldClock::KeyHeld(int player) {
  std::lock_guard lock(mutex_);
  const auto* last = LastOf(player);
  return last && *last && !(*last)->up ? std::optional((*last)->key) : std::nullopt;
}

int HoldClock::HeldMs(int player, int32_t now) {
  std::lock_guard lock(mutex_);
  const auto* last = LastOf(player);
  return last && *last ? std::max(0, (*last)->up.value_or(now) - (*last)->down) : 0;
}

}  // namespace cod3::use_hold
