// cod3 - see menu_blur.h.

#include "game/menu_blur.h"

#include <cmath>

#include <rex/hook.h>

#include "game/guest.h"

namespace cod3 {
namespace {

#if defined(COD3_MP)
constexpr uint32_t kSteps = 0x82BCC8C0;      // u32 a view
constexpr uint32_t kStrengths = 0x82BCC8B0;  // float a view
constexpr uint32_t kFrameSeconds = 0x82BCBDF0;
constexpr uint32_t kQueuePostEffect = 0x82162F58;  // (type, its words)
#else
constexpr uint32_t kSteps = 0x82A2ABE4;
constexpr uint32_t kStrengths = 0x82A2ABE0;
constexpr uint32_t kFrameSeconds = 0x82A2A11C;
constexpr uint32_t kQueuePostEffect = 0x8214B0B0;
constexpr uint32_t kFadeFinished = 0x82A2ABE8;  // u8, read by SCR_UpdateScreen
#endif
constexpr uint32_t kMenuBlurEffect = 10;
constexpr float kFadePerSecond = 0.5f;

}  // namespace

MenuBlur& MenuBlur::Shared() {
  static MenuBlur blur;
  return blur;
}

MenuBlur::Blur MenuBlur::ReadGameWords(uint8_t* base, uint32_t view) {
  return {guest::ReadU32(base, kSteps + 4 * view), guest::ReadF32(base, kStrengths + 4 * view)};
}

void MenuBlur::WriteGameWords(uint8_t* base, uint32_t view, const Blur& blur) {
  guest::WriteF32(base, kStrengths + 4 * view, blur.strength);
  guest::WriteU32(base, kSteps + 4 * view, blur.step);
}

void MenuBlur::GiveToNextJob(uint8_t* base) {
  frame_seconds_ = guest::ReadF32(base, kFrameSeconds);
  for (uint32_t view = 0; view < kViews; ++view) {
    // Words nobody wrote since the last send go on from where the job left them; else what the game wrote counts.
    const Blur now = ReadGameWords(base, view);
    if (now != left_[view]) job_[view] = now;
    // A menu's blur is for one frame: the game's words are empty again, as after the job drew it on the console.
    left_[view] = job_[view].step == kThisFrame ? Blur{} : job_[view];
    if (now != left_[view]) WriteGameWords(base, view, left_[view]);
  }
}

void MenuBlur::DrawAtSceneEnd(PPCContext& ctx, uint8_t* base, uint32_t view) {
  if (view >= kViews) return;
  Blur& blur = job_[view];
#if !defined(COD3_MP)
  if (!FollowPlayersDeath(ctx, base, blur)) return;
#endif
  if (blur.step == kNone) return;
  if (blur.step == kFadeStarts) blur = {kFading, 0.0f};
  Queue(ctx, base, blur.strength);
  if (blur.step == kThisFrame) {
    blur = {};
  } else if (blur.step != kFaded) {
    FadeFurther(base, blur);
  }
}

void MenuBlur::Queue(PPCContext& ctx, uint8_t* base, float strength) {
  guest::Call call(ctx, base);
  call.ctx().r1.u32 -= 0x10;
  const uint32_t words = call.ctx().r1.u32;
  guest::WriteU32(base, words, 1);
  guest::WriteF32(base, words + 4, strength);
  call.Invoke(kQueuePostEffect, {kMenuBlurEffect, words});
}

void MenuBlur::FadeFurther(uint8_t* base, Blur& blur) const {
  blur.strength = std::fma(frame_seconds_, kFadePerSecond, blur.strength);  // one rounding, as the console's fmadds
  if (!(blur.strength > 1.0f)) return;
  blur = {kFaded, 1.0f};
#if !defined(COD3_MP)
  guest::WriteU8(base, kFadeFinished, 1);
#else
  (void)base;
#endif
}

#if !defined(COD3_MP)
// The campaign fades the picture into a blur when the player dies and drops any fade once the player lives. False: the
// view has no blur to draw.
bool MenuBlur::FollowPlayersDeath(PPCContext& ctx, uint8_t* base, Blur& blur) {
  constexpr uint32_t kFindPlayer = 0x825407C8, kPlayers = 0x82A2DAD0, kPlayerSize = 568, kPlayerNumber = 0x82A50F50;
  constexpr uint32_t kHealth = 776;
  guest::Call call(ctx, base);
  const auto player = static_cast<uint32_t>(
      call.Invoke(kFindPlayer, {kPlayers, kPlayerSize, guest::ReadU32(base, kPlayerNumber)}));
  if (!player) return true;
  if (guest::ReadS32(base, player + kHealth) <= 0) {
    if (blur.step == kNone) blur = {kFading, 0.0f};
    return true;
  }
  if (blur.step == kThisFrame) return true;
  blur.step = kNone;
  guest::WriteU8(base, kFadeFinished, 0);
  return false;
}
#endif

}  // namespace cod3

// The end of a view's scene draws the menus' blur here instead of in the game's own function, which works on the words the
// main thread is writing.
#if defined(COD3_MP)
REX_HOOK_RAW(sub_8242F390) { cod3::MenuBlur::Shared().DrawAtSceneEnd(ctx, base, ctx.r3.u32); }
#else
REX_HOOK_RAW(sub_82420DE8) { cod3::MenuBlur::Shared().DrawAtSceneEnd(ctx, base, 0); }
#endif
