// A made-up pair of worn arms: as a model, and as the bytes of an arms file.
#pragma once

#include <cstdint>
#include <vector>

#include "game/gloves/arms_model.h"
#include "made_up_hand.h"

namespace cod3::gloves::tests {

class MadeUpArms {
 public:
  // Both arms of this shape. Each joint moves a few corners around the bone that starts there.
  static ArmsModel Of(const MadeUpHand& hand);

  // The arms file's bytes, by the layout the setup tool writes. `body_changed` lets a test change the bytes behind
  // the header; the checksum is worked out afterwards, so only the reader's other checks can find the change.
  static std::vector<uint8_t> FileOf(const ArmsModel& arms, void (*body_changed)(std::vector<uint8_t>* body) = nullptr);

 private:
  static void AddRing(Vec3 from, Vec3 to, int joint, ArmsSurface* surface);
};

}  // namespace cod3::gloves::tests
