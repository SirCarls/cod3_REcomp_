// cod3 - where the scene's time is while a frame is being made. Both programs.
//
// The game moves its scene on once a frame, to the moment the frame began. Sounds don't stand still in between, so
// whoever compares the two needs the time since then as well: the part that the next frame will make up.
#pragma once

#include <cstdint>

#include "game/game_time.h"
#include "game/guest.h"
#include "game/program.h"

namespace cod3 {

// Where the scene's time is right now: the game's time for the frame, and how much has gone by since.
struct SceneTime {
  int32_t level_ms = 0;     // the game's own time for the scene
  double since_ms = 0.0;    // game time gone by since then
  int64_t read_ns = 0;      // when both were read
  double time_scale = 0.0;  // 0 while the game stands still
  uint64_t frame = 0;

  static SceneTime Now(uint8_t* base) {
    // The campaign's level.time. A guest in a multiplayer match has no level, only what it draws: cg.time.
    constexpr uint32_t kSceneTime = COD3_ADDR(0x82A4E82C, 0x82BA13E8);
    const timing::FrameTime frame = GameTime().Frame();
    return {guest::ReadS32(base, kSceneTime), GameTime().SinceFrameMs(), GameTime().NowNanoseconds(), frame.time_scale,
            frame.number};
  }

  // The scene's time at a later moment of the same frame.
  double At(int64_t now_ns) const {
    return double(level_ms) + since_ms + double(now_ns - read_ns) / double(timing::kNanosecondsPerMs) * time_scale;
  }
};

}  // namespace cod3
