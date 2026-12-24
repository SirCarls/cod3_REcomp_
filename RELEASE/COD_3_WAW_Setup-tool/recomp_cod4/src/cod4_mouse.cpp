// cod4 / cod4mp - aim with the mouse through the game's own mouse look (see cod4_mouse.h). [acct2-cod4]

#include "cod4_mouse.h"

#include "cod4_ads.h"  // [input-port] 2026-11-24 the turn while aiming down the sights

#include "cod4_f2.h"  // [f2-menus] the pointer is let go while the F2 window is open
#include "f2/f2_common.h"  // [f2-menus] 2026-11-11 f2::accel: mouse acceleration and the sensitivity randomizer inside the game
#include "inputkit/mouse.h"  // [input-port] the motion queue (cod4_mouse_resample)

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>  // [f2-menus] the test mouse
#include <utility>
#include <vector>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>

#ifdef COD4_MP
#include "generated/default_mp/cod4mp_pch.h"
#else
#include "generated/default/cod4_pch.h"
#endif

// [acct2-cod4] On by default from 2026-11-07 21:43: mousetest2 measured 0.110 degrees of yaw a count (m_yaw 0.022 x
// sensitivity 5) at frame times of 10 to 30 ms alike, so the turn doesn't depend on the frame rate.
REXCVAR_DEFINE_BOOL(cod4_mouse_look, true, "cod4",
                    "Aim with the mouse through the game's own mouse look (its sensitivity, m_yaw, m_pitch and "
                    "m_filter), the pointer held during gameplay; off: the SDK's mouse-to-right-stick (mnk_mouse)");
REXCVAR_DEFINE_STRING(cod4_debug_mouse, "", "cod4",
                      "Debug: mouse counts \"dx,dy\" added at every read, as if the mouse moved (a turn test without "
                      "a mouse); once a second the log shows what the game made of them and how far CL_MouseMove "
                      "turned the view");
// [f2-menus] 2026-11-11 04:00 (owner 03:24: "just so we are clear FPS cannot affect mouse input."): a test mouse
// that sends events at its own rate, for the check that the frame rate has no part in the mouse.
REXCVAR_DEFINE_STRING(cod4_debug_mouse_events, "", "cod4",
                      "Debug: a test mouse \"dx,dy,hz\": dx,dy counts hz times a second from a thread of its own, as "
                      "a mouse sends them whatever the game draws; once a second the log shows the counts handed to "
                      "the game");

// [input-port] 2026-11-24 (owner: "make the controller module from our cod3 project work in the others ... Same goes
// with how the mouse works"): Call of Duty 3's cod3_mouse_resample (on there since 2026-11-02, the owner confirmed the
// smoother turning). The window hands the mouse's motion over in batches, as often as it runs its event loop; above
// that rate some usercmds got no counts and the next a whole batch, an uneven turn. With this on, each batch is
// spread over the time since the one before (at most 8 ms) and each read gets its share (inputkit::mouse::
// MotionQueue): every count still reaches the game, at most one batch interval (8 ms) later.
REXCVAR_DEFINE_BOOL(cod4_mouse_resample, true, "cod4",
                    "Even mouse turning at high frame rates: the mouse's motion is spread over the time it arrived in, "
                    "so every frame turns by its share (up to a few milliseconds later); off: each read takes what "
                    "arrived since the last one")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DECLARE(bool, mnk_mode);

// [waw-decomp] 2026-12-08 mouse8k m1: the 8 kHz proof's log (MouseAudit below; console or toml only, no F2 row)
REXCVAR_DEFINE_BOOL(cod4_debug_mouse_audit, false, "cod4",
                    "Debug: log the mouse counts added, taken and handed to the game once a second (no F2 row)");

namespace cod4::mouse {

namespace {

using Clock = std::chrono::steady_clock;

// The game read mouse counts this recently: gameplay. A menu or a load stops the reads for longer.
constexpr int64_t kInGameWindowNs = 1'500'000'000;

std::atomic<int64_t> g_last_read_ns{0};
// Motion not yet handed to the game (window thread -> the game's reads). [input-port] 2026-11-24
inputkit::mouse::MotionQueue g_motion;
// [overnight-1215] 2026-12-15 A menu has the keys (the game's key catchers, read by the game's thread at each mouse
// read below). The PC game gives the mouse to the menu then and adds nothing to the counts; here the pointer stayed
// held and the view turned behind the pause menu, since the game goes on reading the mouse there. As World at War's
// port asks waw::keys::MenuTakesKeys.
std::atomic<const uint8_t*> g_base{nullptr};  // [overnight-1215] guest memory, set at the first read
bool MenuHasKeys();  // below, with the addresses

int64_t NowNs() { return Clock::now().time_since_epoch().count(); }

// [waw-decomp] 2026-12-08 mouse8k m1: the mouse's counts in and out, for the 8 kHz proof (console or toml only, no
// F2 row): added (each event, after f2_accel, into the queue), taken (what the queue gave each read), written (whole
// counts handed to the game, the test mouse's included) and the carry; once a second while anything moves. Sum in,
// sum out: added = taken + what the queue still holds, taken = written + carry.
namespace {
struct MouseAudit {
  std::mutex lock;
  double added_x = 0.0, added_y = 0.0, taken_x = 0.0, taken_y = 0.0, carry_x = 0.0, carry_y = 0.0;
  int64_t written_x = 0, written_y = 0, events = 0, reads = 0, last_log_ns = 0, logged_events = -1;
};
MouseAudit g_audit;
void AuditAdd(float dx, float dy) {
  if (!REXCVAR_GET(cod4_debug_mouse_audit)) return;
  std::lock_guard<std::mutex> hold(g_audit.lock);
  g_audit.added_x += dx;
  g_audit.added_y += dy;
  ++g_audit.events;
}
void AuditTake(float fx, float fy, float carry_x, float carry_y) {
  if (!REXCVAR_GET(cod4_debug_mouse_audit)) return;
  std::lock_guard<std::mutex> hold(g_audit.lock);
  g_audit.taken_x += fx;
  g_audit.taken_y += fy;
  g_audit.carry_x = carry_x;
  g_audit.carry_y = carry_y;
  ++g_audit.reads;
}
void AuditWritten(int32_t dx, int32_t dy, int64_t now_ns) {
  if (!REXCVAR_GET(cod4_debug_mouse_audit)) return;
  std::lock_guard<std::mutex> hold(g_audit.lock);
  MouseAudit& a = g_audit;
  a.written_x += dx;
  a.written_y += dy;
  if (now_ns - a.last_log_ns < 1000000000 || a.events == a.logged_events) return;
  a.last_log_ns = now_ns;
  a.logged_events = a.events;
  // [waw-decomp] 2026-12-14 and the queue's own totals, in its units: in = taken + cleared + waiting (cleared: dropped
  // on purpose by ClearMotion when the mouse is taken or let go; runs cod4-w144k8 and w20k8r lost 88 and 189 counts)
  const auto q = g_motion.GetStats();
  REXLOG_INFO("cod4: mouse queue: in {},{} taken {},{} cleared {},{} dropped {},{}", q.in_x, q.in_y, q.taken_x,
              q.taken_y, q.cleared_x, q.cleared_y, q.dropped_x, q.dropped_y);
  REXLOG_INFO("cod4: mouse audit: added {:.3f},{:.3f} ({} events) taken {:.3f},{:.3f} written {},{} carry "
              "{:.3f},{:.3f} reads {}", a.added_x, a.added_y, a.events, a.taken_x, a.taken_y, a.written_x,
              a.written_y, a.carry_x, a.carry_y, a.reads);
}
}  // namespace

void ClearMotion() { g_motion.Clear(); }

void AddMotion(float dx, float dy) {
  if (MenuHasKeys()) {  // [overnight-1215] the menu's motion, never the view's
    ClearMotion();
    return;
  }
  // [f2-menus] 2026-11-11 03:20 mouse acceleration and the sensitivity randomizer inside the game (f2_accel,
  // f2_sens_random; both off by default, and then this changes nothing): each mouse event's counts with the time
  // since the event before it, so a flick comes out the same at any frame rate. Mouse events come on one thread.
  {
    thread_local int64_t last_ns = 0;  // [f2-menus] 04:00 a thread's own: the test mouse has its own
    const int64_t now = NowNs();
    const double ms = last_ns ? double(now - last_ns) / 1e6 : 0.0;
    last_ns = now;
    f2::accel::Apply(&dx, &dy, ms);
  }
  AuditAdd(dx, dy);  // [waw-decomp] 2026-12-08 mouse8k m1
  g_motion.Add(dx, dy, NowNs(), REXCVAR_GET(cod4_mouse_resample));
}

// [f2-menus] 2026-11-11 04:00 cod4_debug_mouse_events: started once, at the first read that finds the setting.
std::atomic<bool> g_test_mouse_on{false};
void StartTestMouseOnce() {
  static std::atomic<bool> tried{false};
  if (tried.exchange(true)) return;
  const std::string text = REXCVAR_GET(cod4_debug_mouse_events);
  int dx = 0, dy = 0, hz = 0;
  if (text.empty() || std::sscanf(text.c_str(), "%d,%d,%d", &dx, &dy, &hz) != 3 || hz < 1 || hz > 8000) return;
  g_test_mouse_on.store(true, std::memory_order_relaxed);
  REXLOG_INFO("cod4: test mouse: {},{} counts {} times a second from its own thread", dx, dy, hz);
  std::thread([dx, dy, hz] {
    const auto period = std::chrono::nanoseconds(1'000'000'000LL / hz);
    auto next = std::chrono::steady_clock::now();
    for (;;) {
      next += period;
      std::this_thread::sleep_until(next);
      AddMotion(float(dx), float(dy));
    }
  }).detach();
}

bool InGame() { return NowNs() - g_last_read_ns.load(std::memory_order_relaxed) < kInGameWindowNs; }

}  // namespace

bool Enabled() { return REXCVAR_GET(cod4_mouse_look) && REXCVAR_GET(mnk_mode); }

// [f2-menus] 2026-11-11 00:50 for the F2 window (f2::SetLevelRuns), as waw::mouse::InGameplay.
bool InGameplay() { return InGame(); }

void Listener::OnMouseMove(rex::ui::MouseEvent& e) {
  UpdateCapture();
  // The motion is the game's alone while it holds the pointer: the SDK's driver doesn't turn the right stick too.
  float dx = 0.0f, dy = 0.0f;
  if (capture_.Motion(window, e, &dx, &dy)) AddMotion(dx, dy);
}

void Listener::OnMouseDown(rex::ui::MouseEvent& e) {
  (void)e;  // the buttons go on to the SDK's driver (fire, aim)
  UpdateCapture();
}

void Listener::UpdateCapture() {
  if (!window) return;
  const bool want = Enabled() && InGame() && !MenuHasKeys() &&
                    window->HasFocus() &&
                    cod4::f2ui::GameGetsInput();  // [f2-menus] not while the F2 window (or an SDK window) is in use
  // Motion from before the switch belongs to the menu, not to the view.
  if (capture_.Update(window, want, "cod4")) ClearMotion();
}

}  // namespace cod4::mouse

namespace {

// clientActive_t (CL_GetMouseMovement's r3): the two slots of counts and the one being filled. The frame's
// milliseconds (the usercmd builder's frame_msec): CL_MouseMove divides the mouse rate by it (mouse acceleration
// only) and caps the turn at a max-yaw/pitch-speed float x it, when that float isn't 0. cod4mp runs the same code
// on a larger clientActive_t (its CL_GetMouseMovement 0x822D14C8 reads these offsets; CL_MouseMove 0x822D3D48
// reads frame_msec five times, as the campaign's does).
#ifdef COD4_MP
constexpr uint32_t kMouseDx = 152768;
constexpr uint32_t kMouseDy = 152776;
constexpr uint32_t kMouseIndex = 152784;
constexpr uint32_t kFrameMsec = 0x82435738u;
// [overnight-1215] 2026-12-15 clientUIActive of local client 0, its key catchers (36 bytes a local client). Read in
// cod4mp's own code: CL_KeyEvent 0x822D61C0 tests (&0x82435778)[local client x 9] & 0x10 before the menus get a key.
constexpr uint32_t kKeyCatchers = 0x82435778u;
#else
constexpr uint32_t kMouseDx = 51520;
constexpr uint32_t kMouseDy = 51528;
constexpr uint32_t kMouseIndex = 51536;
constexpr uint32_t kFrameMsec = 0x824A436Cu;
// [overnight-1215] 2026-12-15 the key catchers. Read in the campaign's own code: CL_KeyEvent 0x822CE630 tests
// 0x824EA224 & 0x10 before the menus get a key, and opening a menu sets it ("& 1 | 0x10", twice in 0x822C....).
constexpr uint32_t kKeyCatchers = 0x824EA224u;
#endif
constexpr uint32_t kCatcherMenu = 0x10;  // a menu has the keys (World at War's has the same bit, waw_keys.h)
// The turn test compares 64 KB of clientActive_t around the mouse slots before and after CL_MouseMove (once a
// usercmd): the view angles come just after the slots (+84 in the campaign), and cod4mp's slots are past the first
// 64 KB of its larger clientActive_t, so the window starts 32 KB before them.
constexpr uint32_t kTurnScanBytes = 0x10000;
constexpr uint32_t kTurnScanStart = kMouseDx > kTurnScanBytes / 2 ? kMouseDx - kTurnScanBytes / 2 : 0;

std::atomic<uint32_t> g_client_active{0};  // CL_GetMouseMovement's r3, for the turn test

uint32_t LoadBe32(const uint8_t* base, uint32_t address) {
  uint32_t v;
  std::memcpy(&v, base + address, sizeof(v));
  return __builtin_bswap32(v);
}

// [input-port] 2026-11-25 Split screen: only the keyboard player's clientActive_t takes the host's mouse; the
// keyboard is player 1, local client 0. cod4mp's CL_GetMouseMovement caller passes *(0x82435818) + lc * 0x1BEE60;
// the campaign has one clientActive_t.
bool KeyboardClient(const uint8_t* base, uint32_t cl) {
#ifdef COD4_MP
  return cl == LoadBe32(base, 0x82435818u);
#else
  (void)base;
  (void)cl;
  return true;
#endif
}

void StoreBe32(uint8_t* base, uint32_t address, uint32_t value) {
  value = __builtin_bswap32(value);
  std::memcpy(base + address, &value, sizeof(value));
}

float LoadBeF32(const uint8_t* base, uint32_t address) {
  const uint32_t bits = LoadBe32(base, address);
  float f;
  std::memcpy(&f, &bits, sizeof(f));
  return f;
}

struct DebugCounts {
  bool on = false;
  int32_t dx = 0;
  int32_t dy = 0;
};

DebugCounts ReadDebugCounts() {
  const std::string text = REXCVAR_GET(cod4_debug_mouse);
  DebugCounts d;
  if (!text.empty() && std::sscanf(text.c_str(), "%d,%d", &d.dx, &d.dy) == 2) d.on = true;
  return d;
}

// A pointer into the caller's stack frame (the game's mx and my), so the debug line only reads real locals.
bool NearStack(uint32_t pointer, uint32_t sp) { return pointer >= sp && pointer - sp < 0x1000; }

}  // namespace

namespace cod4::mouse {
namespace {
// [overnight-1215] 2026-12-15 Asked live, at every mouse event. A paused campaign stops reading the mouse, so a flag
// set at the reads stayed clear, and the counts waited behind the menu and turned the view when it closed (Call of
// Duty 4's killhouse: 10 s of a 1000 Hz test mouse came out as one turn of about 1100 degrees).
bool MenuHasKeys() {
  const uint8_t* base = g_base.load(std::memory_order_acquire);
  return base && (LoadBe32(base, kKeyCatchers) & kCatcherMenu) != 0;
}
}  // namespace
}  // namespace cod4::mouse

namespace {

// CL_GetMouseMovement(cl, &mx, &my): the host's counts go into the current slot first; `game` runs the game's own.
template <typename Ctx, typename Game>
void GetMouseMovement(Ctx& ctx, uint8_t* base, Game game) {
  using namespace cod4::mouse;
  g_last_read_ns.store(NowNs(), std::memory_order_relaxed);
  const uint32_t cl = ctx.r3.u32;
  if (!KeyboardClient(base, cl)) {  // another local client's pad turns it; queued motion waits for player 1
    game();
    return;
  }
  g_client_active.store(cl, std::memory_order_relaxed);
  // [overnight-1215] 2026-12-15 a menu has the keys: the mouse is the menu's. Nothing is added to the game's counts,
  // and nothing waits in the queue to turn the view when the menu closes.
  g_base.store(base, std::memory_order_release);
  if (MenuHasKeys() || !cod4::f2ui::GameGetsInput()) {  // nor while the F2 window is in use
    ClearMotion();
    game();
    return;
  }
  const uint32_t mx_ptr = ctx.r4.u32;
  const uint32_t my_ptr = ctx.r5.u32;
  const uint32_t sp = ctx.r1.u32;

  int32_t dx = 0, dy = 0;
  StartTestMouseOnce();  // [f2-menus] 04:00 cod4_debug_mouse_events
  const bool test_mouse = g_test_mouse_on.load(std::memory_order_relaxed);
  if (Enabled() || test_mouse) {
    // The motion due now (cod4_mouse_resample), as whole counts; the fractions of a count stay for the next read.
    static float carry_x = 0.0f, carry_y = 0.0f;  // the game's thread only
    float fx = 0.0f, fy = 0.0f;
    g_motion.Take(NowNs(), &fx, &fy);
    const float taken_x = fx, taken_y = fy;  // [waw-decomp] 2026-12-08 mouse8k m1
    fx += carry_x;
    fy += carry_y;
    dx = static_cast<int32_t>(std::trunc(fx));
    dy = static_cast<int32_t>(std::trunc(fy));
    carry_x = fx - float(dx);
    carry_y = fy - float(dy);
    AuditTake(taken_x, taken_y, carry_x, carry_y);
  }
  const DebugCounts debug = ReadDebugCounts();
  if (debug.on) {
    dx += debug.dx;
    dy += debug.dy;
  }
  // [f2-menus] 2026-11-11 03:20 the test's counts go through the same curve once a read, with the read's time, so
  // a scripted run can check it (what the curve adds or takes is kept to whole counts, the rest carried).
  if (debug.on) {
    static int64_t last_ns = 0;
    static float carry_x = 0.0f, carry_y = 0.0f;
    const int64_t now = NowNs();
    const double ms = last_ns ? double(now - last_ns) / 1e6 : 0.0;
    last_ns = now;
    float tx = float(debug.dx), ty = float(debug.dy);
    f2::accel::Apply(&tx, &ty, ms);
    tx += carry_x - float(debug.dx);
    ty += carry_y - float(debug.dy);
    const int32_t more_x = static_cast<int32_t>(std::trunc(tx)), more_y = static_cast<int32_t>(std::trunc(ty));
    carry_x = tx - float(more_x);
    carry_y = ty - float(more_y);
    dx += more_x;
    dy += more_y;
  }
  if (dx != 0 || dy != 0) {
    const uint32_t slot = (LoadBe32(base, cl + kMouseIndex) & 1u) * 4u;
    StoreBe32(base, cl + kMouseDx + slot, LoadBe32(base, cl + kMouseDx + slot) + uint32_t(dx));
    StoreBe32(base, cl + kMouseDy + slot, LoadBe32(base, cl + kMouseDy + slot) + uint32_t(dy));
    AuditWritten(dx, dy, NowNs());  // [waw-decomp] 2026-12-08 mouse8k m1
  }

  // [f2-menus] 04:00 the test mouse: the counts handed to the game each second (the same at any frame rate).
  if (test_mouse) {
    static int64_t events_start = 0;
    static int64_t sum_x = 0, sum_y = 0;
    static int events_reads = 0;
    const int64_t now = NowNs();
    if (events_start == 0) {
      events_start = now;
    } else {
      ++events_reads;
      sum_x += dx;
      sum_y += dy;
      if (now - events_start >= 1'000'000'000) {
        REXLOG_INFO("cod4: test mouse: {} reads, {},{} counts handed to the game in {:.1f} ms", events_reads, sum_x,
                    sum_y, double(now - events_start) / 1e6);
        events_start = now;
        sum_x = sum_y = 0;
        events_reads = 0;
      }
    }
  }

  game();

  if (debug.on) {
    static int64_t window_start = 0;
    static int reads = 0;
    ++reads;
    const int64_t now = NowNs();
    if (window_start == 0) window_start = now;
    if (now - window_start >= 1'000'000'000) {
      const float mx = NearStack(mx_ptr, sp) ? LoadBeF32(base, mx_ptr) : NAN;
      const float my = NearStack(my_ptr, sp) ? LoadBeF32(base, my_ptr) : NAN;
      REXLOG_INFO("cod4: mouse debug: {} reads a second, +{},{} counts each; the game's mx,my {:.2f},{:.2f}; "
                  "frame ms {}",
                  reads, debug.dx, debug.dy, mx, my, LoadBe32(base, kFrameMsec));
      window_start = now;
      reads = 0;
    }
  }
}

}  // namespace

namespace {

// The turn test: what CL_MouseMove changed in clientActive_t, per offset, over about a second.
struct TurnChange {
  int times = 0;
  double sum = 0.0;  // of the float differences
};

struct TurnTest {
  std::vector<uint8_t> before;
  std::vector<std::pair<uint32_t, TurnChange>> changes;  // offset, change (a short list: the view angles)
  int calls = 0;
  int64_t msec_sum = 0;
  int64_t window_start = 0;

  TurnChange& At(uint32_t offset) {
    for (auto& [o, c] : changes)
      if (o == offset) return c;
    changes.push_back({offset, TurnChange{}});
    return changes.back().second;
  }
};

TurnTest g_turn;  // CL_MouseMove runs on the game's main thread only

bool IsMouseSlot(uint32_t offset) { return offset >= kMouseDx && offset < kMouseIndex + 4; }

// CL_MouseMove (once a usercmd): with cod4_debug_mouse set, log how far it turned the view for the counts it read.
template <typename Game>
void MouseMove(uint8_t* base, Game game) {
  const uint32_t cl = g_client_active.load(std::memory_order_relaxed);
  const DebugCounts debug = ReadDebugCounts();
  // [f2-menus] 04:00 the turn is logged for the test mouse (cod4_debug_mouse_events) too.
  if ((!debug.on && !cod4::mouse::g_test_mouse_on.load(std::memory_order_relaxed)) || cl == 0) {
    game();
    return;
  }
  TurnTest& t = g_turn;
  const uint32_t start = cl + kTurnScanStart;
  t.before.assign(base + start, base + start + kTurnScanBytes);
  game();

  ++t.calls;
  t.msec_sum += LoadBe32(base, kFrameMsec);
  const uint8_t* after = base + start;
  for (uint32_t i = 0; i < kTurnScanBytes; i += 4) {
    const uint32_t off = kTurnScanStart + i;  // from the start of clientActive_t, as the log shows it
    if (std::memcmp(after + i, t.before.data() + i, 4) == 0 || IsMouseSlot(off)) continue;
    const float now = LoadBeF32(after, i);
    const float was = LoadBeF32(t.before.data(), i);
    TurnChange& c = t.At(off);
    ++c.times;
    if (std::isfinite(now) && std::isfinite(was)) c.sum += double(now) - double(was);
    if (t.changes.size() > 32) break;  // not a turn: something else writes here
  }

  const int64_t now_ns = cod4::mouse::NowNs();
  if (t.window_start == 0) t.window_start = now_ns;
  if (now_ns - t.window_start < 1'000'000'000) return;
  std::sort(t.changes.begin(), t.changes.end(),
            [](const auto& a, const auto& b) { return a.second.times > b.second.times; });
  std::string list;
  const int counts = debug.dx != 0 ? debug.dx : debug.dy;
  for (size_t i = 0; i < t.changes.size() && i < 4; ++i) {
    const auto& [off, c] = t.changes[i];
    char item[96];
    std::snprintf(item, sizeof(item), "%s+%u: %d times, %.5f a call, %.6f a count", list.empty() ? "" : "; ", off,
                  c.times, c.sum / t.calls, counts != 0 ? c.sum / t.calls / counts : 0.0);
    list += item;
  }
  REXLOG_INFO("cod4: mouse turn: {} calls, frame ms {:.1f} on average, {} changed words: {}; the window {:.1f} ms",
              t.calls, double(t.msec_sum) / t.calls, t.changes.size(), list.empty() ? "none" : list,
              double(now_ns - t.window_start) / 1e6);  // [f2-menus] 04:00 the window, for degrees a second
  t.changes.clear();
  t.calls = 0;
  t.msec_sum = 0;
  t.window_start = now_ns;
}

}  // namespace

#ifdef COD4_MP
REX_EXTERN(__imp__sub_822D14C8);
REX_HOOK_RAW(sub_822D14C8) { GetMouseMovement(ctx, base, [&] { __imp__sub_822D14C8(ctx, base); }); }
REX_EXTERN(__imp__sub_822D3D48);
// [input-port] 2026-11-24 cod4::ads::Swap: the zoom ratio the player picked, for this read only (cod4_ads.h).
REX_HOOK_RAW(sub_822D3D48) {
  const cod4::ads::Swap ads(base, g_client_active.load(std::memory_order_relaxed));
  MouseMove(base, [&] { __imp__sub_822D3D48(ctx, base); });
}
#else
REX_EXTERN(__imp__sub_822CAFB0);
REX_HOOK_RAW(sub_822CAFB0) { GetMouseMovement(ctx, base, [&] { __imp__sub_822CAFB0(ctx, base); }); }
REX_EXTERN(__imp__sub_822CC838);
// [input-port] 2026-11-24 cod4::ads::Swap: the zoom ratio the player picked, for this read only (cod4_ads.h).
REX_HOOK_RAW(sub_822CC838) {
  const cod4::ads::Swap ads(base, g_client_active.load(std::memory_order_relaxed));
  MouseMove(base, [&] { __imp__sub_822CC838(ctx, base); });
}
#endif
