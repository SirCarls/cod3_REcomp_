// cod3 - a value kept apart for each player on this screen (see own_value.h).

#include "game/split_screen/own_value.h"

#include <utility>

#include <rex/cvar.h>
#include <rex/logging.h>

#include "game/guest.h"
#include "game/view_time.h"

REXCVAR_DEFINE_BOOL(cod3_split_screen_own_values, true, "cod3/Video",
                    "Split screen: the sprinting gun, the vehicle camera, the concussion fade and the mounted gun's "
                    "pale tint are each player's own. Off: one for the whole screen, as on the console, where players "
                    "disturb each other's")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_debug_split_screen_values, false, "cod3/Debug",
                    "Log each player's sprinting gun, vehicle camera, concussion fade and mounted gun tint, at most "
                    "every 100 ms, whether all views of a picture show the same moment, and how many bullet tracers "
                    "the game made and drew in each view")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

namespace cod3::split_screen {
namespace {
constexpr uint32_t kLogEveryMs = 100;
}  // namespace

OwnValue::OwnValue(const char* name, std::vector<SharedWord> words) : name_(name), words_(std::move(words)) {
  for (std::vector<uint32_t>& kept : kept_) {
    for (const SharedWord& word : words_) kept.push_back(word.first_bits);
  }
}

void OwnValue::RunFor(int player, PPCFunc* function, PPCContext& ctx, uint8_t* base) {
  const int keeper = player == kNotLocal ? kMostPlayers : player;
  HandTo(REXCVAR_GET(cod3_split_screen_own_values) ? keeper : kNoKeeper, base);
  function(ctx, base);
  if (REXCVAR_GET(cod3_debug_split_screen_values)) Log(keeper, base);
}

// Puts the keeper's words in place and keeps the ones that were there for their owner. When they had no owner (the
// first time, or while the setting was off) the keeper takes them over as they are.
void OwnValue::HandTo(int keeper, uint8_t* base) {
  if (keeper == holder_) return;
  if (keeper != kNoKeeper && holder_ != kNoKeeper) {
    for (size_t i = 0; i < words_.size(); ++i) {
      kept_[holder_][i] = guest::ReadU32(base, words_[i].address);
      guest::WriteU32(base, words_[i].address, kept_[keeper][i]);
    }
  }
  holder_ = keeper;
}

void OwnValue::Log(int keeper, uint8_t* base) {
  const ViewTime time(base);
  if (time.GameMs() - logged_ms_[keeper] < kLogEveryMs) return;
  logged_ms_[keeper] = time.GameMs();
  const float value = guest::ReadF32(base, words_.front().address);
  if (keeper < kMostPlayers) {
    REXLOG_INFO("cod3: split screen: {} of player {}: {:.4f} at {} ms, picture of {} ms", name_, keeper + 1, value,
                time.GameMs(), time.FrameMs());
  } else {
    REXLOG_INFO("cod3: split screen: {} of nobody on this screen: {:.4f} at {} ms", name_, value, time.GameMs());
  }
}

}  // namespace cod3::split_screen
