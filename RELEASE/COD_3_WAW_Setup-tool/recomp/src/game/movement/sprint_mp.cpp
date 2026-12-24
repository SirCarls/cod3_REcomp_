// cod3mp - each split-screen player's sprint button: Hold, or Tap or hold (sprint_choice.h, tap_sprint.h).
//
// The multiplayer program has sprint of its own: +sprint, and +sprintbreath (the controller's L3 and the keyboard's
// Shift), which holds the breath behind a scope and sprints otherwise. Both press kbutton 15, and that stays the
// game's: these hooks run its own code first and only add what a short tap leaves behind.
//
// Whose button it is: the game keeps one set of kbuttons per local client (696 bytes each) and copies the client's
// set in around its pad poll and its frame, with the client in client_active_index; the keyboard's keys do the same for
// their player (keybinds/binds.cpp PlayerButtons). So the active client at each hook is the player who pressed.

#include "game/movement/sprint_mp.h"

#include <array>
#include <cstdint>

#include <rex/hook.h>

#include "game/guest.h"
#include "game/movement/program_mp.h"
#include "game/movement/sprint_log.h"
#include "game/movement/tap_sprint.h"

namespace {

namespace mv = cod3::movement;
namespace g = cod3::guest;
constexpr const mv::Program& P = mv::kMultiplayer;
constexpr uint32_t kEntityClient = 512;  // gentity_t -> gclient_t*, which starts with the playerState

// Multiplayer: gives each split-screen player a sprint button of their own.
class SplitScreenSprint {
 public:
  static SplitScreenSprint& Get() {  // the game's thread only
    static SplitScreenSprint sprint;
    return sprint;
  }

  // The game's own code pressed or released a button for `key`; `was_sprint` is whether the key held sprint before.
  void Pressed(PPCContext& ctx, uint8_t* base, int key, int time) {
    if (mv::TapSprint* tap = ActiveTap(base); tap && HoldsSprint(base, key)) tap->ButtonDown(ctx, base, time);
  }
  void Released(PPCContext& ctx, uint8_t* base, bool was_sprint, int time) {
    if (mv::TapSprint* tap = ActiveTap(base); tap && was_sprint) tap->ButtonUp(ctx, base, time);
  }

  // The game finished a usercmd of the active client.
  void Finished(PPCContext& ctx, uint8_t* base, uint32_t cmd) {
    mv::TapSprint* tap = ActiveTap(base);
    if (!tap || !ValidGuest(cmd)) return;
    tap->StartsAfresh(ctx, base, cmd);
    tap->Finish(ctx, base, cmd, ViewOf(base, ActiveClient(base)), /*sprint_allowed=*/true, log_);
  }

  // Whether `key` is one of the two holders of the active client's sprint button.
  static bool HoldsSprint(uint8_t* base, int key) {
    const uint32_t holders = P.kbuttons + mv::kKbuttonSize * mv::kSprintKbutton;
    return g::ReadS32(base, holders) == key || g::ReadS32(base, holders + 4) == key;
  }

 private:
  static bool ValidGuest(uint32_t p) { return p >= 0x10000 && (p & 3) == 0; }
  static uint32_t ActiveClient(uint8_t* base) { return g::ReadU32(base, P.client_active_index); }

  mv::TapSprint* ActiveTap(uint8_t* base) {
    const uint32_t client = ActiveClient(base);
    return client < taps_.size() ? &taps_[client] : nullptr;
  }

  // The player's own playerState (each console runs its own players' movement, a joined one too).
  static mv::PlayerView ViewOf(uint8_t* base, uint32_t client) {
    mv::PlayerView view;
    const uint32_t table = g::ReadU32(base, mv::mp_fn::kLocalEntities);
    const uint32_t entity = ValidGuest(table) ? g::ReadU32(base, table + 4 * (client + 1)) : 0;
    const uint32_t ps = ValidGuest(entity) ? g::ReadU32(base, entity + kEntityClient) : 0;
    if (!ValidGuest(ps)) return view;
    view.valid = true;
    view.pm_flags = g::ReadU32(base, ps + P.ps.pm_flags);
    view.pm_type = g::ReadS32(base, ps + P.ps.pm_type);
    view.flags2 = g::ReadU32(base, ps + P.ps.flags2);
    return view;
  }

  std::array<mv::TapSprint, 4> taps_{mv::TapSprint{0, P}, mv::TapSprint{1, P}, mv::TapSprint{2, P},
                                     mv::TapSprint{3, P}};
  mv::SprintLog log_;  // cod3_debug_sprint
};

// Runs the game's own handler, then tells the player's tap.
template <typename Original>
void Down(PPCContext& ctx, uint8_t* base, Original original) {
  const int key = static_cast<int32_t>(ctx.r3.u32), time = static_cast<int32_t>(ctx.r4.u32);
  original(ctx, base);
  SplitScreenSprint::Get().Pressed(ctx, base, key, time);
}
template <typename Original>
void Up(PPCContext& ctx, uint8_t* base, Original original) {
  const int key = static_cast<int32_t>(ctx.r3.u32), time = static_cast<int32_t>(ctx.r4.u32);
  const bool was_sprint = SplitScreenSprint::HoldsSprint(base, key);
  original(ctx, base);
  SplitScreenSprint::Get().Released(ctx, base, was_sprint, time);
}

}  // namespace

REX_EXTERN(__imp__IN_SprintDown);
REX_HOOK_RAW(IN_SprintDown) { Down(ctx, base, __imp__IN_SprintDown); }
REX_EXTERN(__imp__IN_SprintUp);
REX_HOOK_RAW(IN_SprintUp) { Up(ctx, base, __imp__IN_SprintUp); }
REX_EXTERN(__imp__IN_SprintbreathDown);
REX_HOOK_RAW(IN_SprintbreathDown) { Down(ctx, base, __imp__IN_SprintbreathDown); }
REX_EXTERN(__imp__IN_SprintbreathUp);
REX_HOOK_RAW(IN_SprintbreathUp) { Up(ctx, base, __imp__IN_SprintbreathUp); }

namespace cod3::movement {

void FinishSprint(PPCContext& ctx, uint8_t* base, uint32_t cmd) { SplitScreenSprint::Get().Finished(ctx, base, cmd); }

}  // namespace cod3::movement
