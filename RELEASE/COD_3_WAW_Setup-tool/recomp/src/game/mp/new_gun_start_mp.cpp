// cod3mp - a new first-person gun starts its animation.
//
// The game keeps a model of the gun in each local player's hands, and beside it the last animation it started on that
// gun ("last started"). It starts an animation only when the player's weapon animation differs from "last started"
// (CG_WeaponRunXModelAnims, 0x8245A3F8). When the player gets another weapon, 0x824664B0 throws the model away and makes
// a new one, but it leaves "last started" as it was. The new model has started nothing, so "last started" is wrong for it.
//
// Usually nobody sees that, because raising the gun starts an animation at once. A player joins with the animation "idle"
// (0), raising the gun makes it "raise" with a changed bit (0x20A), and the end of the raise makes it "idle" again (0). If
// one picture takes longer than the raise, as while a level still loads, the game never draws the raise: it finds "idle",
// remembers "idle" from before and starts nothing. The gun then stands in the pose its model was built in, beside the
// camera, until the player fires, aims or reloads. More players on one screen make the first pictures longer.
//
// The fix: a new gun model has no animation yet, so "last started" becomes the game's own word for "none" (0xFFFFFFFF, the
// value 0x8246A600 writes while the hands do something else). The game then starts the right animation by itself, in the
// same picture, unless it waits for another player's gun: running_gun_animation_mp.cpp ends that.

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>

#include "game/guest.h"
#include "game/split_screen/local_players.h"

REXCVAR_DEFINE_BOOL(cod3_new_gun_starts_animation, true, "cod3/Game",
                    "A new first-person gun starts its animation at once, so it never stays out of view. Off: as on the "
                    "console, where it can stay out of view until the player fires or aims")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_debug_new_gun, false, "cod3",
                    "Log each new first-person gun and whether the console would have left it without an animation (tests)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

namespace {

namespace guest = cod3::guest;

// What the game keeps about the gun in one local player's hands.
class FirstPersonGun {
 public:
  FirstPersonGun(uint8_t* base, int player) : base_(base), record_(kFirstRecord + kRecordSize * player), player_(player) {}

  // Whether the game is about to make a new model for `weapon` (the same question as 0x824664B0 asks).
  bool NeedsNewModel(uint32_t weapon) const { return Model() == 0 || Weapon() != weapon; }

  // Whether the model is there and is this weapon's.
  bool Holds(uint32_t weapon) const { return !NeedsNewModel(weapon); }

  // The game would start nothing on this gun: the player's animation is the one it remembers.
  bool WouldStandStill() const { return PlayersAnimation() == LastStarted(); }

  void ForgetLastStarted() { guest::WriteU32(base_, record_ + kLastStarted, kNoAnimation); }

  uint32_t LastStarted() const { return guest::ReadU32(base_, record_ + kLastStarted); }

  // The weapon animation the game's rules have set for the player (playerState weapAnim).
  uint32_t PlayersAnimation() const {
    const uint32_t soldier = cod3::split_screen::LocalPlayers(base_).SoldierOf(player_);
    const uint32_t state = soldier == 0 ? 0 : guest::ReadU32(base_, soldier + kSoldierState);
    return state == 0 ? kNoAnimation : guest::ReadU32(base_, state + kWeaponAnimation);
  }

 private:
  static constexpr uint32_t kFirstRecord = 0x82C7A338;  // one record for each local player, this far apart:
  static constexpr uint32_t kRecordSize = 0xC88;
  static constexpr uint32_t kModel = 0;
  static constexpr uint32_t kWeapon = 4;
  static constexpr uint32_t kLastStarted = 8;
  static constexpr uint32_t kNoAnimation = 0xFFFFFFFF;
  static constexpr uint32_t kSoldierState = 0x200;  // soldier -> playerState
  static constexpr uint32_t kWeaponAnimation = 0x520;

  uint32_t Model() const { return guest::ReadU32(base_, record_ + kModel); }
  uint32_t Weapon() const { return guest::ReadU32(base_, record_ + kWeapon); }

  uint8_t* base_;  // the game's memory
  uint32_t record_;
  int player_;
};

}  // namespace

// 0x824664B0(player, weapon): gives the local player the game works for now a model of `weapon`, if they don't have it.
REX_EXTERN(__imp__sub_824664B0);
REX_HOOK_RAW(sub_824664B0) {
  const int player = cod3::split_screen::LocalPlayers(base).Current();
  const uint32_t weapon = ctx.r4.u32;
  if (player == cod3::split_screen::kNotLocal) return __imp__sub_824664B0(ctx, base);

  FirstPersonGun gun(base, player);
  const bool needs_new_model = gun.NeedsNewModel(weapon);
  __imp__sub_824664B0(ctx, base);
  if (!needs_new_model || !gun.Holds(weapon)) return;  // kept its model, or none could be made

  if (REXCVAR_GET(cod3_debug_new_gun)) {
    REXLOG_INFO("cod3mp: new gun: player {} weapon {}: animation {:#x}, last started {:#x}: {}", player + 1, weapon,
                gun.PlayersAnimation(), gun.LastStarted(),
                gun.WouldStandStill() ? "would stand still on the console" : "starts by itself");
  }
  if (REXCVAR_GET(cod3_new_gun_starts_animation)) gun.ForgetLastStarted();
}
