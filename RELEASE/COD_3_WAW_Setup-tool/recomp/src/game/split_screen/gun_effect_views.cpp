// cod3mp - who sees a gun's flash and smoke in split screen (see gun_effect_views.h).
//
// Read in the game (cod3mp): 0x8246A228 fires a weapon and sends a weapon event, whose kind says "the shooter's own
// gun" when the shooter is any player on this screen, else "a gun in the world". 0x82555160 looks the event up in the
// effects' database and 0x82554BA0 makes what it finds: a sound, particles, a shake, a light. A particle effect starts
// in 0x82552BE8, on the gun in front of the camera only when the shooter is the player the game works for then. Its
// running half joins one list that every view draws (0x824305D8).

#include "game/split_screen/gun_effect_views.h"

#include <bit>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>

#include "game/build_address.h"
#include "game/guest.h"
#include "game/split_screen/full_detail.h"
#include "game/split_screen/working_for.h"

#if defined(COD3_MP)  // only the multiplayer program has these functions and addresses

REXCVAR_DEFINE_BOOL(cod3_debug_split_screen_guns, false, "cod3/Debug",
                    "Log each split-screen shot whose flash is made for the shooter's view and for the others'")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REX_EXTERN(__imp__sub_82555160);
REX_EXTERN(__imp__AbstractEffectParticle__ctor);
REX_EXTERN(__imp__AbstractEffectParticle__vfunc_1);
REX_EXTERN(__imp__sub_820FC070);

namespace cod3::split_screen {
namespace {

// A weapon event.
constexpr uint32_t kEventKind = 0x124;
constexpr uint32_t kOwnGunKind = 1;
constexpr uint32_t kWorldGunKind = 2;
constexpr uint32_t kEventShooter = 0x1F0;  // a handle

constexpr uint32_t kGunRiddenBySoldier = 0x384;  // a soldier: -> the vehicle or mounted gun they fire

// A particle effect.
constexpr uint32_t kParticleFlags = 0x2E;
constexpr uint16_t kParticleStarted = 0x2;
constexpr uint32_t kParticleRunning = 0x30;  // -> its running half, in the list every view draws

// The running half's flags. The game uses the lowest six bits and clears them all when it hands one out.
constexpr uint32_t kRunningFlags = 0x32;
constexpr uint32_t kHiddenFromShift = 8;  // from this bit on: one bit for each player whose view leaves it out
constexpr uint32_t kHiddenFromMask = (1u << kMostPlayers) - 1;

constexpr uint32_t kDrawnFromList = A(0x82430694);  // 0x824305D8's call for each running effect returns here

constexpr size_t kMostWaiting = 512;  // more than the game can hold: then something was never told of
constexpr uint32_t kShotsLogged = 200;

bool IsPlace(uint32_t address) { return address >= 0x10000 && (address & 3) == 0; }

// The players this gun belongs to: the soldier who fires it, or everybody riding the vehicle it is on. The game asks
// the same question in 0x8246A228.
PlayerSet OwnersOf(uint32_t shooter, uint8_t* base) {
  const LocalPlayers players(base);
  PlayerSet owners;
  for (int player = 0; player < kMostPlayers; ++player) {
    if (!players.Plays(player)) continue;
    const uint32_t soldier = players.SoldierOf(player);
    if (!IsPlace(soldier)) continue;
    const uint32_t ridden = guest::ReadU32(base, soldier + kGunRiddenBySoldier);
    if (soldier == shooter || (IsPlace(ridden) && guest::ReadU32(base, ridden) == shooter)) owners.Add(player);
  }
  return owners;
}

PlayerSet EverybodyBut(const PlayerSet& left_out, uint8_t* base) {
  const LocalPlayers players(base);
  PlayerSet rest;
  for (int player = 0; player < kMostPlayers; ++player) {
    if (players.Plays(player) && !left_out.Has(player)) rest.Add(player);
  }
  return rest;
}

}  // namespace

int PlayerSet::First() const { return Empty() ? kNotLocal : std::countr_zero(bits_); }

PlayerSet PlayerSet::FromBits(uint32_t bits) {
  PlayerSet set;
  set.bits_ = bits;
  return set;
}

GunEffectViews& GunEffectViews::Shared() {
  static GunEffectViews views;
  return views;
}

void GunEffectViews::MakeEffects(PPCContext& ctx, uint8_t* base) {
  const uint32_t maker = ctx.r3.u32, event = ctx.r4.u32, sound_holder = ctx.r5.u32;
  const bool own_gun = guest::ReadU32(base, event + kEventKind) == kOwnGunKind;
  if (!own_gun || !FullDetail::Restores(base)) {
    __imp__sub_82555160(ctx, base);
    return;
  }
  const uint32_t shooter = LocalPlayers(base).EntityOf(guest::ReadU32(base, event + kEventShooter));
  const PlayerSet owners = OwnersOf(shooter, base);
  const PlayerSet others = EverybodyBut(owners, base);
  if (owners.Empty()) {  // the shooter left between the shot and its effects
    __imp__sub_82555160(ctx, base);
    return;
  }

  look_ = Look{owners.First(), others};
  LogShot(*look_, shooter, base);
  __imp__sub_82555160(ctx, base);
  look_.reset();
  if (!others.Empty()) MakeWorldEffects(ctx, base, maker, event, sound_holder, Look{others.First(), owners});
}

// The set for the gun in the soldier's hands: the same event once more, as if the shooter were not on this screen.
void GunEffectViews::MakeWorldEffects(PPCContext& ctx, uint8_t* base, uint32_t maker, uint32_t event,
                                      uint32_t sound_holder, const Look& look) {
  guest::WriteU32(base, event + kEventKind, kWorldGunKind);
  look_ = look;
  picture_only_ = true;
  guest::Call call(ctx, base);  // registers of its own: the game goes on with the first set's result
  call.ctx().r3.u64 = maker;
  call.ctx().r4.u64 = event;
  call.ctx().r5.u64 = sound_holder;
  __imp__sub_82555160(call.ctx(), base);
  picture_only_ = false;
  look_.reset();
  guest::WriteU32(base, event + kEventKind, kOwnGunKind);
}

void GunEffectViews::ParticleMade(uint32_t particle) {
  waiting_.erase(particle);  // an earlier effect at this place that never started
  if (!look_) return;
  if (waiting_.size() >= kMostWaiting) waiting_.clear();
  waiting_.emplace(particle, *look_);
}

void GunEffectViews::StartParticle(PPCContext& ctx, uint8_t* base) {
  const uint32_t particle = ctx.r3.u32;
  const auto found = waiting_.find(particle);
  if (found == waiting_.end()) {
    __imp__AbstractEffectParticle__vfunc_1(ctx, base);
    return;
  }
  const Look look = found->second;
  {
    const WorkingFor camera(look.camera_of, base);
    __imp__AbstractEffectParticle__vfunc_1(ctx, base);
  }
  if ((guest::ReadU16(base, particle + kParticleFlags) & kParticleStarted) == 0) return;  // its time hasn't come
  waiting_.erase(particle);
  const uint32_t running = guest::ReadU32(base, particle + kParticleRunning);
  if (!IsPlace(running)) return;
  const uint16_t flags = guest::ReadU16(base, running + kRunningFlags);
  guest::WriteU16(base, running + kRunningFlags,
                  static_cast<uint16_t>(flags | look.hidden_from.Bits() << kHiddenFromShift));
  ++started_;
}

bool GunEffectViews::ViewShows(uint32_t running, uint8_t* base) {
  const uint32_t hidden_from = guest::ReadU16(base, running + kRunningFlags) >> kHiddenFromShift & kHiddenFromMask;
  return hidden_from == 0 || !PlayerSet::FromBits(hidden_from).Has(LocalPlayers(base).Current());
}

void GunEffectViews::LogShot(const Look& own, uint32_t shooter, uint8_t* base) {
  if (!REXCVAR_GET(cod3_debug_split_screen_guns) || ++shots_ > kShotsLogged) return;
  REXLOG_INFO("cod3: split screen guns: shot {} by player {} ({:08X}) while the game works for player {}; hidden from "
              "the players {:04b}; particle effects started before it: {}",
              shots_, own.camera_of + 1, shooter, LocalPlayers(base).Current() + 1, own.hidden_from.Bits(), started_);
}

}  // namespace cod3::split_screen

using cod3::split_screen::GunEffectViews;

// Makes everything a weapon event asks for.
REX_HOOK_RAW(sub_82555160) { GunEffectViews::Shared().MakeEffects(ctx, base); }

// Makes one particle effect, and starts it at once when it has no delay.
REX_HOOK_RAW(AbstractEffectParticle__ctor) {
  GunEffectViews::Shared().ParticleMade(ctx.r3.u32);
  __imp__AbstractEffectParticle__ctor(ctx, base);
}

// Starts a particle effect once its delay is over; asked again and again until then.
REX_HOOK_RAW(AbstractEffectParticle__vfunc_1) { GunEffectViews::Shared().StartParticle(ctx, base); }

// Draws one running effect. In the walk through the list for a view, r31 is at the effect's place in the list.
REX_HOOK_RAW(sub_820FC070) {
  if (static_cast<uint32_t>(ctx.lr) == cod3::split_screen::kDrawnFromList &&
      !GunEffectViews::ViewShows(cod3::guest::ReadU32(base, ctx.r31.u32), base)) {
    return;
  }
  __imp__sub_820FC070(ctx, base);
}

// 0x82554C80 (r31: the sound to make) and 0x82554F74 (r6: the shake to make), mp/config/codmp.toml: true jumps over the
// sound, and over the shake and the light, for the set of effects of which only the picture is wanted.
bool Cod3MpSkipSecondShotSound(PPCRegister& sound) {
  (void)sound;
  return GunEffectViews::Shared().PictureOnly();
}
bool Cod3MpSkipSecondShotShake(PPCRegister& shake) {
  (void)shake;
  return GunEffectViews::Shared().PictureOnly();
}

#endif  // COD3_MP
