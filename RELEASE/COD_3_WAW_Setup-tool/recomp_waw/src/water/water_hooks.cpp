// waw - World at War's moving water keeps one speed and one look at any frame rate. [clock-effects-audit] 2026-12-22
//
// The game moves its water (r_watersim) along while it draws a view that fills the screen; in split screen it switches
// the moving water off. What it does there depends on the frame rate in four ways, on the console too:
//   1. Too few spare tiles for long pictures: the ripples slow down below about 28 pictures a second (tile_store.h).
//   2. The water's height at the viewer and how far the moving water reaches ease by picture (round_viewer.h).
//   3. People and vehicles pull the water along by a fixed share for each picture, so they stir it harder at a high
//      frame rate and weaker at a low one.
//   4. The surface is drawn part of the way between two states, told in whole ripple steps of 18 ms, so it stands still
//      for some pictures at a high frame rate and its motion stutters.
// These hooks put the time that really went by in each of these places. The ripples themselves are the game's own.

#include <cstdint>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>

#include "generated/default/waw_pch.h"
#include "guest_memory/guest_words.h"
#include "guest_memory/spare_memory.h"
#include "timing/console_frame.h"
#include "water/round_viewer.h"
#include "water/speed_log.h"
#include "water/tile_store.h"

REXCVAR_DEFINE_BOOL(waw_fix_water_pace, true, "waw",
                    "Moving water keeps the same speed and look at any frame rate. Off: as on the console, where the "
                    "ripples slow down below about 28 frames a second, and how far they reach and how hard people "
                    "and boats stir them change with the frame rate. Needs a restart")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
REXCVAR_DEFINE_BOOL(waw_debug_water_speed, false, "waw",
                    "Debug: log every 5 seconds how many ripple steps a second the water takes (55.6 is right)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

// Functions of the game this file calls. MakeVertexBufferHeader: bytes, three zeros, the header's address.
REX_IMPORT(sub_8236DAE8, MakeVertexBufferHeader, void(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t));
REX_IMPORT(sub_8236DFC8, SetBufferAddress, void(uint32_t header, uint32_t address));
REX_IMPORT(sub_82414C70, WaterHeightAt, double(uint32_t place));

namespace waw::water {
namespace {

// The game's water, by name.
class GameWater {
 public:
  explicit GameWater(uint8_t* base) : words_(base) {}

  GameTileLists TileLists() const { return GameTileLists(words_); }
  bool Started() const { return words_.Byte(kStarted) != 0; }
  uint32_t RippleSteps() const { return words_.Word(kRippleSteps); }
  uint32_t MsNotStepped() const { return words_.Word(kMsNotStepped); }
  float PointSpacing() const { return words_.Float(kPointSpacing); }
  Place PlaceAt(uint32_t address) const {
    return {words_.Float(address), words_.Float(address + 4), words_.Float(address + 8)};
  }

  // The values RoundViewer eases.
  Place LastViewer() const { return PlaceAt(kLastViewer); }
  float Height() const { return words_.Float(kHeight); }
  float Reach() const { return words_.Float(kReach); }
  RoundViewer Round() const { return {Height(), Reach(), LastViewer()}; }
  void SetRound(const RoundViewer& round, Place viewer) const {
    words_.SetFloat(kHeight, round.height());
    words_.SetFloat(kHeightOverViewer, round.height() - viewer.z);
    words_.SetFloat(kReach, round.reach());
  }

  // The length of the picture the game is making, in the game's own time (cg.frametime of the first player).
  int32_t PictureMs() const { return int32_t(words_.Word(words_.Word(kClientGame) + kFrameTimeInIt)); }

  // Every square drawn since `first` in the picture's list of surfaces gets the part of a step that has gone by.
  uint32_t SurfaceCount() const { return words_.Word(kSurfaceCount); }
  void MoveBlendOn(uint32_t first, float part_of_step) const {
    const uint32_t list = words_.Word(kSurfaceList), room = words_.Word(kPictureRoom);
    for (uint32_t i = first; i < SurfaceCount(); ++i) {
      const uint32_t square = room + (words_.Word(list + i * 8 + 4) & 0xFFFF) * 4;
      words_.SetFloat(square + kBlendInSquare, words_.Float(square + kBlendInSquare) + part_of_step / kStepsAState);
    }
  }

 private:
  static constexpr uint32_t kStarted = 0x84C43B55;            // a byte: the water has been set up
  static constexpr uint32_t kRippleSteps = 0x84C500D0;
  static constexpr uint32_t kMsNotStepped = 0x84C500D8;
  static constexpr uint32_t kPointSpacing = 0x84C43B14;
  static constexpr uint32_t kHeightOverViewer = 0x84C500F0;
  static constexpr uint32_t kHeight = 0x84C500F4;
  static constexpr uint32_t kReach = 0x84C500F8;
  static constexpr uint32_t kLastViewer = 0x84C500FC;
  static constexpr uint32_t kClientGame = 0x844C5AD0;
  static constexpr uint32_t kFrameTimeInIt = 0xAAC6C;
  static constexpr uint32_t kSurfaceCount = 0x84BB0DA4;       // the water's part of the picture's surfaces
  static constexpr uint32_t kSurfaceList = 0x84BB0E44;
  static constexpr uint32_t kPictureRoom = 0x84C5CA00;        // the memory the picture's records are in
  static constexpr uint32_t kBlendInSquare = 0x14;
  static constexpr float kStepsAState = 16.0f;

  GuestWords words_;
};

// The tiles' memory, outside the game's own pool; 0 when there is none to have. Taken once and kept.
uint32_t TileMemory() {
  static const uint32_t address = guest_memory::SpareMemory::Shared().Take(TileStore::kTiles * TileStore::kTileBytes);
  return address;
}

bool FixIsOn() {
  static const bool on = REXCVAR_GET(waw_fix_water_pace);
  return on;
}

int32_t NotNegative(int32_t milliseconds) { return milliseconds < 0 ? 0 : milliseconds; }

}  // namespace
}  // namespace waw::water

// Makes the vertex buffer the water's tiles are in: r3 its header, r4 its bytes. Nothing else in the game uses it.
REX_EXTERN(__imp__sub_82426BD8);
REX_HOOK_RAW(sub_82426BD8) {
  using waw::water::TileStore;
  const uint32_t memory = waw::water::FixIsOn() ? waw::water::TileMemory() : 0;
  if (!memory) {
    if (waw::water::FixIsOn()) REXLOG_WARN("waw: water: no memory for more tiles; the water slows down below 28 fps");
    __imp__sub_82426BD8(ctx, base);
    return;
  }
  const uint32_t header = ctx.r3.u32;
  rex::CallFrame frame(ctx);
  MakeVertexBufferHeader(frame, base, TileStore::kTiles * TileStore::kTileBytes, 0, 0, 0, header);
  SetBufferAddress(frame, base, header, memory);
  ctx.r3.u64 = memory;
}

// R_InitWaterSimulation. The first time, and again after the graphics have been shut down, it fills its list of tiles.
REX_EXTERN(__imp__sub_824158F0);
REX_HOOK_RAW(sub_824158F0) {
  const waw::water::GameWater water(base);
  const bool fills_list = !water.Started();
  __imp__sub_824158F0(ctx, base);
  if (fills_list && waw::water::FixIsOn() && waw::water::TileMemory()) {
    waw::water::TileStore::Shared().StartOver(water.TileLists());
  }
}

// Moves the water along for a picture: r4 the picture's milliseconds. The game's main thread only.
REX_EXTERN(__imp__sub_82415E38);
REX_HOOK_RAW(sub_82415E38) {
  using namespace waw::water;
  const GameWater water(base);
  const int32_t picture_ms = ctx.r4.s32;
  TileStore::Shared().Prepare(water.TileLists(), water.MsNotStepped() + uint32_t(NotNegative(picture_ms)));
  __imp__sub_82415E38(ctx, base);
  if (REXCVAR_GET(waw_debug_water_speed)) {
    SpeedLog::Shared().SawPicture(picture_ms, water.RippleSteps(), water.Height(), water.Reach());
  }
}

// Keeps the water round the viewer: r3 the viewer's place. When the viewer is far from the water it has, it starts the
// water over instead and eases nothing; only when it eases does it note where the viewer is.
REX_EXTERN(__imp__sub_82415588);
REX_HOOK_RAW(sub_82415588) {
  using namespace waw::water;
  if (!FixIsOn()) {
    __imp__sub_82415588(ctx, base);
    return;
  }
  const GameWater water(base);
  const RoundViewer before = water.Round();
  const Place viewer = water.PlaceAt(ctx.r3.u32);
  rex::CallFrame frame(ctx);
  const double water_height = WaterHeightAt(frame, base, ctx.r3.u32);   // before the game moves its squares, as it does
  __imp__sub_82415588(ctx, base);
  if (water.LastViewer() != viewer) return;
  water.SetRound(before.After(NotNegative(water.PictureMs()), viewer, water_height, water.PointSpacing()), viewer);
}

// Draws the squares the water has, before the picture's own steps: part of the way from one state to the next.
REX_EXTERN(__imp__sub_82413768);
REX_HOOK_RAW(sub_82413768) {
  using namespace waw::water;
  const GameWater water(base);
  const uint32_t first = water.SurfaceCount();
  __imp__sub_82413768(ctx, base);
  if (FixIsOn()) water.MoveBlendOn(first, float(water.MsNotStepped()) / float(TileStore::kStepMs));
}

// Pulls a patch of water toward a speed: f1 the patch's width, f2 the speed, f3 the share of the way. Called for every
// person and vehicle in the water, for every picture.
REX_EXTERN(__imp__sub_82413AF8);
REX_HOOK_RAW(sub_82413AF8) {
  using namespace waw::water;
  if (FixIsOn()) ctx.f3.f64 = timing::console_frame::ShareOf(ctx.f3.f64, GameWater(base).PictureMs());
  __imp__sub_82413AF8(ctx, base);
}
