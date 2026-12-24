// waw - debug: how fast the water's ripples really move. [clock-effects-audit] 2026-12-22

#include "water/speed_log.h"

#include <algorithm>

#include <rex/logging.h>

#include "water/tile_store.h"

namespace waw::water {

SpeedLog& SpeedLog::Shared() {
  static SpeedLog log;
  return log;
}

void SpeedLog::StartOver(uint32_t steps) {
  started_ = true;
  pictures_ = milliseconds_ = longest_ms_ = 0;
  first_steps_ = steps;
}

void SpeedLog::SawPicture(int32_t picture_ms, uint32_t steps, float height, float reach) {
  if (!started_ || steps < first_steps_) {   // the game counts from the start again for each level
    StartOver(steps);
    return;
  }
  const uint32_t ms = uint32_t(std::max(picture_ms, 0));
  ++pictures_;
  milliseconds_ += ms;
  longest_ms_ = std::max(longest_ms_, ms);
  if (milliseconds_ < kReportEveryMs) return;
  const uint32_t taken = steps - first_steps_;
  REXLOG_INFO("waw: water: {} ripple steps in {} ms, {:.1f} a second; {} pictures of up to {} ms; tiles {}, fewest "
              "spare {}; height {:.1f}, reach {:.3f}", taken, milliseconds_, taken * 1000.0 / milliseconds_, pictures_,
              longest_ms_, TileStore::Shared().Running() ? TileStore::kTiles : TileStore::kGameTiles,
              TileStore::Shared().FewestSpare(), height, reach);
  StartOver(steps);
}

}  // namespace waw::water
