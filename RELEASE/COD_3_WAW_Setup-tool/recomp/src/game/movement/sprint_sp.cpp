// cod3 (campaign) - the player's sprint button: Hold, or Tap or hold (sprint_choice.h, tap_sprint.h).
//
// The retail campaign has the commands (+sprint, +sprintbreath) and the button (kbutton 15 -> usercmd bit 2), but the
// commands' code is empty. The hooks here fill it in, as the multiplayer program has it (sprint_mp.cpp has that one):
//   IN_SprintDown/Up              sprint
//   IN_SprintbreathDown/Up        World at War's Shift: hold breath while aiming, sprint otherwise
//   IN_BinocularsDown/Up          the pad's L3 (layouts A, B and D): sprint while the stick pushes forward
//   CL_FinishMove                 when a tap's sprint ends, once per usercmd
// (the keyboard's own keys call +sprintbreath, +sprint and +binoculars directly: game/keybinds/binds.h)

#include "game/movement/sprint_sp.h"

#include <cstdint>

#include <rex/hook.h>
#include <rex/logging.h>

#include "game/guest.h"
#include "game/movement/program_current.h"
#include "game/movement/rules.h"
#include "game/movement/settings.h"
#include "game/movement/sprint_input.h"
#include "game/movement/sprint_log.h"
#include "game/movement/tap_sprint.h"

namespace {

namespace mv = cod3::movement;
namespace g = cod3::guest;
constexpr const mv::Program& P = mv::kProgram;

// The campaign: the one player's sprint button.
class CampaignSprint {
 public:
  static CampaignSprint& Get() {  // the game's thread only
    static CampaignSprint sprint;
    return sprint;
  }

  void NotePlayer(uint8_t* base, uint32_t ps) {
    view_.valid = true;
    view_.pm_flags = g::ReadU32(base, ps + P.ps.pm_flags);
    view_.pm_type = g::ReadS32(base, ps + P.ps.pm_type);
    view_.flags2 = g::ReadU32(base, ps + P.ps.flags2);
    view_.in_binoculars = g::ReadF32(base, ps + P.ps.binoculars_frac) >= 1.0f;
  }
  bool tap_on() const { return tap_.on(); }

  void SprintDown(PPCContext& ctx, uint8_t* base, int key, int time) {
    Carry(ctx, base, input_.OnSprintDown(key, time, mv::SprintSetting()));
  }
  void SprintUp(PPCContext& ctx, uint8_t* base, int key, int time) {
    Carry(ctx, base, input_.OnSprintUp(key, time));
  }

  // [keybinds] Looking through the binoculars counts as aiming: hold breath steadies them (as the pad's L3 does once
  // they are up).
  void SprintBreathDown(PPCContext& ctx, uint8_t* base, int key, int time) {
    const bool steady = view_.valid && ((view_.pm_flags & mv::pmf::kAds) != 0 || view_.in_binoculars);
    Carry(ctx, base, input_.OnSprintBreathDown(key, time, mv::SprintSetting(), steady));
  }
  void SprintBreathUp(PPCContext& ctx, uint8_t* base, int key, int time) {
    Carry(ctx, base, input_.OnSprintBreathUp(key, time));
  }

  // Both: false when the press is the game's own binoculars.
  bool BinocularsDown(PPCContext& ctx, uint8_t* base, int key, int time) {
    // [claude-9b-think] 2026-11-02 UNTESTED CoD4 sprint starts only at 105 of 127 forward (rules.cpp SprintAllowed); the
    // pad's L3 meant sprint from 64 (sprint_input.h kPadSprintForward), so between the two it took the binoculars and
    // didn't sprint. There it stays the binoculars.
    if (mv::LocalRules().Cod4Sprint() && tap_.last_forwardmove() < mv::cod4::kSprintForwardMinimum) return false;
    bool handled = false;
    const mv::KeyAction action =
        input_.OnBinocularsDown(key, time, mv::SprintSetting(), view_, tap_.last_forwardmove(), &handled);
    if (handled) Carry(ctx, base, action);
    return handled;
  }
  bool BinocularsUp(PPCContext& ctx, uint8_t* base, int key, int time) {
    bool handled = false;
    const mv::KeyAction action = input_.OnBinocularsUp(key, time, &handled);
    if (handled) Carry(ctx, base, action);
    return handled;
  }

  // The game finished usercmd `cmd`.
  void Finished(PPCContext& ctx, uint8_t* base, uint32_t cmd) {
    if (cmd < 0x10000 || (cmd & 3) != 0) return;
    if (tap_.StartsAfresh(ctx, base, cmd)) {
      input_.Reset();
      view_ = mv::PlayerView{};
    }
    tap_.Finish(ctx, base, cmd, view_, mv::SprintSetting(), log_);
  }

 private:
  // Presses or lets go of the button the press turned out to be, and tells the tap when that is sprint.
  void Carry(PPCContext& ctx, uint8_t* base, const mv::KeyAction& action) {
    const uint32_t key = static_cast<uint32_t>(action.key), time = static_cast<uint32_t>(action.time);
    const uint32_t sprint_button = P.kbuttons + mv::kKbuttonSize * mv::kSprintKbutton;
    switch (action.kind) {
      case mv::KeyAction::kNone:
        return;
      case mv::KeyAction::kPress:
        g::Call(ctx, base).Invoke(P.in_key_down, {sprint_button, key, time});
        tap_.ButtonDown(ctx, base, action.time);
        break;
      case mv::KeyAction::kRelease:
        g::Call(ctx, base).Invoke(P.in_key_up, {sprint_button, key, time});
        tap_.ButtonUp(ctx, base, action.time);
        break;
      case mv::KeyAction::kHoldBreathPress:
        if (P.in_holdbreath_down) g::Call(ctx, base).Invoke(P.in_holdbreath_down, {key, time});
        return;
      case mv::KeyAction::kHoldBreathRelease:
        if (P.in_holdbreath_up) g::Call(ctx, base).Invoke(P.in_holdbreath_up, {key, time});
        return;
    }
    if (mv::DebugMovement())
      REXLOG_INFO("cod3: sprint button {} (key {})", action.kind == mv::KeyAction::kPress ? "down" : "up", action.key);
  }

  mv::PlayerView view_;     // from the player's last movement step
  mv::SprintInput input_;   // what each press means
  mv::TapSprint tap_{0, P};
  mv::SprintLog log_;       // cod3_debug_sprint
};

// The key and the time (ms) the game hands a button's command.
int Key(const PPCContext& ctx) { return static_cast<int32_t>(ctx.r3.u32); }
int Time(const PPCContext& ctx) { return static_cast<int32_t>(ctx.r4.u32); }

}  // namespace

REX_EXTERN(__imp__IN_SprintDown);
REX_HOOK_RAW(IN_SprintDown) { CampaignSprint::Get().SprintDown(ctx, base, Key(ctx), Time(ctx)); }
REX_EXTERN(__imp__IN_SprintUp);
REX_HOOK_RAW(IN_SprintUp) { CampaignSprint::Get().SprintUp(ctx, base, Key(ctx), Time(ctx)); }

REX_EXTERN(__imp__IN_SprintbreathDown);
REX_HOOK_RAW(IN_SprintbreathDown) { CampaignSprint::Get().SprintBreathDown(ctx, base, Key(ctx), Time(ctx)); }
REX_EXTERN(__imp__IN_SprintbreathUp);
REX_HOOK_RAW(IN_SprintbreathUp) { CampaignSprint::Get().SprintBreathUp(ctx, base, Key(ctx), Time(ctx)); }

REX_EXTERN(__imp__IN_BinocularsDown);
REX_HOOK_RAW(IN_BinocularsDown) {
  if (!CampaignSprint::Get().BinocularsDown(ctx, base, Key(ctx), Time(ctx))) __imp__IN_BinocularsDown(ctx, base);
}
REX_EXTERN(__imp__IN_BinocularsUp);
REX_HOOK_RAW(IN_BinocularsUp) {
  if (!CampaignSprint::Get().BinocularsUp(ctx, base, Key(ctx), Time(ctx))) __imp__IN_BinocularsUp(ctx, base);
}

// CL_FinishMove(usercmd_t* cmd): the last step of making a usercmd.
REX_EXTERN(__imp__CL_FinishMove);
REX_HOOK_RAW(CL_FinishMove) {
  const uint32_t cmd = ctx.r3.u32;
  __imp__CL_FinishMove(ctx, base);
  CampaignSprint::Get().Finished(ctx, base, cmd);
}

namespace cod3::movement {

void NotePlayerForSprint(uint8_t* base, uint32_t ps) { CampaignSprint::Get().NotePlayer(base, ps); }

bool TapKeepsSprinting() { return CampaignSprint::Get().tap_on(); }

}  // namespace cod3::movement
