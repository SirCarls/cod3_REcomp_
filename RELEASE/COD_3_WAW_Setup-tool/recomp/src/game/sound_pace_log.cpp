// cod3 - see sound_pace_log.h.

#include "game/sound_pace_log.h"

#include <algorithm>

#include <rex/cvar.h>
#include <rex/logging.h>

#include "game/game_time.h"

REXCVAR_DEFINE_BOOL(cod3_debug_sound_pace, false, "cod3/Debug",
                    "Log every second how many sound blocks were asked for and mixed, against real time")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

namespace cod3 {
namespace {

constexpr double kBlocksPerMs = 48.0 / 256.0;
constexpr int64_t kBetweenCorrectionsToldNs = 30'000 * timing::kNanosecondsPerMs;

double Milliseconds(int64_t nanoseconds) { return double(nanoseconds) / double(timing::kNanosecondsPerMs); }

}  // namespace

SoundPaceLog& SoundPaceLog::Get() {
  static SoundPaceLog log;
  return log;
}

void SoundPaceLog::BlockAsked() {
  if (!REXCVAR_GET(cod3_debug_sound_pace)) return;
  std::lock_guard lock(mutex_);
  const int64_t now_ns = GameTime().NowNanoseconds();
  if (last_asked_ns_) {
    const int64_t gap_ns = now_ns - last_asked_ns_;
    if (gap_ns < timing::kNanosecondsPerMs) ++second_.back_to_back;
    second_.longest_gap_ns = std::max(second_.longest_gap_ns, gap_ns);
  }
  last_asked_ns_ = now_ns;
  ++second_.asked;
  ReportEverySecond(now_ns);
}

void SoundPaceLog::PositionRead(int ring_block, bool playing) {
  if (!REXCVAR_GET(cod3_debug_sound_pace)) return;
  std::lock_guard lock(mutex_);
  if (!playing) ++second_.not_playing;
  ++second_.moved_by[(ring_block + kRingBlocks - last_block_) % kRingBlocks];
  last_block_ = ring_block;
}

void SoundPaceLog::BlockMixed() {
  if (!REXCVAR_GET(cod3_debug_sound_pace)) return;
  std::lock_guard lock(mutex_);
  ++second_.mixed;
}

void SoundPaceLog::Corrected(int blocks, int64_t took_ns) {
  std::lock_guard lock(mutex_);
  const int made_up = std::max(blocks, 0), left_out = std::max(-blocks, 0);
  second_.made_up += made_up;
  second_.left_out += left_out;
  corrections_.made_up += made_up;
  corrections_.left_out += left_out;
  if (made_up > corrections_.most_at_once) {
    corrections_.most_at_once = made_up;
    corrections_.took_ns = took_ns;
  }
  ReportCorrections();
}

void SoundPaceLog::ReportCorrections() {
  const int64_t now_ns = GameTime().NowNanoseconds();
  if (corrections_told_ns_ && now_ns - corrections_told_ns_ < kBetweenCorrectionsToldNs) return;
  const Corrections& c = corrections_;
  REXLOG_INFO("cod3: sound kept in time: {:.0f} ms of sound made up after the mixing or the output had stood still, "
              "{:.0f} ms left out after the output had run ahead; the most at once was {:.0f} ms, mixed in {:.1f} ms",
              c.made_up / kBlocksPerMs, c.left_out / kBlocksPerMs, c.most_at_once / kBlocksPerMs,
              Milliseconds(c.took_ns));
  corrections_ = Corrections{};
  corrections_told_ns_ = now_ns;
}

void SoundPaceLog::ReportEverySecond(int64_t now_ns) {
  if (!second_began_ns_) second_began_ns_ = now_ns;
  const int64_t length_ns = now_ns - second_began_ns_;
  if (length_ns < 1'000 * timing::kNanosecondsPerMs) return;
  const Second& s = second_;
  REXLOG_INFO("cod3: sound pace: in {:.0f} ms, {:.1f} frames of real time: {} frames asked for ({} within 1 ms of "
              "the one before, longest gap {:.1f} ms), {} blocks mixed; the mixer saw the position move by 0, 1, 2, 3 "
              "blocks {}, {}, {}, {} times ({} times not playing); {} blocks made up, {} left out",
              Milliseconds(length_ns), Milliseconds(length_ns) * kBlocksPerMs, s.asked, s.back_to_back,
              Milliseconds(s.longest_gap_ns), s.mixed, s.moved_by[0], s.moved_by[1], s.moved_by[2], s.moved_by[3],
              s.not_playing, s.made_up, s.left_out);
  second_ = Second{};
  second_began_ns_ = now_ns;
}

}  // namespace cod3
