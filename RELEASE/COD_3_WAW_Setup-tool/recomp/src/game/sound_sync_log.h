// cod3 - a check that scenes stay in step with their sounds (cod3_debug_sound_sync). Both programs; changes nothing.
//
// After each update of the sound library this asks FMOD how far every sound has played, and compares that with how far
// the scene's time has moved on since the sound began. The two are kept by different clocks, so a scene that loses time
// shows up as a difference that grows and stays.
#pragma once

#include <cstdint>
#include <unordered_map>
#include <vector>

#include "game/guest.h"
#include "game/scene_time.h"

namespace cod3 {

// Logs how far each playing sound is from its scene. Only for the thread that runs the library's update.
class SoundSyncLog {
 public:
  static SoundSyncLog& Get();

  void Update(PPCContext& ctx, uint8_t* base, const SceneTime& scene);

 private:
  struct Playing {
    uint32_t handle = 0;
    uint32_t first_position_ms = 0, last_position_ms = 0;
    double started_at_ms = 0.0, last_scene_ms = 0.0;  // the scene's time
    std::vector<float> scene_ahead_ms;                // the scene's time less the sound's, one a look
  };

  void Look(uint32_t voice, uint32_t handle, uint32_t position_ms, double scene_ms);
  void Finish(uint32_t voice);

  std::unordered_map<uint32_t, Playing> playing_;  // by voice
};

}  // namespace cod3
