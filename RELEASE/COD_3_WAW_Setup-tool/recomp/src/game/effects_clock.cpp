// cod3 - smoke, fire, sparks and rain keep the game's time at any frame rate. Campaign and multiplayer.
//
// The effects have a clock of their own, a float with the seconds since the program started. Once per picture the game
// adds the picture's time to it (campaign 0x82430108, multiplayer 0x824481C0) and steps the rain's splashes. Found by
// reading, three faults:
//  1. It adds 0.05 s at most (0x826A13CC, 0x82681E5C). Below 20 frames a second the effects run slower than the game:
//     half speed at 10, a quarter at 5. The effects themselves take steps of up to 0.3 s (0x820FF0D0).
//  2. It is never set back, and a float of some hours has steps of 1 or 2 ms. After 4.5 hours a picture of 1 ms adds
//     either nothing or 2 ms.
//  3. Rain (campaign, The Mace): a picture makes int(seconds x 360) splashes and looks for one new place on the ground.
//     The rest is thrown away: 80 % of the splashes at 144 frames a second, none above 360.
//
// The fix: this class keeps the clock in a double, adds the picture's whole time and hands the game the nearest float.
// The splashes are stepped by whole frames of the console (game/console_frame.h). It reads no timer: the picture's time
// is the game's own.

#include <cmath>
#include <cstdint>
#include <limits>
#include <utility>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>

#include "game/console_frame.h"
#include "game/guest.h"
#include "game/program.h"

REXCVAR_DEFINE_BOOL(cod3_fix_effects_clock, true, "cod3/Video",
                    "Smoke, fire, sparks and rain run at the game's speed at any frame rate. Off: at most 0.05 s per "
                    "drawn picture, as the game does (slower below 20 fps, less rain above 60)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_debug_effects_clock, false, "cod3/Debug",
                    "Log every 10 s how much time the effects got, beside the game's time")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

namespace {

namespace guest = cod3::guest;

// The effects' clock in the game's memory, kept exact here.
class EffectsClock {
 public:
  // The game has just added `game_step` seconds; the picture took `picture`.
  void Advance(uint8_t* base, double game_step, double picture) {
    const float now = guest::ReadF32(base, kPlace);
    const float expected = static_cast<float>(static_cast<double>(written_) + game_step);
    if (now != expected) exact_ = static_cast<double>(now) - game_step;  // the first picture, or the game set it
    exact_ += picture;
    written_ = static_cast<float>(exact_);
    guest::WriteF32(base, kPlace, written_);
  }

  // For the other views of the picture: the game adds its step and takes it off again, which can cost the last bit.
  void Hold(uint8_t* base) const {
    if (!std::isnan(written_)) guest::WriteF32(base, kPlace, written_);
  }

  // The game keeps it alone from here on.
  void Forget() { written_ = std::numeric_limits<float>::quiet_NaN(); }

 private:
  static constexpr uint32_t kPlace = COD3_ADDR(0x82A2ACD8, 0x82BCCA20);

  double exact_ = 0.0;
  float written_ = std::numeric_limits<float>::quiet_NaN();
};

// The splashes of the rain on the ground. Nothing in the multiplayer program ever turns its rain on.
class RainSplashes {
 public:
  static bool Raining([[maybe_unused]] uint8_t* base) {
#if defined(COD3_MP)
    return false;
#else
    return guest::ReadU8(base, 0x82A2ABEA) != 0;
#endif
  }

  void Step(PPCFunc* game_step, PPCContext& ctx, uint8_t* base, double picture) {
    for (int frame = frames_.Take(picture); frame > 0; --frame) {
      ctx.f1.f64 = kConsoleFrame;
      game_step(ctx, base);
      ++steps_;
    }
  }

  int TakeSteps() { return std::exchange(steps_, 0); }

 private:
  // The game's time is a float; 360 times this one is 6 splashes, whole.
  static constexpr double kConsoleFrame = static_cast<float>(1.0 / cod3::console_frame::kPerSecond);

  cod3::console_frame::Frames frames_;
  int steps_ = 0;  // for the log
};

// The part of the game's picture that both belong to.
class EffectsPicture {
 public:
  static EffectsPicture& Get() {
    static EffectsPicture picture;
    return picture;
  }

  // In place of the game's step of the splashes, which follows right after the clock's.
  void Step(PPCFunc* splashes, PPCContext& ctx, uint8_t* base) {
    const double game_step = ctx.f1.f64;
    if (!REXCVAR_GET(cod3_fix_effects_clock)) {
      clock_.Forget();
      Log(base, game_step, game_step);
      splashes(ctx, base);
      return;
    }
    const double picture = game_step > 0.0 ? guest::ReadF32(base, kPictureSeconds) : 0.0;  // a pause gives no step
    if (IsFirstView(base)) {
      clock_.Advance(base, game_step, picture);
      Log(base, game_step, picture);
    } else {
      clock_.Hold(base);
    }
    if (RainSplashes::Raining(base)) {
      rain_.Step(splashes, ctx, base, picture);
    } else {
      splashes(ctx, base);
    }
  }

 private:
  static constexpr uint32_t kPictureSeconds = COD3_ADDR(0x825F4E14, 0x825FEBE0);  // Com_Frame's
  static constexpr double kLineEverySeconds = 10.0;

  static bool IsFirstView([[maybe_unused]] uint8_t* base) {
#if defined(COD3_MP)  // the player the game works for, and the first one on this screen
    return guest::ReadU32(base, 0x82BCBE9C) == guest::ReadU32(base, 0x82BCBEB0);
#else
    return true;
#endif
  }

  void Log(uint8_t* base, double game_step, double given) {
    if (!REXCVAR_GET(cod3_debug_effects_clock)) return;
    ++pictures_;
    given_ += given;
    steps_ += game_step;
    game_ += game_step > 0.0 ? guest::ReadF32(base, kPictureSeconds) : 0.0;
    if (game_ < kLineEverySeconds) return;
    REXLOG_INFO("cod3: effects clock: {} pictures in {:.2f} s of the game, the effects got {:.2f} s ({:.2f} s by the "
                "game's own step), rain steps {}",
                pictures_, game_, given_, steps_, rain_.TakeSteps());
    pictures_ = 0;
    given_ = steps_ = game_ = 0.0;
  }

  EffectsClock clock_;
  RainSplashes rain_;
  int pictures_ = 0;  // for the log, since its last line
  double given_ = 0.0;
  double steps_ = 0.0;
  double game_ = 0.0;
};

}  // namespace

#if defined(COD3_MP)
REX_EXTERN(__imp__sub_82447D28);
REX_HOOK_RAW(sub_82447D28) { EffectsPicture::Get().Step(__imp__sub_82447D28, ctx, base); }
#else
REX_EXTERN(__imp__sub_8242FC80);
REX_HOOK_RAW(sub_8242FC80) { EffectsPicture::Get().Step(__imp__sub_8242FC80, ctx, base); }
#endif
