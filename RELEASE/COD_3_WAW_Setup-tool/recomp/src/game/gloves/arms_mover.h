// Moves the corners of a pair of worn arms with the game's skeleton, once for every picture.
//
// Everything that stays the same from picture to picture is worked out when the mover is made. It keeps no picture's
// result and reads no clock, so the arms stand where the game's bones stand, at any frame rate.
#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "game/gloves/arms_model.h"
#include "game/gloves/arms_rig.h"
#include "game/gloves/drawn_corner.h"
#include "game/gloves/joint_driver.h"
#include "game/gloves/space_map.h"

namespace cod3::gloves {

class ArmsMover {
 public:
  ArmsMover(std::shared_ptr<const ArmsModel> arms, const ArmsRig& rig);

  // The corners of all surfaces, one surface behind the other, where they are now. `skin` says for each bone of the
  // game's skeleton how it carries what hangs on it away from rest (its inverse bind pose, then its pose). False
  // when a bone the arms need is missing or its pose makes no sense: `corners` is not to be drawn then.
  bool Move(const std::vector<SpaceMap>& skin, std::vector<DrawnCorner>* corners) const;

  const ArmsModel& arms() const { return *arms_; }
  size_t corner_count() const { return corners_.size(); }

 private:
  // How strongly one driver moves one corner.
  struct Pull {
    uint32_t driver = 0;
    float share = 0;
  };
  struct Corner {
    float place[3], normal[3], uv[2];
    uint32_t first_pull = 0, pulls = 0;
  };
  // One driver's bone and rest map together, for one picture.
  struct Carry {
    float place[4][3];
    float normal[3][3];
  };

  void AddPulls(const ArmsCorner& corner, const ArmsRig& rig);
  void AddForearmPulls(const ArmsCorner& corner, int side, float share, const ArmsRig& rig);
  static Carry CarryOf(const SpaceMap& place);

  std::shared_ptr<const ArmsModel> arms_;
  std::vector<JointDriver> drivers_;
  std::vector<Corner> corners_;
  std::vector<Pull> pulls_;
};

}  // namespace cod3::gloves
