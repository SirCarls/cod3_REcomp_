// cod3 - the hook that answers Sys_Milliseconds from the game's one clock (game_time.h). Both programs.

#include "game/game_time.h"

#include <algorithm>
#include <cstdint>
#include <mutex>

#include <rex/chrono/clock.h>
#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>

REXCVAR_DEFINE_BOOL(cod3_exact_system_clock, true, "cod3/Game",
                    "Take the game's milliseconds from its one exact clock. Off: the console's own rule, which gets "
                    "coarse after some hours")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_debug_system_clock, false, "cod3/Debug",
                    "Log every 5 seconds how far the console's millisecond rule and tick count are from the clock")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_INT32(cod3_debug_uptime_hours, 0, "cod3/Debug",
                     "Tests only: start the game's millisecond clock as if it had been running this many hours")
    .range(0, 200)
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

REX_EXTERN(__imp__Sys_Milliseconds);

namespace {

constexpr int64_t kMsPerHour = 3'600'000;
constexpr uint64_t kTicksPerMs = 50'000;
constexpr int64_t kNanosecondsPerTick = 20;

// What the console's rule would have answered at the same moments. The game asks for the time on several threads.
class ConsoleRuleReport {
 public:
  void Add(int64_t exact_ms) {
    const int64_t now_ns = cod3::GameTime().NowNanoseconds();
    const uint64_t console_ticks = rex::chrono::Clock::QueryGuestTickCount();
    // The console's rule on exact ticks, so its rounding and the tick count's own drift are told apart.
    const int64_t rounding_ms = cod3::ConsoleMilliseconds(uint64_t(exact_ms) * kTicksPerMs) - exact_ms;
    std::lock_guard lock(mutex_);
    if (calls_ == 0 && first_ns_ == 0) {
      first_ns_ = next_report_ns_ = now_ns;
      first_ticks_ = console_ticks;
    }
    ++calls_;
    lowest_ms_ = std::min(lowest_ms_, rounding_ms);
    highest_ms_ = std::max(highest_ms_, rounding_ms);
    if (now_ns < next_report_ns_) return;
    next_report_ns_ = now_ns + 5'000 * timing::kNanosecondsPerMs;
    const int64_t tick_drift_ns = int64_t(console_ticks - first_ticks_) * kNanosecondsPerTick - (now_ns - first_ns_);
    const double tick_drift_ms = double(tick_drift_ns) / double(timing::kNanosecondsPerMs);
    REXLOG_INFO("cod3: system clock: up {:.2f} h, {} calls, exact {}: the game's own rule is off by {:+d} to {:+d} ms; "
                "the console tick count is off by {:+.3f} ms after {} s",
                double(exact_ms) / double(kMsPerHour), calls_, REXCVAR_GET(cod3_exact_system_clock), lowest_ms_,
                highest_ms_, tick_drift_ms, (now_ns - first_ns_) / 1'000'000'000);
    calls_ = 0;
    lowest_ms_ = highest_ms_ = 0;
  }

 private:
  std::mutex mutex_;
  int64_t calls_ = 0, lowest_ms_ = 0, highest_ms_ = 0;
  int64_t first_ns_ = 0, next_report_ns_ = 0;
  uint64_t first_ticks_ = 0;
};
ConsoleRuleReport g_console_rule_report;

// The console's rule with the test uptime, for cod3_exact_system_clock off.
int32_t ConsoleRuleNow() {
  static const uint64_t start_ticks = rex::chrono::Clock::QueryGuestTickCount() -
                                      uint64_t(cod3::GameTime().Milliseconds()) * kTicksPerMs;
  return cod3::ConsoleMilliseconds(rex::chrono::Clock::QueryGuestTickCount() - start_ticks);
}

}  // namespace

timing::GameClock& cod3::GameTime() {
  static timing::GameClock clock(timing::SteadyNanoseconds, int64_t(REXCVAR_GET(cod3_debug_uptime_hours)) * kMsPerHour);
  return clock;
}

// int Sys_Milliseconds(void)
REX_HOOK_RAW(Sys_Milliseconds) {
  // The game's first call also sets a base of its own that nothing else reads; run it once so that stays as it was.
  static const bool original_ran = (__imp__Sys_Milliseconds(ctx, base), true);
  (void)original_ran;
  const int64_t exact_ms = cod3::GameTime().Milliseconds();
  if (REXCVAR_GET(cod3_debug_system_clock)) g_console_rule_report.Add(exact_ms);
  ctx.r3.s64 = REXCVAR_GET(cod3_exact_system_clock) ? static_cast<int32_t>(static_cast<uint32_t>(exact_ms))
                                                    : ConsoleRuleNow();
}
