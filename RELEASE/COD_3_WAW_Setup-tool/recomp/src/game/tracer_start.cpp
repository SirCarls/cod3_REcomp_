// cod3 and cod3mp - a tracer is drawn only once its flight has started (see tracer_start.h).

#include "game/tracer_start.h"

#include <atomic>

#include <rex/cvar.h>
#include <rex/logging.h>

#include "game/guest.h"
#include "game/program.h"

REXCVAR_DEFINE_BOOL(cod3_fix_early_tracers, true, "cod3/Video",
                    "A tracer is drawn only once its flight has started. Off: as the game draws it, which above 30 "
                    "frames a second can put a white band across the screen for one frame")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

namespace cod3 {

bool TracerStart::Started(double at_ms, int32_t start_ms) {
  const double early = static_cast<double>(start_ms) - at_ms;
  if (early <= 0.0 || !REXCVAR_GET(cod3_fix_early_tracers)) return true;
  static std::atomic<uint32_t> left_out{0};
  const uint32_t count = left_out.fetch_add(1, std::memory_order_relaxed);
  if (count % 100 == 0) {
    REXLOG_INFO("cod3: tracers: a draw {:.0f} ms before the tracer's start left out ({} left out before it)", early,
                count);
  }
  return false;
}

bool TracerStart::Started(uint8_t* base, uint32_t tracer) {
  const int32_t now = guest::ReadS32(base, COD3_ADDR(0x82A95244, 0x82BA13E8));  // cg.time, as the tracer draw reads it
  return Started(static_cast<double>(now), guest::ReadS32(base, tracer + kFlightStart));
}

}  // namespace cod3
