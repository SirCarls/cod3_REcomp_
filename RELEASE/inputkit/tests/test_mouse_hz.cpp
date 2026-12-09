// inputkit - the mouse at any polling rate and any frame rate (owner 2026-12-01: "Just wanna make sure the mouse hz
// doesn't cause ANY problems", "check for up to 16k hz"). [rexglue-native thread2 mousehz M1]
//
// A window hands the queue one Add per SDL event. Here a mouse reports at 125 Hz to 16 kHz (and two 16 kHz mice
// together), the events reach the queue either one by one or in bursts (an event loop that runs every 1 or 4 ms), and
// the game takes once a frame at 5, 20, 30, 60, 144, 300 and 1000 fps, with one hitch of 0, 100, 300 or 1000 ms in
// the middle. Each case checks, in the queue's own units (1/256 count):
//   - the motion taken is exactly the motion added (whole counts, signed random counts, and 1/256ths);
//   - the queue's own counts agree (in == taken; nothing cleared or dropped);
//   - at 144 fps and up, without a hitch, every frame still turns by its own share (the reason for resampling).
// SetLegacyForTests(true) runs the same cases on the queue as it was before 2026-12-01 and prints what it lost (the
// table in helpers/mousehz/MOUSEHZ.md); those cases are not failures, they are the before.
#include "inputkit/inputkit.h"
#include "inputkit/mouse.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <algorithm>
#include <atomic>
#include <thread>
#include <vector>

using namespace inputkit::mouse;

namespace {

int checks = 0, failures = 0;

void Check(bool ok, const char* what, int hz, double fps, int stall_ms, int pump_ms, int pattern) {
  ++checks;
  if (!ok) {
    ++failures;
    std::printf("FAILED: %s (%d Hz, %.0f fps, hitch %d ms, delivery every %d ms, pattern %d)\n", what, hz, fps,
                stall_ms, pump_ms, pattern);
  }
}

enum Pattern { kOnes = 0, kSignedRandom = 1, kSixteenths = 2 };

struct Result {
  int64_t in_x = 0, in_y = 0, taken_x = 0, taken_y = 0;  // units
  double spread = 0;  // frame-to-frame spread of the turn a second (middle second, no hitch)
  MotionQueue::Stats stats;
};

// `hz` reports a second for 2 s from each of `mice` mice (the second one half a period later). `pump_ns` 0: each
// event is added when it happens; else at the next multiple of pump_ns (a burst). Frames take every 1/fps s; the
// first frame after 0.5 s lasts `stall_ns` longer.
Result Run(int hz, int mice, double fps, int64_t stall_ns, int64_t pump_ns, Pattern pattern) {
  MotionQueue q;
  Result r;
  const int64_t period = int64_t(1e9 / hz), motion_end = 2'000'000'000;
  struct Event {
    int64_t at;
    float dx, dy;
  };
  std::vector<Event> events;
  uint64_t k = 0x9E3779B97F4A7C15ULL ^ uint64_t(hz) ^ (uint64_t(pattern) << 40);
  for (int m = 0; m < mice; ++m) {
    for (int64_t t = int64_t(m) * period / 2 + 1000; t < motion_end; t += period) {
      Event e{t, 1.0f, 0.0f};
      if (pattern == kSignedRandom) {
        k = k * 6364136223846793005ULL + 1442695040888963407ULL;
        e.dx = float(int((k >> 33) % 9) - 3);  // -3 .. 5
        e.dy = float(int((k >> 45) % 7) - 3);  // -3 .. 3
      } else if (pattern == kSixteenths) {
        k = k * 6364136223846793005ULL + 1442695040888963407ULL;
        e.dx = float(int((k >> 33) % 512)) / 256.0f;  // Wayland's 1/256ths
        e.dy = -float(int((k >> 45) % 300)) / 256.0f;
      }
      if (pump_ns > 0) e.at = (e.at + pump_ns - 1) / pump_ns * pump_ns;
      events.push_back(e);
    }
  }
  if (mice > 1) {
    std::vector<Event> sorted(events.size());
    // merge the two mice's streams by arrival (each already in order)
    const size_t half = events.size() / 2;
    size_t a = 0, b = half, o = 0;
    while (a < half || b < events.size())
      sorted[o++] = (b >= events.size() || (a < half && events[a].at <= events[b].at)) ? events[a++] : events[b++];
    events.swap(sorted);
  }
  for (const Event& e : events) {
    r.in_x += std::llround(double(e.dx) * MotionQueue::kUnitsPerCount);
    r.in_y += std::llround(double(e.dy) * MotionQueue::kUnitsPerCount);
  }
  const int64_t frame = int64_t(1e9 / fps);
  size_t next = 0;
  int64_t now = frame;
  bool stalled = false;
  std::vector<double> rates;
  const int64_t drain_until = motion_end + stall_ns + 1'000'000'000;
  while (true) {
    while (next < events.size() && events[next].at <= now) {
      q.Add(events[next].dx, events[next].dy, events[next].at, true);
      ++next;
    }
    float dx = 0, dy = 0;
    q.Take(now, &dx, &dy);
    r.taken_x += std::llround(double(dx) * MotionQueue::kUnitsPerCount);
    r.taken_y += std::llround(double(dy) * MotionQueue::kUnitsPerCount);
    if (stall_ns == 0 && now > 500'000'000 && now < 1'500'000'000) rates.push_back(double(dx) / (double(frame) / 1e9));
    if (now >= drain_until) break;
    int64_t step = frame;
    if (!stalled && now > 500'000'000) {
      step += stall_ns;
      stalled = true;
    }
    now += step;
  }
  if (!rates.empty()) {
    double mean = 0, var = 0;
    for (double v : rates) mean += v;
    mean /= double(rates.size());
    for (double v : rates) var += (v - mean) * (v - mean);
    r.spread = mean != 0 ? std::sqrt(var / double(rates.size())) / std::fabs(mean) : 0;
  }
  r.stats = q.GetStats();
  return r;
}


// [coordinator 2026-12-01, BRO's 47,999.9999] 48,000 one-count reports in, and exactly 48,000 counts out of the floats
// Take hands over, summed as a game would (here in double; the game adds each take's float). `mice` mice share the
// 48,000 reports; `stall_ns`: one frame that long after the first second (a hitch or a load: no Take meanwhile).
double Take48k(int hz, int mice, double fps, int64_t stall_ns) {
  MotionQueue q;
  const int64_t period = int64_t(1e9 / hz), frame = int64_t(1e9 / fps);
  const int64_t total = 48000;
  std::vector<int64_t> at;
  at.reserve(total);
  for (int64_t i = 0; i < total; ++i) at.push_back(1000 + (i / mice) * period + (i % mice) * (period / 2));
  double sum = 0;
  size_t next = 0;
  bool stalled = false;
  int64_t now = frame;
  const int64_t end = at.back() + stall_ns + 1'000'000'000;
  while (true) {
    while (next < at.size() && at[next] <= now) {
      q.Add(1.0f, 0.0f, at[next], true);
      ++next;
    }
    float dx = 0, dy = 0;
    q.Take(now, &dx, &dy);
    sum += double(dx);
    if (now >= end) break;
    int64_t step = frame;
    if (!stalled && now > 1'000'000'000) step += stall_ns, stalled = true;
    now += step;
  }
  return sum;
}

}  // namespace

int main() {
  const int rates[] = {125, 500, 1000, 2000, 4000, 8000, 16000};
  const double fpss[] = {5, 20, 30, 60, 144, 300, 1000};
  const int stalls_ms[] = {0, 100, 300, 1000};
  const int pumps_ms[] = {0, 1, 4};
  // The new queue: every count arrives, at every rate, frame rate, hitch and delivery.
  SetLegacyForTests(false);
  double worst_spread = 0;
  for (int mice = 1; mice <= 2; ++mice) {
    for (int hz : rates) {
      if (mice == 2 && hz != 16000) continue;  // two 16 kHz mice in one ring (split screen's worst case)
      for (double fps : fpss) {
        for (int stall : stalls_ms) {
          for (int pump : pumps_ms) {
            for (Pattern p : {kOnes, kSignedRandom, kSixteenths}) {
              const Result r = Run(hz, mice, fps, int64_t(stall) * 1'000'000, int64_t(pump) * 1'000'000, p);
              Check(r.taken_x == r.in_x && r.taken_y == r.in_y, "every unit taken, exactly", hz * mice, fps, stall,
                    pump, p);
              Check(r.stats.in_x == r.in_x && r.stats.in_y == r.in_y && r.stats.taken_x == r.in_x &&
                        r.stats.taken_y == r.in_y && r.stats.cleared_x == 0 && r.stats.dropped_x == 0,
                    "the queue's own counts", hz * mice, fps, stall, pump, p);
              // Resampling's purpose, kept: at high frame rates each frame turns by its share. A 125 or 500 Hz
              // mouse at 1000 fps, or 4 ms bursts above 144 fps, can't be even by nature (a report every 2-8 ms);
              // those are reported, not checked.
              if (stall == 0 && p == kOnes && pump <= 1 && fps >= 144 && fps <= 300 && hz >= 1000) {
                Check(r.spread < 0.10, "an even turn from frame to frame", hz * mice, fps, stall, pump, p);
                worst_spread = std::max(worst_spread, r.spread);
              }
            }
          }
        }
      }
    }
  }
  std::printf("new queue: worst frame-to-frame spread (>=1 kHz, 144-300 fps, delivery <=1 ms): %.1f%%\n",
              worst_spread * 100);
  // A batch per ~1 ms: a minute of 16 kHz motion never taken stays in 256 batches plus the whole sum, all of it.
  {
    MotionQueue q;
    for (int64_t i = 0; i < 16000 * 60; ++i) q.Add(1, -1, 1'000'000 + i * 62'500, true);
    float dx = 0, dy = 0;
    q.Take(int64_t(100) * 1'000'000'000, &dx, &dy);
    Check(dx == 960000.0f && dy == -960000.0f, "a minute at 16 kHz never taken, then all of it", 16000, 0, 60000, 0,
          0);
    const MotionQueue::Stats s = q.GetStats();
    Check(s.batches < 70000 && s.full > 0, "about a batch a millisecond", 16000, 0, 60000, 0, 0);
  }
  // Finer than a unit (an acceleration curve's output): the carried rest keeps the total within half a unit.
  {
    MotionQueue q;
    double want = 0;
    for (int i = 0; i < 100000; ++i) {
      const float d = 0.37f + 0.001f * float(i % 7);
      want += d;
      q.Add(d, 0, 1'000'000 + int64_t(i) * 62'500, true);
    }
    float dx = 0, dy = 0;
    q.Take(int64_t(100) * 1'000'000'000, &dx, &dy);
    Check(std::fabs(double(dx) - want) <= 0.5 / MotionQueue::kUnitsPerCount + 1e-9 * want, "finer than a unit",
          16000, 0, 0, 0, 0);
  }
  // [coordinator] 48,000 counts in, exactly 48,000 out: every rate x every cap (uncapped as 1000 fps), with no hitch,
  // a 300 ms hitch and a 10 s load (BRO's load case: no Take for 10 s while a 16 kHz mouse sends 160,000 reports'
  // worth; here 48,000 reports), and two mice.
  {
    int exact = 0, cases = 0;
    for (int mice = 1; mice <= 2; ++mice) {
      for (int hz : rates) {
        if (mice == 2 && hz != 16000) continue;
        for (double fps : {5.0, 20.0, 30.0, 60.0, 144.0, 1000.0}) {
          for (int64_t stall : {int64_t(0), int64_t(300'000'000), int64_t(10'000'000'000)}) {
            const double got = Take48k(hz, mice, fps, stall);
            ++cases;
            if (got == 48000.0) ++exact;
            Check(got == 48000.0, "48,000 counts in, exactly 48,000 out", hz * mice, fps, int(stall / 1'000'000), 0,
                  0);
          }
        }
      }
    }
    std::printf("48,000 counts: %d of %d cases exactly 48,000 (rates 125 Hz-16 kHz, 2 x 16 kHz; 5-1000 fps; "
                "hitch 0 / 300 ms / 10 s load)\n", exact, cases);
  }
  // BRO's load case at full length: 10 s of 16 kHz with no Take (160,000 reports), then frames again: all of it.
  {
    MotionQueue q;
    for (int64_t i = 0; i < 160000; ++i) q.Add(1, 0, 1'000'000 + i * 62'500, true);
    float dx = 0, dy = 0;
    double sum = 0;
    for (int f = 0; f < 100; ++f) {
      q.Take(int64_t(10'001'000'000) + int64_t(f) * 16'666'667, &dx, &dy);
      sum += dx;
    }
    Check(sum == 160000.0, "a 10 s load at 16 kHz with no take: all 160,000 counts after it", 16000, 60, 10000, 0, 0);
  }
  // BRO's API: Folded() counts full rings ([mouse8k] always folded: no switch drops); and the C wrappers.
  {
    MotionQueue q;
    q.SetJoin(false);  // a batch per Add, so 1000 Adds fill the 256-batch ring
    for (int i = 0; i < 1000; ++i) q.Add(1, 0, 1'000'000 + int64_t(i) * 1'000'000, true);
    float dx = 0, dy = 0;
    q.Take(int64_t(100) * 1'000'000'000, &dx, &dy);
    Check(dx == 1000.0f && q.Folded() == 744, "fold: all 1000, 744 folded", 1000, 0, 0, 0, 0);
    SetLegacyForTests(true);
    MotionQueue d;
    for (int i = 0; i < 1000; ++i) d.Add(1, 0, 1'000'000 + int64_t(i) * 1'000'000, true);
    d.Take(int64_t(100) * 1'000'000'000, &dx, &dy);
    SetLegacyForTests(false);
    Check(dx == 1000.0f && d.Folded() == 744 && d.GetStats().dropped_x == 0,
          "legacy test mode folds too: all 1000, none dropped", 1000, 0, 0, 0, 0);
    ik_motion* m = ik_motion_new();
    for (int i = 0; i < 20000; ++i) ik_motion_add(m, 1, 0, 1'000'000 + int64_t(i) * 62'500, 1);
    ik_motion_take(m, int64_t(100) * 1'000'000'000, &dx, &dy);
    Check(dx == 20000.0f, "the C wrappers", 16000, 0, 0, 0, 0);
    (void)ik_motion_folded(m);
    ik_motion_free(m);
  }
  // Thread safety: two mice added from two threads (an SDL filter on Windows' raw-input thread, and a second one)
  // while a third takes, 16 kHz each for 2 s of their own clock: every count arrives once.
  {
    MotionQueue q;
    std::atomic<bool> go{false};
    auto mouse = [&](int64_t offset) {
      while (!go.load()) {
      }
      for (int64_t i = 0; i < 32000; ++i) q.Add(1, -1, 1'000'000 + offset + i * 62'500, true);
    };
    std::thread a(mouse, 0), b(mouse, 31'250);
    double sx = 0, sy = 0;
    go.store(true);
    for (int f = 0; f < 4000; ++f) {
      float dx = 0, dy = 0;
      q.Take(int64_t(f) * 1'000'000, &dx, &dy);
      sx += dx, sy += dy;
    }
    a.join();
    b.join();
    float dx = 0, dy = 0;
    q.Take(int64_t(100) * 1'000'000'000, &dx, &dy);
    sx += dx, sy += dy;
    Check(sx == 64000.0 && sy == -64000.0, "two threads adding, one taking: every count once", 32000, 1000, 0, 0, 0);
  }
  // [input-port review] Clear drops every carried fraction too: motion after a Clear carries nothing of the old.
  {
    MotionQueue q;
    q.Add(0.45f / 256.0f, -0.45f / 256.0f, 1'000'000, true);  // under half a unit: only Add's carry holds it
    q.Clear();
    // 0.1 unit more than a count: with the old 0.45 still carried it would round up to a unit more.
    q.Add(1.0f + 0.1f / 256.0f, -1.0f - 0.1f / 256.0f, 2'000'000'000, true);
    float dx = 0, dy = 0;
    q.Take(int64_t(100) * 1'000'000'000, &dx, &dy);
    Check(dx == 1.0f && dy == -1.0f, "after Clear: no old fraction (Add's carry)", 0, 0, 0, 0, 0);
    // Take's carry: a take too large for a float leaves a remainder; Clear drops it.
    MotionQueue r;
    r.Add(16777216.0f, 0.0f, 1'000'000, false);  // 2^24 + 1 counts in all: not a float, so a take hands out 2^24
    r.Add(1.0f, 0.0f, 1'000'001, false);         // and carries the 1 to the next take
    r.Take(2'000'000, &dx, &dy);
    Check(dx == 16777216.0f, "a take too large for a float carries the rest", 0, 0, 0, 0, 0);
    r.Clear();
    r.Add(2.0f, 0.0f, 3'000'000, false);
    r.Take(4'000'000, &dx, &dy);
    Check(dx == 2.0f, "after Clear: no old fraction (Take's carry)", 0, 0, 0, 0, 0);
  }
  // Legacy test mode (SetLegacyForTests(true): a batch per Add, the old gap statistics): [mouse8k] its full ring folds
  // too, so it loses nothing either; only its timing differs (the join's A/B).
  SetLegacyForTests(true);
  std::printf("legacy batching (a batch per report), share of motion lost, steady motion, no hitch / 300 ms hitch:\n");
  std::printf("%-8s", "Hz");
  for (double fps : fpss) std::printf("%14.0f", fps);
  std::printf("\n");
  bool legacy_lost_somewhere = false;
  for (int mice = 1; mice <= 2; ++mice) {
    for (int hz : rates) {
      if (mice == 2 && hz != 16000) continue;
      std::printf("%-8s", (std::to_string(hz * mice) + (mice == 2 ? "*" : "")).c_str());
      for (double fps : fpss) {
        const Result a = Run(hz, mice, fps, 0, 0, kOnes);
        const Result b = Run(hz, mice, fps, 300'000'000, 0, kOnes);
        const double la = 100.0 * double(a.in_x - a.taken_x) / double(a.in_x);
        const double lb = 100.0 * double(b.in_x - b.taken_x) / double(b.in_x);
        if (la > 0 || lb > 0) legacy_lost_somewhere = true;
        std::printf("   %4.1f / %4.1f", la, lb);
      }
      std::printf("\n");
    }
  }
  SetLegacyForTests(false);
  Check(!legacy_lost_somewhere, "legacy batching loses nothing either (the fold has no switch)", 0, 0, 0, 0, 0);
  std::printf("inputkit mouse hz: %d checks, %d failed\n", checks, failures);
  return failures != 0;
}
