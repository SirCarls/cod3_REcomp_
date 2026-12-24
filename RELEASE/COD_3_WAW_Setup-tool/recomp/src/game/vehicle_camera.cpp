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

#include <cstdint>

#include <rex/cvar.h>
#include <rex/hook.h>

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

}  // namespace

#if defined(COD3_MP)
REX_EXTERN(__imp__sub_8245F400);
REX_HOOK_RAW(sub_8245F400) { PlaceCamera(__imp__sub_8245F400, ctx, base); }
#else
REX_EXTERN(__imp__sub_82445440);
REX_HOOK_RAW(sub_82445440) { PlaceCamera(__imp__sub_82445440, ctx, base); }
#endif
