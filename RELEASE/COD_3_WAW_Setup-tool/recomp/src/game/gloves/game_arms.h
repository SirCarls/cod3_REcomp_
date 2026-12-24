// The game's own first-person arms, as they are drawn right now. The game's side fills this in; the glove classes
// never read the game's memory themselves.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "game/gloves/game_skeleton.h"
#include "game/gloves/space_map.h"

namespace cod3::gloves {

// One surface of the scene in front of the camera that a skeleton moves: the arms, or something else.
struct GameSurface {
  uint32_t object = 0;      // which object it belongs to; the arms are one object with a few surfaces
  uint32_t model = 0;       // which model the object shows
  std::string colour_map;   // the game's own name of the surface's colour picture
};

class GameArms {
 public:
  virtual ~GameArms() = default;

  // A number made from the bones of the skeleton that moves them: the same number is the same skeleton, wherever
  // the game keeps it now.
  virtual uint32_t Skeleton() const = 0;
  // The skeleton's bones at rest. Asked once for a skeleton. False when they can't be read.
  virtual bool ReadBones(std::vector<GameBone>* bones) const = 0;
  // How each bone carries what hangs on it away from rest in this picture. Asked once a picture.
  virtual bool ReadSkin(std::vector<SpaceMap>* skin) const = 0;
};

}  // namespace cod3::gloves
