// cod3 - the mouse's test switches (see game/mouse_test.h). [rexglue-native thread2 mousehz] 2026-12-01.

#include "game/mouse_test.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#if defined(_WIN32)
#include <windows.h>
#else
#include <time.h>
#endif

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/system/kernel_state.h>

#include "game/addresses.h"
#include "game/guest.h"
#include "game/keybinds/binds.h"
#include "game/mouse_filter.h"
#include "inputkit/mouse.h"

REXCVAR_DEFINE_STRING(cod3_test_mouse_feed, "", "cod3/Debug",
                      "Test only: SDL mouse motion pushed at a set rate, segments joined with '|', each "
                      "\"at=SECONDS,hz=RATE,events=N,dx=COUNTS,dy=COUNTS,burst=B,which=ID\" (at: seconds after the "
                      "window appears; burst: events pushed together; which: the mouse's id, 1 and 2 for two mice). "
                      "E.g. \"at=60,hz=16000,events=48000,dx=1|at=70,hz=1000,events=48000,dx=-1\"; empty: none");
REXCVAR_DEFINE_BOOL(cod3_debug_mouse_audit, false, "cod3/Debug",
                    "Test only: a log line a second on the mouse's path (events, the filter, the motion queue's "
                    "counts, SDL's queue, the view angles)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_STRING(cod3_test_hitch_ms, "", "cod3/Debug",
                      "Test only: the game thread waits MS milliseconds once at SECONDS after the window appears, "
                      "\"SECONDS:MS|...\" (at most 30000 ms each; [mousehitch] was 15000, raised for the 20 s row past the 15 s hang cap), e.g. \"65:300|75:10000\"; empty: none");
// [rexglue-native thread2 mousehitch] 2026-12-07 the matrix and hitch runs (helpers/mousehz/matrix/HITCH.md): the run
// windows open in the background on the owner's desktop, so HasFocus() was false and the mouse was never held (the
// 12-07 smoke run: filter "consuming false", taken 0 of 15000 counts). This holds it without focus and grabs nothing.
REXCVAR_DEFINE_BOOL(cod3_test_mouse_virtual_capture, false, "cod3/Debug",
                    "Test only: hold the mouse for aiming without the window's focus and without grabbing the "
                    "pointer (the motion filter and MouseLook as when captured; the pointer stays free)");
REXCVAR_DECLARE(bool, cod3_mouse_event_filter);  // game/mouse_filter.cpp

// [rexglue-native thread2 mouse8k] 2026-12-07 (coordinator: the 1 ms join behind a command-line or environment switch,
// on by default, never F2): read only from the command line or the environment (REX_COD3_MOUSE_QUEUE_LEGACY), as
// cod3_mouse_resample's test value is (mouse_look.cpp KeepMouseResampleOn). A true set from F2's console, the ~
// console or the settings file is ignored. It no longer brings back the ring's drop: a full ring always folds.
REXCVAR_DEFINE_BOOL(cod3_mouse_queue_legacy, false, "cod3/Debug",
                    "Test only (A/B), command line or environment only: the mouse's motion queue batches as before "
                    "2026-12-01 (a batch per mouse report instead of one a millisecond); false: the join is on");

namespace cod3::mousetest {
namespace {

using Clock = std::chrono::steady_clock;

std::atomic<int64_t> g_start_ns{0};      // the first UI frame: "the window appears"
std::atomic<uint32_t> g_window_id{0};    // the game window's SDL id, for pushed events
std::atomic<bool> g_audit_now{false};    // the feed asks for an audit line at a segment's end

bool FilterSwitch() { return REXCVAR_GET(cod3_mouse_event_filter); }

int64_t NowNs() { return Clock::now().time_since_epoch().count(); }
double SecondsSinceStart() {
  const int64_t s = g_start_ns.load(std::memory_order_relaxed);
  return s ? double(NowNs() - s) / 1e9 : 0.0;
}

// ---- cod3_test_mouse_feed ------------------------------------------------------------------------------------
struct Segment {
  double at = 0.0;
  double hz = 1000.0;
  int64_t events = 0;
  float dx = 1.0f, dy = 0.0f;
  int burst = 1;
  uint32_t which = 1;
};

std::vector<Segment> ParseFeed(const std::string& spec) {
  std::vector<Segment> out;
  size_t pos = 0;
  while (pos <= spec.size()) {
    const size_t bar = spec.find('|', pos);
    const std::string seg = spec.substr(pos, bar == std::string::npos ? std::string::npos : bar - pos);
    pos = bar == std::string::npos ? spec.size() + 1 : bar + 1;
    if (seg.empty()) continue;
    Segment s;
    size_t p = 0;
    while (p <= seg.size()) {
      const size_t comma = seg.find(',', p);
      const std::string kv = seg.substr(p, comma == std::string::npos ? std::string::npos : comma - p);
      p = comma == std::string::npos ? seg.size() + 1 : comma + 1;
      const size_t eq = kv.find('=');
      if (eq == std::string::npos) continue;
      const std::string k = kv.substr(0, eq);
      const double v = std::strtod(kv.c_str() + eq + 1, nullptr);
      if (k == "at") s.at = v;
      else if (k == "hz") s.hz = std::clamp(v, 1.0, 64000.0);
      else if (k == "events") s.events = int64_t(std::clamp(v, 0.0, 20'000'000.0));
      else if (k == "dx") s.dx = float(v);
      else if (k == "dy") s.dy = float(v);
      else if (k == "burst") s.burst = int(std::clamp(v, 1.0, 4096.0));
      else if (k == "which") s.which = uint32_t(std::clamp(v, 1.0, 1000.0));
    }
    if (s.events == 0) s.events = int64_t(s.hz * 2.0);
    out.push_back(s);
  }
  return out;
}

// Its own thread, ended by its last segment (a segment is at most 20 M events; the run's own time limit ends it too).
void Feed(std::vector<Segment> segments) {
  for (size_t n = 0; n < segments.size(); ++n) {
    const Segment& s = segments[n];
    while (SecondsSinceStart() < s.at) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    const int64_t period = int64_t(1e9 / s.hz), t0 = NowNs();
    uint64_t handed = 0, queued = 0, failed = 0;
    for (int64_t i = 0; i < s.events;) {
      const int64_t due = t0 + i * period;
      for (int64_t left = due - NowNs(); left > 0; left = due - NowNs()) {
        if (left > 300'000) std::this_thread::sleep_for(std::chrono::microseconds(100));
        else std::this_thread::yield();
      }
      for (int b = 0; b < s.burst && i < s.events; ++b, ++i) {
        SDL_Event e{};
        e.type = SDL_EVENT_MOUSE_MOTION;
        e.motion.windowID = g_window_id.load(std::memory_order_relaxed);
        e.motion.which = kFeedMouseBase + s.which;  // [mousehitch] tagged: IsFeedMouse
        e.motion.xrel = s.dx;
        e.motion.yrel = s.dy;
        SDL_ClearError();
        if (SDL_PushEvent(&e)) {
          ++queued;
        } else if (SDL_GetError()[0] == '\0') {
          ++handed;  // kept out of the queue by the filter (handed to MouseLook)
        } else {
          ++failed;  // "Event queue is full"
        }
      }
    }
    const double secs = double(NowNs() - t0) / 1e9;
    REXLOG_INFO("cod3: test mouse feed: segment {} of {} done: {} events of ({}, {}) counts at {:.0f} Hz (burst {}, "
                "mouse {}) in {:.3f} s = {:.0f} a second; handed over by the filter {}, through SDL's queue {}, "
                "lost to a full queue {}; counts sent x {:.2f} y {:.2f}",
                n + 1, segments.size(), s.events, s.dx, s.dy, s.hz, s.burst, s.which, secs,
                secs > 0 ? double(s.events) / secs : 0.0, handed, queued, failed, double(s.dx) * double(s.events),
                double(s.dy) * double(s.events));
    g_audit_now.store(true, std::memory_order_relaxed);
  }
}

// ---- cod3_debug_mouse_audit ----------------------------------------------------------------------------------
double ThreadCpuMs() {
#if defined(_WIN32)
  FILETIME c, e, k, u;
  if (!GetThreadTimes(GetCurrentThread(), &c, &e, &k, &u)) return 0.0;
  const auto t = [](const FILETIME& f) { return (uint64_t(f.dwHighDateTime) << 32) | f.dwLowDateTime; };
  return double(t(k) + t(u)) / 1e4;  // 100 ns units
#else
  timespec ts{};
  clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
  return double(ts.tv_sec) * 1e3 + double(ts.tv_nsec) / 1e6;
#endif
}

void Audit() {
  static double last_cpu = ThreadCpuMs();
  static int64_t last_ns = NowNs();
  static uint64_t last_takes = 0;
  const auto f = mousefilter::Read();
  const auto q = inputkit::mouse::GlobalStats();
  const double u = double(inputkit::mouse::MotionQueue::kUnitsPerCount);
  const int queued = SDL_PeepEvents(nullptr, 0, SDL_PEEKEVENT, SDL_EVENT_FIRST, SDL_EVENT_LAST);
  float yaw = 0.0f, pitch = 0.0f;
  uint32_t player = binds::kNoKeyboardClient;
  auto* ks = rex::system::kernel_state();
  if (uint8_t* base = ks && ks->memory() ? ks->memory()->virtual_membase() : nullptr) {
    player = binds::KeyboardClient(base);
    if (player < 4) {
      const uint32_t angles = addr::kClientActive + player * addr::kClientActiveStride + addr::kViewAnglesOffset;
      pitch = guest::ReadF32(base, angles + 0);
      yaw = guest::ReadF32(base, angles + 4);
    }
  }
  const int64_t now = NowNs();
  const double cpu = ThreadCpuMs(), secs = std::max(1e-9, double(now - last_ns) / 1e9);
  REXLOG_INFO("cod3: mouse audit: t {:.1f} s | filter on {} consuming {} motion {} handed {} summaries {} streams "
              "out {} sink {:.0f} ns | queue adds {} batches {} full {} takes/s {:.0f} in x {:.4f} y {:.4f} taken x "
              "{:.4f} y {:.4f} folded x {:.4f} dropped x {:.4f} y {:.4f} cleared x {:.4f} y {:.4f} legacy {} | SDL "
              "queued {} | UI thread {:.1f} ms/s | player {} yaw {:.5f} pitch {:.5f}",
              SecondsSinceStart(), FilterSwitch(), mousefilter::Consuming(),
              f.motion_seen, f.handed_over, f.summaries, f.streams_kept_out,
              f.timed ? double(f.timed_ns) / double(f.timed) : 0.0, q.adds, q.batches, q.full,
              double(q.takes - last_takes) / secs, double(q.in_x) / u, double(q.in_y) / u, double(q.taken_x) / u,
              double(q.taken_y) / u, double(q.folded_x) / u, double(q.dropped_x) / u, double(q.dropped_y) / u,
              double(q.cleared_x) / u, double(q.cleared_y) / u, inputkit::mouse::LegacyForTests(), queued,
              (cpu - last_cpu) / secs, player, yaw, pitch);
  last_cpu = cpu, last_ns = now, last_takes = q.takes;
}

// ---- cod3_test_hitch_ms --------------------------------------------------------------------------------------
struct Hitch {
  double at;
  int ms;
  bool done;
};
std::mutex g_hitch_mutex;
std::vector<Hitch> g_hitches;
bool g_hitches_read = false;

}  // namespace

void UiTick() {
  if (g_start_ns.load(std::memory_order_relaxed) == 0) g_start_ns.store(NowNs(), std::memory_order_relaxed);
  if (g_window_id.load(std::memory_order_relaxed) == 0) {
    int count = 0;
    if (SDL_Window** windows = SDL_GetWindows(&count)) {
      if (count > 0) g_window_id.store(SDL_GetWindowID(windows[0]), std::memory_order_relaxed);
      SDL_free(windows);
    }
  }
  {  // [mouse8k] the join's A/B switch counts only from the command line or the environment
    const auto source = rex::cvar::GetFlagSource("cod3_mouse_queue_legacy");
    const bool test_source =
        source == rex::cvar::Source::kCommandLine || source == rex::cvar::Source::kEnvironment;
    inputkit::mouse::SetLegacyForTests(test_source && REXCVAR_GET(cod3_mouse_queue_legacy));
  }
  static bool feed_started = false;
  if (!feed_started) {
    feed_started = true;
    const std::string spec = REXCVAR_GET(cod3_test_mouse_feed);
    if (!spec.empty()) {
      auto segments = ParseFeed(spec);
      REXLOG_INFO("cod3: test mouse feed: {} segments (cod3_test_mouse_feed)", segments.size());
      std::thread(Feed, std::move(segments)).detach();
    }
  }
  static int64_t last_audit = 0;
  const int64_t now = NowNs();
  if (g_audit_now.exchange(false, std::memory_order_relaxed) ||
      (REXCVAR_GET(cod3_debug_mouse_audit) && now - last_audit >= 1'000'000'000)) {
    last_audit = now;
    Audit();
  }
}

bool VirtualCapture() { return REXCVAR_GET(cod3_test_mouse_virtual_capture); }
bool IsFeedMouse(unsigned id) { return id > kFeedMouseBase && id <= kFeedMouseBase + 1000u; }

void GuestTick() {
  std::unique_lock lock(g_hitch_mutex);
  if (!g_hitches_read) {
    g_hitches_read = true;
    const std::string spec = REXCVAR_GET(cod3_test_hitch_ms);
    size_t pos = 0;
    while (pos < spec.size()) {
      const size_t bar = spec.find('|', pos);
      const std::string one = spec.substr(pos, bar == std::string::npos ? std::string::npos : bar - pos);
      pos = bar == std::string::npos ? spec.size() : bar + 1;
      const size_t colon = one.find(':');
      if (colon == std::string::npos) continue;
      g_hitches.push_back({std::strtod(one.c_str(), nullptr),
                           std::clamp(std::atoi(one.c_str() + colon + 1), 0, 30000), false});
    }
  }
  if (g_hitches.empty() || g_start_ns.load(std::memory_order_relaxed) == 0) return;
  const double t = SecondsSinceStart();
  for (Hitch& h : g_hitches) {
    if (h.done || t < h.at) continue;
    h.done = true;
    lock.unlock();
    REXLOG_INFO("cod3: test hitch: the game thread waits {} ms at {:.2f} s (cod3_test_hitch_ms)", h.ms, t);
    std::this_thread::sleep_for(std::chrono::milliseconds(h.ms));
    return;
  }
}

}  // namespace cod3::mousetest
