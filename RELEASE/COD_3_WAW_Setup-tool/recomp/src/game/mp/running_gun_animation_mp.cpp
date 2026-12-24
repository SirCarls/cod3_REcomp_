// cod3mp - each player on this screen has their own running gun animation.
//
// The game writes down which animation the first-person gun is running (0x825FF9B8: +0 its methods, +4 the animation).
// Starting an animation (0x82454D08, and 0x82455088 for raising the gun to the eye) names this record as the one to tell
// when the animation reaches its end; it is emptied then. The gun starts to stand idle only when the record holds none
// of the gun's other animations (0x8244AEA8): the raise, the shot or the reload is to finish first.
//
// There is one record, but up to four players on this screen, each with a gun, so player 2's gun waits for player 1's
// animation. If what player 1's gun runs is one that never reaches an end, the guns of the others can't start to stand
// idle at all, and a gun that has started nothing yet (new_gun_start_mp.cpp) stays beside the camera until its player
// fires.
//
// The fix: one record for each player. Player 1 keeps the game's own, so one player alone plays as on the console. For
// the others the game's record holds their animation while the game works on their gun, and the animation it starts then
// tells their own record about its end.

#include <array>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/system/kernel_state.h>
#include <rex/system/xmemory.h>

#include "game/guest.h"
#include "game/split_screen/local_players.h"

REXCVAR_DEFINE_BOOL(cod3_gun_animation_per_player, true, "cod3/Game",
                    "Split screen: each player's gun waits only for its own animations. Off: as on the console, where "
                    "one player's gun can keep another's out of view")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DECLARE(bool, cod3_debug_new_gun);  // new_gun_start_mp.cpp

namespace {

namespace guest = cod3::guest;
using cod3::split_screen::kMostPlayers;
using cod3::split_screen::kNotLocal;
using cod3::split_screen::LocalPlayers;

// The game's note of the animation a gun is running.
struct RunningAnimation {
  static constexpr uint32_t kGamesOwn = 0x825FF9B8;
  static constexpr uint32_t kMethods = 0;
  static constexpr uint32_t kAnimation = 4;
  static constexpr uint32_t kSize = 8;

  static uint32_t In(uint8_t* base, uint32_t record) { return guest::ReadU32(base, record + kAnimation); }
  static void Put(uint8_t* base, uint32_t record, uint32_t animation) {
    guest::WriteU32(base, record + kAnimation, animation);
  }
};

// The records of the players after the first, in the game's memory. They stay until the program ends.
class OwnRecords {
 public:
  // 0: this player uses the game's own record.
  uint32_t Of(uint8_t* base, int player) {
    if (player == kNotLocal || player == 0 || !REXCVAR_GET(cod3_gun_animation_per_player)) return 0;
    if (records_[player] == 0) records_[player] = Make(base);
    return records_[player];
  }

 private:
  // A record like the game's own (the same methods), with nothing running.
  static uint32_t Make(uint8_t* base) {
    const uint32_t record = rex::system::kernel_state()->memory()->SystemHeapAlloc(RunningAnimation::kSize);
    if (record == 0) return 0;
    guest::WriteU32(base, record + RunningAnimation::kMethods,
                    guest::ReadU32(base, RunningAnimation::kGamesOwn + RunningAnimation::kMethods));
    RunningAnimation::Put(base, record, 0);
    return record;
  }

  std::array<uint32_t, kMostPlayers> records_{};
};

// While it lives, the game's record holds the animation of the player the game works for now.
class CurrentPlayersTurn {
 public:
  explicit CurrentPlayersTurn(uint8_t* base) : base_(base), own_record_(Records().Of(base, LocalPlayers(base).Current())) {
    if (own_record_ == 0) return;
    first_players_animation_ = RunningAnimation::In(base_, RunningAnimation::kGamesOwn);
    RunningAnimation::Put(base_, RunningAnimation::kGamesOwn, RunningAnimation::In(base_, own_record_));
  }

  ~CurrentPlayersTurn() {
    if (own_record_ == 0) return;
    RunningAnimation::Put(base_, own_record_, RunningAnimation::In(base_, RunningAnimation::kGamesOwn));
    RunningAnimation::Put(base_, RunningAnimation::kGamesOwn, first_players_animation_);
  }

  CurrentPlayersTurn(const CurrentPlayersTurn&) = delete;
  CurrentPlayersTurn& operator=(const CurrentPlayersTurn&) = delete;

  // The animation just started on this gun model tells the player's own record about its end.
  void TakeOverEndOf(uint32_t gun_model) const {
    if (own_record_ == 0 || gun_model == 0) return;
    const uint32_t skeleton = guest::ReadU32(base_, gun_model + kModelSkeleton);
    const uint32_t newest = skeleton == 0 ? 0 : guest::ReadU32(base_, skeleton + kSkeletonNewestAnimation);
    if (newest == 0 || guest::ReadU32(base_, newest + kToldAboutEnd) != RunningAnimation::kGamesOwn) return;
    guest::WriteU32(base_, newest + kToldAboutEnd, own_record_);
  }

 private:
  static constexpr uint32_t kModelSkeleton = 0x20;
  static constexpr uint32_t kSkeletonNewestAnimation = 0x28;
  static constexpr uint32_t kToldAboutEnd = 0x0C;

  static OwnRecords& Records() {
    static OwnRecords records;
    return records;
  }

  uint8_t* base_;  // the game's memory
  uint32_t own_record_;
  uint32_t first_players_animation_ = 0;
};

// The model of the gun in the hands of the player the game works for now.
uint32_t CurrentPlayersGunModel(uint8_t* base) {
  constexpr uint32_t kFirstGun = 0x82C7A338;  // one for each local player, this far apart:
  constexpr uint32_t kGunSize = 0xC88;
  const int player = LocalPlayers(base).Current();
  return player == kNotLocal ? 0 : guest::ReadU32(base, kFirstGun + kGunSize * player);
}

// For tests: tells when a player's gun has to wait before it can stand idle, and when the wait is over.
class WaitingGunLog {
 public:
  void Note(int player, uint32_t running_animation) {
    if (player == kNotLocal || running_animation == waits_for_[player]) return;
    waits_for_[player] = running_animation;
    if (running_animation == 0) {
      REXLOG_INFO("cod3mp: new gun: player {} may stand idle now", player + 1);
    } else {
      REXLOG_INFO("cod3mp: new gun: player {} waits for the end of animation {:#x}", player + 1, running_animation);
    }
  }

 private:
  std::array<uint32_t, kMostPlayers> waits_for_{};
};

}  // namespace

// 0x82454D08(weapon, gun model, which animation): starts an animation on the gun of the player the game works for now.
REX_EXTERN(__imp__sub_82454D08);
REX_HOOK_RAW(sub_82454D08) {
  const uint32_t gun_model = ctx.r4.u32;
  const CurrentPlayersTurn turn(base);
  __imp__sub_82454D08(ctx, base);
  turn.TakeOverEndOf(gun_model);
}

// 0x82455088: blends the gun between the hip and the eye; the first time it starts the animation of that.
REX_EXTERN(__imp__sub_82455088);
REX_HOOK_RAW(sub_82455088) {
  const CurrentPlayersTurn turn(base);
  __imp__sub_82455088(ctx, base);
  turn.TakeOverEndOf(CurrentPlayersGunModel(base));
}

// 0x8244AEA8(the gun's animations, the player's client data): whether the gun may start to stand idle now.
REX_EXTERN(__imp__sub_8244AEA8);
REX_HOOK_RAW(sub_8244AEA8) {
  const uint32_t animations = ctx.r3.u32;
  const CurrentPlayersTurn turn(base);
  __imp__sub_8244AEA8(ctx, base);
  if (animations == 0 || !REXCVAR_GET(cod3_debug_new_gun)) return;
  static WaitingGunLog log;
  log.Note(LocalPlayers(base).Current(),
           ctx.r3.u32 != 0 ? 0 : RunningAnimation::In(base, RunningAnimation::kGamesOwn));
}
