// inputkit - the mouse's motion and turn (see mouse.h). The resampling is Call of Duty 3's mouse_look.cpp
// (cod3_mouse_resample), the turn its ApplyToGuest.
// [waw-decomp/bro1] 2026-12-01 the fold (tree46). [rexglue-native thread2 mousehz] 2026-12-01 exact units, batches by
// time, gap statistics by time, the counters (mouse.h).

#include "inputkit/mouse.h"

#include <algorithm>
#include <atomic>
#include <cmath>

namespace inputkit::mouse {

namespace {

std::atomic<bool> g_legacy{false};

// Every queue's counts together (MotionQueue::Stats, field by field).
struct GlobalCounters {
  std::atomic<uint64_t> adds{0}, batches{0}, full{0}, takes{0};
  std::atomic<int64_t> in_x{0}, in_y{0}, taken_x{0}, taken_y{0}, folded_x{0}, folded_y{0};
  std::atomic<int64_t> dropped_x{0}, dropped_y{0}, cleared_x{0}, cleared_y{0};
};
GlobalCounters g_global;

std::atomic<int64_t>* GlobalField(int64_t MotionQueue::Stats::*field) {
  using S = MotionQueue::Stats;
  if (field == &S::in_x) return &g_global.in_x;
  if (field == &S::in_y) return &g_global.in_y;
  if (field == &S::taken_x) return &g_global.taken_x;
  if (field == &S::taken_y) return &g_global.taken_y;
  if (field == &S::folded_x) return &g_global.folded_x;
  if (field == &S::folded_y) return &g_global.folded_y;
  if (field == &S::dropped_x) return &g_global.dropped_x;
  if (field == &S::dropped_y) return &g_global.dropped_y;
  if (field == &S::cleared_x) return &g_global.cleared_x;
  return &g_global.cleared_y;
}

void Bump(uint64_t* mine, std::atomic<uint64_t>* global) {
  ++*mine;
  global->fetch_add(1, std::memory_order_relaxed);
}

}  // namespace

void SetLegacyForTests(bool legacy) { g_legacy.store(legacy, std::memory_order_relaxed); }
bool LegacyForTests() { return g_legacy.load(std::memory_order_relaxed); }

MotionQueue::Stats GlobalStats() {
  MotionQueue::Stats s;
  const auto r = [](const auto& a) { return a.load(std::memory_order_relaxed); };
  s.adds = r(g_global.adds), s.batches = r(g_global.batches), s.full = r(g_global.full), s.takes = r(g_global.takes);
  s.in_x = r(g_global.in_x), s.in_y = r(g_global.in_y), s.taken_x = r(g_global.taken_x);
  s.taken_y = r(g_global.taken_y), s.folded_x = r(g_global.folded_x), s.folded_y = r(g_global.folded_y);
  s.dropped_x = r(g_global.dropped_x), s.dropped_y = r(g_global.dropped_y);
  s.cleared_x = r(g_global.cleared_x), s.cleared_y = r(g_global.cleared_y);
  return s;
}

void MotionQueue::Count(int64_t Stats::*x, int64_t Stats::*y, int64_t ux, int64_t uy) {
  stats_.*x += ux;
  stats_.*y += uy;
  GlobalField(x)->fetch_add(ux, std::memory_order_relaxed);
  GlobalField(y)->fetch_add(uy, std::memory_order_relaxed);
}

// The nearest whole unit, carrying the rest to the next Add: whole counts (and 1/256ths) go in unchanged, and anything
// finer (an acceleration curve's output) loses at most half a unit over any number of Adds, never a share of each.
int64_t MotionQueue::ToUnits(float d, double* carry) {
  if (!std::isfinite(d)) return 0;
  const double v = std::clamp(double(d) * double(kUnitsPerCount) + *carry, -9.0e15, 9.0e15);
  const double whole = std::nearbyint(v);
  *carry = v - whole;
  return int64_t(whole);
}

void MotionQueue::Add(float dx, float dy, int64_t now, bool resample) {
  std::lock_guard lock(mutex_);
  const bool legacy = LegacyForTests();
  const int64_t ux = ToUnits(dx, &in_carry_x_), uy = ToUnits(dy, &in_carry_y_);
  Bump(&stats_.adds, &g_global.adds);
  Count(&Stats::in_x, &Stats::in_y, ux, uy);
  if (!resample) {
    whole_ux_ += ux;
    whole_uy_ += uy;
    return;
  }
  // The time since the Add before (at most 8 ms of it is spread over). [mousehz] The gap statistics follow time: a
  // 16 kHz mouse's many short gaps weigh what a 1 kHz mouse's fewer long ones do (before, each Add moved them by a
  // fixed share, so a stall was forgotten 16 times faster at 16 kHz). A burst of Adds handled together has gaps near
  // 0 and barely moves them; the gap before the burst sets the longest gap, as before.
  const int64_t since = last_add_ns_ ? now - last_add_ns_ : kMaxSpanNs;
  if (last_add_ns_ && since > 0 && since < 4 * kMaxSpanNs) {
    if (legacy) {
      batch_interval_ns_ += (double(since) - batch_interval_ns_) * 0.1;
      longest_gap_ns_ = std::max(double(since), longest_gap_ns_ + (batch_interval_ns_ - longest_gap_ns_) * 0.02);
    } else {
      const double a = std::min(1.0, double(since) / double(kGapTauNs));
      batch_interval_ns_ = batch_interval_ns_ == 0.0 ? double(since)
                                                     : batch_interval_ns_ + (double(since) - batch_interval_ns_) * a;
      const double f = std::min(1.0, double(since) / double(kLongestTauNs));
      longest_gap_ns_ = std::max(double(since), longest_gap_ns_ + (batch_interval_ns_ - longest_gap_ns_) * f);
    }
  }
  last_add_ns_ = now;
  // [mousehz] Join the newest batch while it is young and nothing of it has been taken: the ring then holds about a
  // batch a millisecond whatever the polling rate (256 of them cover at least a quarter of a second).
  if (join_ && !legacy && size_) {
    Batch& newest = ring_[(head_ + size_ - 1) % kRing];
    if (newest.taken == 0.0f && now >= newest.first_ns && now - newest.first_ns < kJoinNs) {
      newest.ux += ux;
      newest.uy += uy;
      newest.end_ns = std::max(newest.end_ns, now);
      return;
    }
  }
  const int64_t span = std::clamp<int64_t>(since, 1, kMaxSpanNs);
  if (size_ == kRing) {
    // [waw-decomp/bro1] 2026-12-01 never read for a while (one batch an event: a 16 kHz mouse fills the ring in
    // 16 ms, under 62.5 fps): the oldest batch's motion not yet taken goes to the next Take whole instead of being
    // dropped, so no count is ever lost (it was: 8 kHz at 20 fps lost a third of the turn). Its ring slot is reused.
    // [mouse8k] Always, legacy test mode included: no switch brings the drop back.
    const Batch& old = ring_[head_];
    const int64_t rx = old.ux - old.taken_ux, ry = old.uy - old.taken_uy;
    whole_ux_ += rx;
    whole_uy_ += ry;
    Count(&Stats::folded_x, &Stats::folded_y, rx, ry);
    ++folded_;
    Bump(&stats_.full, &g_global.full);
    head_ = (head_ + 1) % kRing;
    --size_;
  }
  ring_[(head_ + size_) % kRing] = Batch{now - span, now, now, ux, uy, 0, 0, 0.0f};
  ++size_;
  Bump(&stats_.batches, &g_global.batches);
}

void MotionQueue::Take(int64_t now, float* out_dx, float* out_dy) {
  std::lock_guard lock(mutex_);
  Bump(&stats_.takes, &g_global.takes);
  int64_t tx = whole_ux_, ty = whole_uy_;
  whole_ux_ = whole_uy_ = 0;
  // The motion of the batches up to now less the longest recent gap between Adds (so the next one is never due
  // before it arrives), each batch spread evenly over its own time. [mousehz] A batch's take is its share rounded to
  // a whole unit, and the take that finishes it is the rest: its takes add up to exactly its units.
  const int64_t lag = int64_t(std::clamp(longest_gap_ns_, 0.0, double(kMaxSpanNs)));
  const int64_t until = now - lag;
  while (size_) {
    Batch& b = ring_[head_];
    const float upto = b.end_ns <= until     ? 1.0f
                       : b.start_ns >= until ? 0.0f
                                             : float(double(until - b.start_ns) /
                                                     double(std::max<int64_t>(b.end_ns - b.start_ns, 1)));
    if (upto > b.taken) {
      const int64_t want_x = upto >= 1.0f ? b.ux : std::llround(double(b.ux) * double(upto));
      const int64_t want_y = upto >= 1.0f ? b.uy : std::llround(double(b.uy) * double(upto));
      tx += want_x - b.taken_ux;
      ty += want_y - b.taken_uy;
      b.taken_ux = want_x;
      b.taken_uy = want_y;
      b.taken = upto;
    }
    if (b.taken < 1.0f) break;
    head_ = (head_ + 1) % kRing;
    --size_;
  }
  Count(&Stats::taken_x, &Stats::taken_y, tx, ty);
  // [mousehz] Counts as a float; what a float can't hold (over 65,536 counts in one take) waits for the next take, so
  // the floats handed out add up to the units taken and never drift.
  const double want_x = double(tx) + out_carry_x_, want_y = double(ty) + out_carry_y_;
  const float fx = float(want_x / double(kUnitsPerCount)), fy = float(want_y / double(kUnitsPerCount));
  out_carry_x_ = want_x - double(fx) * double(kUnitsPerCount);
  out_carry_y_ = want_y - double(fy) * double(kUnitsPerCount);
  *out_dx = fx;
  *out_dy = fy;
}

void MotionQueue::Clear() {
  std::lock_guard lock(mutex_);
  int64_t cx = whole_ux_, cy = whole_uy_;
  for (size_t i = 0; i < size_; ++i) {
    const Batch& b = ring_[(head_ + i) % kRing];
    cx += b.ux - b.taken_ux;
    cy += b.uy - b.taken_uy;
  }
  Count(&Stats::cleared_x, &Stats::cleared_y, cx, cy);
  whole_ux_ = whole_uy_ = 0;
  // Nothing of the cleared motion comes back: neither a fraction Add carried (finer-than-a-unit input) nor one Take
  // carried (a float's rounding).
  in_carry_x_ = in_carry_y_ = 0.0;
  out_carry_x_ = out_carry_y_ = 0.0;
  head_ = size_ = 0;
}

unsigned long MotionQueue::Folded() const {
  std::lock_guard lock(mutex_);
  return folded_;
}

void MotionQueue::SetJoin(bool join) {
  std::lock_guard lock(mutex_);
  join_ = join;
}

double MotionQueue::BatchIntervalNs() const {
  std::lock_guard lock(mutex_);
  return batch_interval_ns_;
}

MotionQueue::Stats MotionQueue::GetStats() const {
  std::lock_guard lock(mutex_);
  return stats_;
}

void TurnFromCounts(const Turn& t, float dx, float dy, float* yaw_delta, float* pitch_delta) {
  double sens = t.sensitivity;
  if (t.zoom_ratio < 0.999) sens *= t.zoom_ratio * t.zoom_sensitivity;
  sens *= t.multiplier;
  const double invert = t.invert ? -1.0 : 1.0;
  *yaw_delta = -static_cast<float>(dx * sens * t.scale_x * t.m_yaw);
  *pitch_delta = static_cast<float>(dy * sens * t.scale_y * t.m_pitch * invert);
}

double ZoomRatio(double fov, double base_fov) {
  const double ratio = (base_fov > 1.0 && fov > 0.0) ? fov / base_fov : 1.0;
  return std::clamp(ratio, 0.05, 1.0);
}

}  // namespace inputkit::mouse
