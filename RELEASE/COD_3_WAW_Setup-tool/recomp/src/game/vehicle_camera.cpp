// cod3 - the camera of a player in a vehicle settles at the console's speed at any frame rate, and each player on the
// screen has their own. Campaign and multiplayer.
//
// While a player sits in a vehicle, the game eases the camera's height towards the height that kind of vehicle asks
// for: each picture it goes a fixed share of the way (campaign 0x82445440, multiplayer 0x8245F400; the share stands in
// the settings of the vehicle's kind). Found by reading, two faults:
//
//   - The share is for a picture, not for a time. At 144 frames a second the camera settled 2.4 times as fast as on
//     the console, and at 20 it took three times as long.
//   - There is one height for the whole program. With split screen every view of a player in a vehicle moved that one
//     height a step on, towards its own vehicle's.
//
// The fix: while the game's function runs, the settings hold the share for a picture of this length
// (game/console_frame.h), and the height is the player's own (split_screen/own_value.h). The function itself, the
// height it aims for and the first jump to it stay the game's.
//
// The driver's view turns the same way (campaign 0x8244F8E0, multiplayer 0x824665B0): each picture it goes 15 times
// the picture's seconds of the way towards the direction it should have (campaign 0x82526A70, multiplayer 0x82547820).
// That is a quarter of the way at 60 frames a second, but three times the way at 5: the view shot past its aim by
// twice the distance and further with every picture, and after getting out the player looked at the sky. The console
// never gives a campaign frame more than 100 ms, where the error still shrinks. Seen in a log of a ride at 5 frames a
// second (12-22): 1.3, -1.5, 6.9, -9.9, 23.7, -43.5, 91.0 degrees. Here the turn gets the share that the console's
// frames of the same time add up to, which never passes the aim.

#include <algorithm>
#include <cmath>
#include <cstdint>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>

#include "game/console_frame.h"
#include "game/guest.h"
#include "game/program.h"
#include "game/split_screen/local_players.h"
#include "game/split_screen/own_value.h"
#include "game/view_time.h"

REXCVAR_DEFINE_BOOL(cod3_fix_vehicle_camera_speed, true, "cod3/Video",
                    "The camera of a player in a vehicle settles at the same speed at any frame rate. Off: a fixed "
                    "share of the way per drawn picture, as the game does (faster above 60 fps, slower below)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_BOOL(cod3_fix_vehicle_camera_turn, true, "cod3/Video",
                    "The view of a driver turns towards its aim at the same speed at any frame rate. Off: as the game "
                    "does, which passes the aim below 15 fps and swings wildly below 7.5")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_BOOL(cod3_debug_vehicle_camera_turn, false, "cod3/Debug",
                    "Debug: a line for every second of driving with how far the view's pitch was from its aim, and in "
                    "how many pictures the turn went past it")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

namespace {

namespace guest = cod3::guest;

constexpr uint32_t kVehicleKinds = COD3_ADDR(0x829B1950, 0x82B2DC90);  // a list: each kind's settings
constexpr uint32_t kEntityVehicle = COD3_ADDR(0x21C, 0x20C);           // a vehicle in the world: its record
constexpr uint32_t kVehicleKind = 0x178;                               // the record: which kind it is (16 bits)
constexpr uint32_t kKindShare = COD3_ADDR(0x1AC, 0x1BC);               // the settings: the share per picture

// Holds, while it lives, the share for a picture of this length in the settings of a vehicle's kind.
class ShareForThisPicture {
 public:
  ShareForThisPicture(uint32_t vehicle_entity, uint8_t* base) : base_(base) {
    const uint32_t vehicle = guest::ReadU32(base, vehicle_entity + kEntityVehicle);
    const uint32_t kind = guest::ReadU16(base, vehicle + kVehicleKind);
    place_ = guest::ReadU32(base, kVehicleKinds + 4 * kind) + kKindShare;
    console_share_ = guest::ReadF32(base, place_);
    const double share = cod3::console_frame::ShareOf(console_share_, cod3::ViewTime(base).FrameMs());
    guest::WriteF32(base, place_, static_cast<float>(share));
  }
  ~ShareForThisPicture() { guest::WriteF32(base_, place_, console_share_); }

  ShareForThisPicture(const ShareForThisPicture&) = delete;
  ShareForThisPicture& operator=(const ShareForThisPicture&) = delete;

 private:
  uint8_t* base_;
  uint32_t place_;
  float console_share_;
};

constexpr uint32_t kFrameSeconds = COD3_ADDR(0x825F4E14, 0x825FEBE0);  // how long the client game's frame is

// How far a driver's view turns towards its aim in this picture. The game asks for its speed times the frame's seconds,
// which may be more than the whole way.
class TurnShare {
 public:
  TurnShare(double asked, double frame_seconds) : asked_(asked), frame_seconds_(frame_seconds) {}

  double ForAnyFrameRate() const {
    if (!(asked_ > 0.0) || !(frame_seconds_ > 0.0)) return asked_;
    const double speed = asked_ / frame_seconds_;  // the game's own, a second
    return cod3::console_frame::ShareOf(speed / cod3::console_frame::kPerSecond, frame_seconds_ * 1000.0);
  }

 private:
  double asked_;
  double frame_seconds_;
};

// Sums up a second of the driver's view for the log: how far its pitch was from its aim, and how often it went past it.
class TurnLog {
 public:
  void Add(double off_before, double off_after, double frame_seconds) {
    pictures_ += 1;
    if (off_before * off_after < 0.0 && std::abs(off_after) > kSeenDegrees) passed_ += 1;
    furthest_ = std::max(furthest_, std::abs(off_after));
    seconds_ += frame_seconds;
    if (seconds_ < 1.0) return;
    REXLOG_INFO("cod3: vehicle camera turn: {} pictures in {:.2f} s, at most {:.2f} degrees off its aim, now {:.2f}, "
                "went past it in {}", pictures_, seconds_, furthest_, off_after, passed_);
    *this = TurnLog();
  }

 private:
  static constexpr double kSeenDegrees = 0.01;  // less is rounding
  int pictures_ = 0;
  int passed_ = 0;
  double furthest_ = 0.0;
  double seconds_ = 0.0;
};

// The camera's height, and the game's marks for "there is a height already" (0: the next one is taken at once).
cod3::split_screen::OwnValue& CameraHeight() {
  static cod3::split_screen::OwnValue height(
      "vehicle camera", {{COD3_ADDR(0x82AB52F4, 0x82CA1B14), 0}, {COD3_ADDR(0x82AB52FC, 0x82CA1B1C), 0}});
  return height;
}

void PlaceCamera(PPCFunc* game_function, PPCContext& ctx, uint8_t* base) {
  const int player = cod3::split_screen::LocalPlayers(base).Current();
  if (REXCVAR_GET(cod3_fix_vehicle_camera_speed)) {
    const ShareForThisPicture share(ctx.r4.u32, base);  // r4: the vehicle
    CameraHeight().RunFor(player, game_function, ctx, base);
  } else {
    CameraHeight().RunFor(player, game_function, ctx, base);
  }
}

// f1: the share of the way; r3: the view, r4: the last picture's, r5: the aim. Only the driver's view calls it.
void TurnCamera(PPCFunc* game_function, PPCContext& ctx, uint8_t* base) {
  const uint32_t view = ctx.r3.u32, aim = ctx.r5.u32;  // three angles each, the pitch first
  const double frame_seconds = guest::ReadF32(base, kFrameSeconds);
  const double off_before = guest::ReadF32(base, aim) - guest::ReadF32(base, ctx.r4.u32);
  if (REXCVAR_GET(cod3_fix_vehicle_camera_turn)) {
    ctx.f1.f64 = static_cast<float>(TurnShare(ctx.f1.f64, frame_seconds).ForAnyFrameRate());
  }
  game_function(ctx, base);
  if (REXCVAR_GET(cod3_debug_vehicle_camera_turn)) {
    static TurnLog log;
    log.Add(off_before, guest::ReadF32(base, aim) - guest::ReadF32(base, view), frame_seconds);
  }
}

}  // namespace

#if defined(COD3_MP)
REX_EXTERN(__imp__sub_8245F400);
REX_HOOK_RAW(sub_8245F400) { PlaceCamera(__imp__sub_8245F400, ctx, base); }
REX_EXTERN(__imp__sub_82547820);
REX_HOOK_RAW(sub_82547820) { TurnCamera(__imp__sub_82547820, ctx, base); }
#else
REX_EXTERN(__imp__sub_82445440);
REX_HOOK_RAW(sub_82445440) { PlaceCamera(__imp__sub_82445440, ctx, base); }
REX_EXTERN(__imp__sub_82526A70);
REX_HOOK_RAW(sub_82526A70) { TurnCamera(__imp__sub_82526A70, ctx, base); }
#endif
