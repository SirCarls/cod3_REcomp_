// cod3 - the moment of the game that a picture is drawn at.
//
// The game sets this clock once for each picture, before the first player's view, and every view of the picture uses
// it. Code that moves something from picture to picture asks here instead of reading a timer of its own.
#pragma once

#include <cstdint>

#include "game/guest.h"
#include "game/program.h"

namespace cod3 {

// The moment of the game that a picture is drawn at, the same for every view of it.
class ViewTime {
 public:
  explicit ViewTime(uint8_t* base)
      : game_ms_(guest::ReadU32(base, COD3_ADDR(0x82A95244, 0x82BA13E8))),
        frame_ms_(guest::ReadS32(base, COD3_ADDR(0x82A95240, 0x82BA13E4))) {}

  uint32_t GameMs() const { return game_ms_; }  // the game's time in this picture
  int32_t FrameMs() const { return frame_ms_; }  // the game's time since the picture before

  bool operator==(const ViewTime&) const = default;

 private:
  uint32_t game_ms_;
  int32_t frame_ms_;
};

}  // namespace cod3
