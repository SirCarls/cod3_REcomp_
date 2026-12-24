// waw - World at War's native renderer: what a pass does with the stencil, by the second word of its state.
#pragma once

#include <cstdint>

namespace waw::native {

// The game marks places in the stencil and keeps other draws out of them: a closed box in each landing craft (material
// "mc/water_cutaway") marks what is seen inside the boat, and the sea is drawn only where there is no mark.
//
// The word (IW3's GFXS1) as the game's 0x824326F0 hands it to the device: bit 6 the stencil on, bit 7 back faces of
// their own (else as the front's); then for the front faces from bit 8, and for the back ones from bit 20, three bits
// each: what to do on a pass, on a stencil failure, on a depth failure, and the comparison.
class StencilUse {
 public:
  constexpr explicit StencilUse(uint32_t second_word)
      : on_((second_word & kOn) != 0),
        hidden_behind_the_scene_fails_((second_word & kDepthTest) == kNearerOrLevel),
        front_((second_word >> kFrontShift) & kFaceBits),
        back_((second_word & kOwnBackFaces) != 0 ? (second_word >> kBackShift) & kFaceBits : front_) {}

  // Each face that the scene hides turns the mark over: a closed shape leaves a mark on what is seen inside it.
  constexpr bool MarksInside() const {
    return on_ && hidden_behind_the_scene_fails_ && front_ == kInvertWhenHidden && back_ == kInvertWhenHidden;
  }
  // Drawn only where there is no mark (the game's reference is 0), and leaves the marks as they are.
  constexpr bool SparesMarked() const { return on_ && front_ == kOnlyUnmarked && back_ == kOnlyUnmarked; }

 private:
  static constexpr uint32_t kOn = 0x40u, kOwnBackFaces = 0x80u;
  static constexpr uint32_t kDepthTest = 0xEu, kNearerOrLevel = 0xCu;  // bit 1: no test; bits 2-3: the comparison
  static constexpr uint32_t kFrontShift = 8, kBackShift = 20, kFaceBits = 0xFFFu;
  static constexpr uint32_t kInvert = 5, kEqual = 2, kAlways = 7;      // (to keep the mark is 0)
  static constexpr uint32_t kInvertWhenHidden = kInvert << 6 | kAlways << 9;
  static constexpr uint32_t kOnlyUnmarked = kEqual << 9;

  bool on_, hidden_behind_the_scene_fails_;
  uint32_t front_, back_;
};

// The game's own words: the box in the boats, the sea, the splashes and foam, and a wall that has no use for it.
static_assert(StencilUse(0xF40F404Cu).MarksInside() && !StencilUse(0xF40F404Cu).SparesMarked());
static_assert(StencilUse(0x4004004Du).SparesMarked() && !StencilUse(0x4004004Du).MarksInside());
static_assert(StencilUse(0x0004004Cu).SparesMarked());
static_assert(!StencilUse(0x0000000Du).SparesMarked() && !StencilUse(0x0000000Du).MarksInside());

}  // namespace waw::native
