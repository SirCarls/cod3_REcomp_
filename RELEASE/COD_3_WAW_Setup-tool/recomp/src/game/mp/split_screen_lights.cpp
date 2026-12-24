// cod3 - see split_screen_lights.h.

#include "game/mp/split_screen_lights.h"

#include <algorithm>
#include <bit>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>

#include "game/guest.h"

REXCVAR_DEFINE_BOOL(cod3_split_screen_lights, true, "cod3/Video",
                    "Split screen: the light of shots and explosions reaches every player's view. Off: as on the "
                    "console, only what the first player can see gives light")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_debug_split_screen_lights, false, "cod3",
                    "Log every short light that the game makes, and in each frame which views can see it");

namespace cod3 {
namespace {

// Where the multiplayer program keeps what is needed here.
struct GamePlaces {
  static constexpr uint32_t kSceneBeingBuilt = 0x82A8C12C;
  static constexpr uint32_t kLightsBeingBuilt = 0x82A8FBD0;
  static constexpr uint32_t kFrameMemoryNext = 0x82A8C144;  // moves on when a light is added
  static constexpr uint32_t kPlayerOfView = 0x82BCBE9C;
  static constexpr uint32_t kEyeOfView = 0x82A8E160;
  static constexpr uint32_t kAddPointLight = 0x82168A68;
  static constexpr uint32_t kListOfScene = 0x36C;  // in a scene: the list of lights that all its objects can take
};

float Number(uint32_t bits) { return std::bit_cast<float>(bits); }

uint32_t ListOfScene(uint8_t* base) {
  return guest::ReadU32(base, guest::ReadU32(base, GamePlaces::kSceneBeingBuilt) + GamePlaces::kListOfScene);
}

// While it lives, the game adds lights to the scene's own list. Building a view leaves the list of one of its objects
// in use (0x824456F8 and others begin one each and don't put the scene's back), and nothing else reads that list. The
// game changes over the same way at the end of 0x824433C8.
class SceneListInUse {
 public:
  explicit SceneListInUse(uint8_t* base)
      : base_(base), before_(guest::ReadU32(base, GamePlaces::kLightsBeingBuilt)) {
    guest::WriteU32(base_, GamePlaces::kLightsBeingBuilt, ListOfScene(base_));
  }
  ~SceneListInUse() { guest::WriteU32(base_, GamePlaces::kLightsBeingBuilt, before_); }
  SceneListInUse(const SceneListInUse&) = delete;
  SceneListInUse& operator=(const SceneListInUse&) = delete;

 private:
  uint8_t* base_;
  uint32_t before_;
};

}  // namespace

SplitScreenLights& SplitScreenLights::Shared() {
  static SplitScreenLights lights;
  return lights;
}

void SplitScreenLights::StepView(PPCContext& ctx, uint8_t* base, PPCFunc* game_step) {
  const bool first_view = ctx.r3.u8 != 0;
  if (first_view || BuiltAlready(guest::ReadU32(base, GamePlaces::kPlayerOfView))) StartFrame();
  NoteView(base);
  handing_over_ = first_view;
  game_step(ctx, base);
  handing_over_ = false;
  if (!first_view && REXCVAR_GET(cod3_split_screen_lights)) GiveToThisView(ctx, base);
}

bool SplitScreenLights::BuiltAlready(uint32_t player) const {
  return std::ranges::any_of(views_, [player](const View& view) { return view.player == player; });
}

void SplitScreenLights::StartFrame() {
  if (REXCVAR_GET(cod3_debug_split_screen_lights)) LogFrame();
  lights_.clear();
  views_.clear();
  ++frame_;
}

void SplitScreenLights::Add(PPCContext& ctx, uint8_t* base, PPCFunc* game_add) {
  if (!handing_over_) {
    game_add(ctx, base);
    return;
  }
  Light light = ReadLight(ctx, base);  // before the game's function changes the registers
  const uint32_t memory_before = guest::ReadU32(base, GamePlaces::kFrameMemoryNext);
  game_add(ctx, base);
  NoteIfAdded(light, memory_before, base);
  lights_.push_back(std::move(light));
}

void SplitScreenLights::GiveToThisView(PPCContext& ctx, uint8_t* base) {
  const SceneListInUse scene_list(base);
  const uint32_t list = ListOfScene(base);
  for (Light& light : lights_) {
    if (std::ranges::find(light.in_lists, list) != light.in_lists.end()) continue;
    guest::Call call(ctx, base);
    // The place and the color lie on the game's stack, where its own caller had them.
    const uint32_t place = call.ctx().r1.u32 -= sizeof(FourNumbers);
    const uint32_t color = call.ctx().r1.u32 -= sizeof(FourNumbers);
    for (uint32_t at = 0; at < light.place.size(); ++at) {
      guest::WriteU32(base, place + 4 * at, light.place[at]);
      guest::WriteU32(base, color + 4 * at, light.color[at]);
    }
    const uint32_t memory_before = guest::ReadU32(base, GamePlaces::kFrameMemoryNext);
    call.Invoke(GamePlaces::kAddPointLight, {light.purpose, place, 0, 0, color, light.flag},
                {light.inner_range, light.range});
    NoteIfAdded(light, memory_before, base);
  }
}

SplitScreenLights::Light SplitScreenLights::ReadLight(const PPCContext& ctx, uint8_t* base) {
  Light light{.purpose = ctx.r3.u32, .flag = ctx.r8.u32, .inner_range = ctx.f1.f64, .range = ctx.f2.f64};
  for (uint32_t at = 0; at < light.place.size(); ++at) {
    light.place[at] = guest::ReadU32(base, ctx.r4.u32 + 4 * at);
    light.color[at] = guest::ReadU32(base, ctx.r7.u32 + 4 * at);
  }
  return light;
}

void SplitScreenLights::NoteIfAdded(Light& light, uint32_t memory_before, uint8_t* base) const {
  if (guest::ReadU32(base, GamePlaces::kFrameMemoryNext) == memory_before) return;  // outside this view
  light.in_lists.push_back(guest::ReadU32(base, GamePlaces::kLightsBeingBuilt));
  light.views |= 1u << (views_.size() - 1);
}

void SplitScreenLights::NoteView(uint8_t* base) {
  const auto eye = [base](uint32_t at) { return guest::ReadF32(base, GamePlaces::kEyeOfView + 4 * at); };
  views_.push_back({.player = guest::ReadU32(base, GamePlaces::kPlayerOfView),
                    .scene = guest::ReadU32(base, GamePlaces::kSceneBeingBuilt),
                    .lights = ListOfScene(base),
                    .eye = {eye(0), eye(1), eye(2)}});
}

void SplitScreenLights::LogMade(const PPCContext& ctx, uint8_t* base) const {
  if (!REXCVAR_GET(cod3_debug_split_screen_lights)) return;
  const auto place = [&](uint32_t at) { return guest::ReadF32(base, ctx.r5.u32 + 4 * at); };
  REXLOG_INFO("cod3: short light: frame {} made at {:.0f} {:.0f} {:.0f}, kind {}, lasts {}, player {}'s turn, {} views "
              "begun",
              frame_, place(0), place(1), place(2), ctx.r4.s32, ctx.r6.s32,
              guest::ReadU32(base, GamePlaces::kPlayerOfView) + 1, views_.size());
}

void SplitScreenLights::LogFrame() const {
  constexpr uint64_t kFramesPerPlace = 32;  // the players move slowly
  if (frame_ % kFramesPerPlace == 0) {
    for (size_t at = 0; at < views_.size(); ++at) {
      const View& view = views_[at];
      REXLOG_INFO("cod3: short light: frame {} view {}: player {} at {:.0f} {:.0f} {:.0f}, scene {:08X}, lights {:08X}",
                  frame_, at + 1, view.player + 1, view.eye[0], view.eye[1], view.eye[2], view.scene, view.lights);
    }
  }
  for (const Light& light : lights_) {
    REXLOG_INFO("cod3: short light: frame {} given at {:.0f} {:.0f} {:.0f}, range {:.0f}, views {:04b} (the first is "
                "the last digit)",
                frame_, Number(light.place[0]), Number(light.place[1]), Number(light.place[2]), light.range,
                light.views);
  }
}

}  // namespace cod3

// Adds a point light to the view being built, if that view can see it. r3: what it is for, r4: its place, f1 and f2:
// its two ranges, r7: its color, r8: a flag.
REX_EXTERN(__imp__sub_82168A68);
REX_HOOK_RAW(sub_82168A68) { cod3::SplitScreenLights::Shared().Add(ctx, base, __imp__sub_82168A68); }

// Makes a short light. r3: the level file it came from, r4: its kind, r5: its place, r6: how long it lasts.
REX_EXTERN(__imp__sub_82432F08);
REX_HOOK_RAW(sub_82432F08) {
  cod3::SplitScreenLights::Shared().LogMade(ctx, base);
  __imp__sub_82432F08(ctx, base);
}
