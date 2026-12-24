// cod3 - fires and lamps that flicker do so at the console's speed at any frame rate. Campaign and multiplayer.
//
// The game keeps a list of its moving lights (muzzle flashes, explosions, fires) and steps it once per drawn picture
// (campaign 0x82423BA8, multiplayer 0x82432B30). A light that flickers rolls a die there: with one chance in three it
// takes a new strength at random. Found by reading: the chance is for a picture, not for a time, so at 144 frames a
// second a fire's light changed 2.4 times as often as on the console, and without a limit it was only noise.
//
// The fix: the game's step runs as it is, and then each flickering light gets the strength it had before or a new one,
// with the chance that belongs to a picture of this length (game/console_frame.h). The strengths themselves, and all
// else the step does (a light's life, its place, fading away), stay the game's.

#include <cstdint>
#include <random>
#include <vector>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>

#include "game/console_frame.h"
#include "game/guest.h"
#include "game/program.h"

REXCVAR_DEFINE_BOOL(cod3_fix_light_flicker, true, "cod3/Video",
                    "The light of fires and lamps flickers at the same speed at any frame rate. Off: a die rolled per "
                    "drawn picture, as the game does (faster above 60 fps)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_debug_light_flicker, false, "cod3/Debug",
                    "Log every 10 s how many lights flicker and how often each changes in a second")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

namespace {

namespace guest = cod3::guest;

// One of the game's moving lights that flickers.
class FlickeringLight {
 public:
  explicit FlickeringLight(uint32_t address, uint8_t* base) : address_(address), base_(base) {}

  static bool Is(uint32_t address, uint8_t* base) { return guest::ReadU8(base, address + kFlickers) != 0; }

  uint32_t Address() const { return address_; }
  float Strength() const { return guest::ReadF32(base_, address_ + kStrength); }

  // The light shows its own color times its strength.
  void SetStrength(float strength) {
    guest::WriteF32(base_, address_ + kStrength, strength);
    for (uint32_t channel = 0; channel < 3; ++channel) {
      const float own = guest::ReadF32(base_, address_ + kOwnColor + 4 * channel);
      guest::WriteF32(base_, address_ + kShownColor + 4 * channel, own * strength);
    }
  }

 private:
  static constexpr uint32_t kShownColor = 0x20;  // three floats
  static constexpr uint32_t kFlickers = 0x3C;    // a byte
  static constexpr uint32_t kOwnColor = 0x40;    // three floats
  static constexpr uint32_t kStrength = 0x50;

  uint32_t address_;
  uint8_t* base_;
};

// The game's list of moving lights.
class LightList {
 public:
  LightList([[maybe_unused]] uint32_t holder, uint8_t* base) : base_(base) {
#if defined(COD3_MP)  // one list for the program
    first_ = guest::ReadU32(base, 0x82C87D14);
    count_place_ = 0x82C87D1C;
#else  // the step is told which object holds the list
    first_ = holder + 0x414;
    count_place_ = holder + 0x614;
#endif
  }

  // The lights on it at this moment that flicker.
  std::vector<FlickeringLight> Flickering() const {
    std::vector<FlickeringLight> lights;
    const uint32_t count = guest::ReadU32(base_, count_place_);
    for (uint32_t i = 0; i < count; ++i) {
      const uint32_t light = guest::ReadU32(base_, first_ + 4 * i);
      if (light != 0 && FlickeringLight::Is(light, base_)) lights.emplace_back(light, base_);
    }
    return lights;
  }

 private:
  uint8_t* base_;
  uint32_t first_;        // the lights' addresses, one word each
  uint32_t count_place_;  // how many there are
};

// Rolls the die for a picture's length instead of for a picture.
class FlickerSpeed {
 public:
  static FlickerSpeed& Get() {
    static FlickerSpeed speed;
    return speed;
  }

  void Step(PPCFunc* game_step, PPCContext& ctx, uint8_t* base) {
    const LightList list(ctx.r3.u32, base);
    const double picture_ms = ctx.f1.f64;  // the game's time since the picture before
    before_.clear();
    for (const FlickeringLight& light : list.Flickering()) before_.push_back({light.Address(), light.Strength()});
    game_step(ctx, base);

    const bool fix = REXCVAR_GET(cod3_fix_light_flicker);
    const double chance = cod3::console_frame::ShareOf(kConsoleChance, picture_ms);
    for (FlickeringLight& light : list.Flickering()) {
      const float* before = StrengthBefore(light.Address());
      if (!before) continue;  // new in this picture
      if (fix) light.SetStrength(Roll() < chance ? NewStrength(base) : *before);
      if (light.Strength() != *before) ++changes_;
    }
    if (REXCVAR_GET(cod3_debug_light_flicker)) Log(picture_ms);
  }

 private:
  struct Before {
    uint32_t light;
    float strength;
  };

  static constexpr double kConsoleChance = 1.0 / 3.0;  // for a picture of the console
  static constexpr double kLineEveryMs = 10'000.0;

  double Roll() { return std::uniform_real_distribution<double>(0.0, 1.0)(random_); }

  // The game's own range: its lowest strength plus up to 0.4 (32767 steps of 1.2207e-05).
  float NewStrength(uint8_t* base) {
    const double lowest = guest::ReadF32(base, COD3_ADDR(0x826A2760, 0x82680F88));
    const int step = std::uniform_int_distribution<int>(0, 32767)(random_);
    return static_cast<float>(step * 1.220703143189894e-05 + lowest);
  }

  const float* StrengthBefore(uint32_t light) const {
    for (const Before& before : before_) {
      if (before.light == light) return &before.strength;
    }
    return nullptr;
  }

  void Log(double picture_ms) {
    if (before_.empty()) return;
    light_seconds_ += static_cast<double>(before_.size()) * picture_ms / 1000.0;
    logged_ms_ += picture_ms;
    ++pictures_;
    if (logged_ms_ < kLineEveryMs) return;
    REXLOG_INFO("cod3: flickering lights: {} now, each changed {:.1f} times a second in {:.1f} s of {} pictures",
                before_.size(), light_seconds_ > 0.0 ? static_cast<double>(changes_) / light_seconds_ : 0.0,
                logged_ms_ / 1000.0, pictures_);
    light_seconds_ = logged_ms_ = 0.0;
    changes_ = pictures_ = 0;
  }

  std::minstd_rand random_{20261222};
  std::vector<Before> before_;  // the flickering lights before the game's step
  uint32_t changes_ = 0;        // for the log, since its last line
  uint32_t pictures_ = 0;
  double light_seconds_ = 0.0;
  double logged_ms_ = 0.0;
};

}  // namespace

#if defined(COD3_MP)
REX_EXTERN(__imp__sub_82432B30);
REX_HOOK_RAW(sub_82432B30) { FlickerSpeed::Get().Step(__imp__sub_82432B30, ctx, base); }
#else
REX_EXTERN(__imp__sub_82423BA8);
REX_HOOK_RAW(sub_82423BA8) { FlickerSpeed::Get().Step(__imp__sub_82423BA8, ctx, base); }
#endif
