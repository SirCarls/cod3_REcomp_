// cod3 - the sounds against their scenes, in the log (sound_sync_log.h).

#include "game/sound_sync_log.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>

#include <rex/logging.h>

#include "game/game_time.h"
#include "game/sound_library.h"

namespace cod3 {
namespace {

constexpr uint32_t kShortestMs = 3000;  // shorter sounds aren't compared

// The middle value of a stretch, so that one late look doesn't count as drift.
float Middle(std::vector<float> values) {
  std::nth_element(values.begin(), values.begin() + values.size() / 2, values.end());
  return values[values.size() / 2];
}

}  // namespace

SoundSyncLog& SoundSyncLog::Get() {
  static SoundSyncLog log;
  return log;
}

void SoundSyncLog::Update(PPCContext& ctx, uint8_t* base, const SceneTime& scene) {
  if (scene.time_scale != 1.0) {  // paused, or slow motion, where the sound is not slowed: nothing to compare
    playing_.clear();
    return;
  }
  sounds::Voice::ForEach(base, [&](sounds::Voice voice) {
    std::optional<uint32_t> position_ms;
    const bool own_rate = std::fabs(voice.Pitch() - 1.0f) < 0.0005f;
    if (voice.GetState() == sounds::Voice::State::kPlaying && voice.ChannelHandle() && own_rate)
      position_ms = sounds::Channel(ctx, base, voice.ChannelHandle()).PositionMs();
    if (position_ms)
      Look(voice.Number(), voice.SoundHandle(), *position_ms, scene.At(GameTime().NowNanoseconds()));
    else
      Finish(voice.Number());
  });
}

void SoundSyncLog::Look(uint32_t voice, uint32_t handle, uint32_t position_ms, double scene_ms) {
  auto it = playing_.find(voice);
  // Another sound, a loop back to the start, or a level restart: a new comparison.
  if (it != playing_.end() && (it->second.handle != handle || position_ms < it->second.last_position_ms ||
                               scene_ms < it->second.last_scene_ms)) {
    Finish(voice);
    it = playing_.end();
  }
  if (position_ms == 0) return;  // not heard yet
  if (it == playing_.end())
    it = playing_.emplace(voice, Playing{handle, position_ms, position_ms, scene_ms - position_ms, scene_ms, {}}).first;
  Playing& sound = it->second;
  sound.last_position_ms = position_ms;
  sound.last_scene_ms = scene_ms;
  sound.scene_ahead_ms.push_back(float(scene_ms - sound.started_at_ms - position_ms));
}

void SoundSyncLog::Finish(uint32_t voice) {
  const auto it = playing_.find(voice);
  if (it == playing_.end()) return;
  const Playing& sound = it->second;
  const std::vector<float>& ahead = sound.scene_ahead_ms;
  const uint32_t heard_ms = sound.last_position_ms - sound.first_position_ms;
  if (heard_ms >= kShortestMs && ahead.size() >= 10) {
    const size_t a_second = std::max<size_t>(3, ahead.size() * 1000 / heard_ms);  // of looks
    const size_t used = std::min(a_second, ahead.size() / 2);
    const float at_start = Middle({ahead.begin(), ahead.begin() + used});
    const float at_end = Middle({ahead.end() - used, ahead.end()});
    REXLOG_INFO("cod3: sound sync: sound {:08X} started at scene time {:.0f} ms; after {} ms of it the scene is "
                "{:+.0f} ms against it ({} looks)",
                sound.handle, sound.started_at_ms + at_start, heard_ms, at_end - at_start, ahead.size());
  }
  playing_.erase(it);
}

}  // namespace cod3
