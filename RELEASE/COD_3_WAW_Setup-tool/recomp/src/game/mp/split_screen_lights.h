// cod3 - the short lights of shots and explosions in split screen (multiplayer program).
//
// The game hands these lights to the renderer once a frame, while it builds the FIRST player's view (0x824481C0 calls
// 0x82432B30 only then: the player of the view, 0x82BCBE9C, is the first one, 0x82BCBEB0), and leaves out every light
// outside that one view. So a shot lit the ground in anybody's view only when the first player could see it too, and
// the soldiers and guns in the other views never took its light. Here the frame's lights are kept, and each later view
// adds those that it can see, by the game's own test, to its scene's list of lights. All scenes of a frame share one
// such list (0x82A8FBCC, made in 0x82143838), so a light that several views can see goes in once.
#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include <rex/ppc/func.h>

namespace cod3 {

// Gives every player's view the short lights that it can see, not only the first player's.
class SplitScreenLights {
 public:
  static SplitScreenLights& Shared();

  // The game's step of its effects, which it makes once for each view. r3: is this the first player's view?
  void StepView(PPCContext& ctx, uint8_t* base, PPCFunc* game_step);

  // The game adds a light to the view being built. Its arguments are in the registers.
  void Add(PPCContext& ctx, uint8_t* base, PPCFunc* game_add);

  // The game made a light (for the log).
  void LogMade(const PPCContext& ctx, uint8_t* base) const;

 private:
  // Four numbers as the game keeps them: a place or a color.
  using FourNumbers = std::array<uint32_t, 4>;

  // What the game said about a light when it added it to the first view.
  struct Light {
    uint32_t purpose = 0;
    uint32_t flag = 0;
    double inner_range = 0.0;
    double range = 0.0;
    FourNumbers place{};
    FourNumbers color{};
    std::vector<uint32_t> in_lists;  // the views' lists that hold it: views can share one, and it belongs there once
    uint32_t views = 0;              // one bit for each view that added it (for the log)
  };

  // One player's view in this frame.
  struct View {
    uint32_t player = 0;
    uint32_t scene = 0;
    uint32_t lights = 0;
    std::array<float, 3> eye{};
  };

  // A player's view comes again: a frame in which the first player had no view is over.
  bool BuiltAlready(uint32_t player) const;
  void StartFrame();
  static Light ReadLight(const PPCContext& ctx, uint8_t* base);
  void GiveToThisView(PPCContext& ctx, uint8_t* base);
  void NoteIfAdded(Light& light, uint32_t memory_before, uint8_t* base) const;
  void NoteView(uint8_t* base);
  void LogFrame() const;

  std::vector<Light> lights_;  // this frame's
  std::vector<View> views_;
  bool handing_over_ = false;  // the game hands the frame's lights to the first view now
  uint64_t frame_ = 0;
};

}  // namespace cod3
