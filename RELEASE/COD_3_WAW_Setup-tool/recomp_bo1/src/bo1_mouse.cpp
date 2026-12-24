// bo1 / bo1mp - aim with the mouse through Black Ops' own PC mouse look (see bo1_mouse.h). [bo1-mouse]
//
// World at War's waw_mouse.cpp with Black Ops' addresses (both read in Black Ops' own code; nothing is carried over by
// address), and two additions:
// - the shared "Mouse sensitivity (game)" row (f2_mouse_sens with f2_mouse_sens_own, f2_common.cpp) and the
//   sensitivity scales behind it (f2::accel::SetGameSensitivity, bo1_f2.cpp) write the game's sensitivity dvar
//   directly: this port has no console hook to send "set sensitivity";
// - bo1_mouse_turn_test, the 360-degree check: a fixed number of counts from a test mouse at up to 16 kHz, and the
//   game's own view yaw read before and after.

#include "bo1_mouse.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>

#ifdef BO1_MP
#include "generated/default_mp/bo1mp_pch.h"
#else
#include "generated/default/bo1_pch.h"  // as bo1_hooks.cpp
#endif
#include "bo1_f2.h"
#include "f2/f2_common.h"  // f2::accel: mouse acceleration, the sensitivity randomizer and scales
#include "inputkit/mouse.h"  // the motion queue shared by every port

REXCVAR_DEFINE_BOOL(bo1_mouse_look, true, "bo1",
                    "Aim with the mouse through the game's own PC mouse look (its sensitivity, m_yaw, m_pitch, "
                    "m_filter and cl_mouseAccel), the pointer held during gameplay; off: the SDK's mouse-to-right-stick "
                    "(mnk_mouse)");
// Tests (command line or environment only; no F2 row). The owner, 2026-12-08: the mouse works up to 8000 Hz, always,
// with no polling-rate setting: the queue below spreads and keeps every count at any rate.
REXCVAR_DEFINE_STRING(bo1_debug_mouse_events, "", "bo1",
                      "Debug: a test mouse \"dx,dy,hz\": dx,dy counts hz times a second (1 to 16000) from a thread of "
                      "its own, as a mouse sends them whatever the game draws; once a second the log shows the counts "
                      "handed to the game");
REXCVAR_DEFINE_STRING(bo1_mouse_turn_test, "", "bo1",
                      "Debug: the 360-degree turn test \"counts,hz,wait_s\": after wait_s seconds of gameplay a test "
                      "mouse sends `counts` counts to the right at hz a second; the log shows how far the game's own "
                      "view yaw turned against the expected counts x sensitivity x m_yaw");

REXCVAR_DECLARE(bool, mnk_mode);
REXCVAR_DECLARE(bool, f2_mouse_sens_own);
REXCVAR_DECLARE(double, f2_mouse_sens);

namespace {

// Read in Black Ops' own code (bo1_mouse.h has the functions they come from).
#ifdef BO1_MP
constexpr uint32_t kClientBase = 0x82982A08u;  // clientActive_t of local client 0
constexpr uint32_t kMouseDx = 0x2754;
constexpr uint32_t kMouseDy = 0x275C;
constexpr uint32_t kMouseIndex = 0x2764;
constexpr uint32_t kPitch = 0x27FC;
constexpr uint32_t kYaw = 0x2800;
constexpr uint32_t kFovScale = 0x2784;
constexpr uint32_t kYawSpeedLimit = 0;  // not looked up in MP (the log shows nan)
constexpr uint32_t kDvarSensitivity = 0x829666F8u;
constexpr uint32_t kDvarMYaw = 0x8296670Cu;
constexpr uint32_t kFrameMsec = 0x8297E828u;
// [overnight-1215] 2026-12-15 local client 0's key catchers (0x1058 bytes a local client). Read in multiplayer's own
// code: CL_KeyEvent 0x8224DB30 tests (&0x8297E86C)[local client x 0x416] & 0x10 before the menus get a key.
constexpr uint32_t kKeyCatchers = 0x8297E86Cu;
#else
constexpr uint32_t kClientBase = 0x83637C88u;
constexpr uint32_t kMouseDx = 0x1AD8;
constexpr uint32_t kMouseDy = 0x1AE0;
constexpr uint32_t kMouseIndex = 0x1AE8;
constexpr uint32_t kPitch = 0x1B94;
constexpr uint32_t kYaw = 0x1B98;
constexpr uint32_t kFovScale = 0x1B1C;
constexpr uint32_t kYawSpeedLimit = 0x1B24;  // CL_MouseMove (sub_823E98A8): above 0, each frame's yaw change is
                                            // clamped to it x frame time (cuba's opening: 40 degrees a second)
constexpr uint32_t kDvarSensitivity = 0x8361CF68u;
constexpr uint32_t kDvarMYaw = 0x8361CF74u;
constexpr uint32_t kFrameMsec = 0x83637658u;
// [overnight-1215] 2026-12-15 local client 0's key catchers (0x158 bytes a local client). Read in the campaign's own
// code: CL_KeyEvent 0x821ECB60 tests (&0x836376EC)[local client x 0x56] & 0x10 before the menus get a key.
constexpr uint32_t kKeyCatchers = 0x836376ECu;
#endif
constexpr uint32_t kDvarValue = 0x18;  // the float the game reads (*(float*)(dvar + 0x18) in CL_MouseMove)

using Clock = std::chrono::steady_clock;
constexpr int64_t kInGameWindowNs = 1'500'000'000;

std::atomic<int64_t> g_last_read_ns{0};
// [overnight-1215] 2026-12-15 a menu has the keys (bit 0x10 of the game's key catchers, as World at War's and Call of
// Duty 4's): the PC game gives the mouse to the menu then.
constexpr uint32_t kCatcherMenu = 0x10;
std::atomic<const uint8_t*> g_base{nullptr};  // guest memory, set at the first read
inputkit::mouse::MotionQueue g_motion;

int64_t NowNs() { return Clock::now().time_since_epoch().count(); }

uint32_t LoadBe32(const uint8_t* base, uint32_t address) {
  const uint8_t* p = base + address;
  return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | uint32_t(p[3]);
}

void StoreBe32(uint8_t* base, uint32_t address, uint32_t value) {
  uint8_t* p = base + address;
  p[0] = uint8_t(value >> 24);
  p[1] = uint8_t(value >> 16);
  p[2] = uint8_t(value >> 8);
  p[3] = uint8_t(value);
}

float LoadBeF32(const uint8_t* base, uint32_t address) {
  const uint32_t bits = LoadBe32(base, address);
  float f;
  std::memcpy(&f, &bits, sizeof(f));
  return f;
}

void StoreBeF32(uint8_t* base, uint32_t address, float f) {
  uint32_t bits;
  std::memcpy(&bits, &f, sizeof(bits));
  StoreBe32(base, address, bits);
}

// A dvar's value, or NAN while the dvar isn't registered yet.
float DvarValue(const uint8_t* base, uint32_t pointer_address) {
  const uint32_t dvar = LoadBe32(base, pointer_address);
  return dvar ? LoadBeF32(base, dvar + kDvarValue) : NAN;
}

// [overnight-1215] 2026-12-15 Asked live, at every mouse event. A paused campaign stops reading the mouse, so a flag
// set at the reads stayed clear, and the counts waited behind the menu and turned the view when it closed (Call of
// Duty 4's killhouse: 10 s of a 1000 Hz test mouse came out as one turn of about 1100 degrees).
bool MenuHasKeys() {
  const uint8_t* base = g_base.load(std::memory_order_acquire);
  return base && (LoadBe32(base, kKeyCatchers) & kCatcherMenu) != 0;
}

// Every mouse event, any thread: acceleration and the randomizer with the event's own timing (off by default, and
// then nothing changes), then the queue, which spreads each batch over the time it arrived in (always on: no setting).
void AddMotion(float dx, float dy) {
  if (MenuHasKeys()) {  // the menu's motion, never the view's
    g_motion.Clear();
    return;
  }
  {
    thread_local int64_t last_ns = 0;
    const int64_t now = NowNs();
    const double ms = last_ns ? double(now - last_ns) / 1e6 : 0.0;
    last_ns = now;
    f2::accel::Apply(&dx, &dy, ms);
  }
  g_motion.Add(dx, dy, NowNs(), true);
}

bool InGame() { return NowNs() - g_last_read_ns.load(std::memory_order_relaxed) < kInGameWindowNs; }

// A test mouse on its own thread: `total` counts (0 = no end) of (dx, dy) at hz a second.
std::atomic<bool> g_test_mouse_on{false};
std::atomic<int64_t> g_test_sent{0};
std::atomic<bool> g_test_done{false};
void StartTestMouse(int dx, int dy, int hz, int64_t total) {
  g_test_mouse_on.store(true, std::memory_order_relaxed);
  REXLOG_INFO("bo1: test mouse: {},{} counts {} times a second, {} events (0: no end)", dx, dy, hz, total);
  std::thread([dx, dy, hz, total] {
    const auto period = std::chrono::nanoseconds(1'000'000'000LL / hz);
    auto next = Clock::now();
    for (int64_t n = 0; total == 0 || n < total; ++n) {
      next += period;
      std::this_thread::sleep_until(next);
      AddMotion(float(dx), float(dy));
      g_test_sent.fetch_add(1, std::memory_order_relaxed);
    }
    g_test_done.store(true, std::memory_order_release);
  }).detach();
}

void StartDebugMouseOnce() {
  static std::atomic<bool> tried{false};
  if (tried.exchange(true)) return;
  const std::string text = REXCVAR_GET(bo1_debug_mouse_events);
  int dx = 0, dy = 0, hz = 0;
  if (text.empty() || std::sscanf(text.c_str(), "%d,%d,%d", &dx, &dy, &hz) != 3 || hz < 1 || hz > 16000) return;
  StartTestMouse(dx, dy, hz, 0);
}

// The 360-degree test. Game thread only (the hook).
struct TurnTest {
  enum State { kOff, kWaiting, kRunning, kDone } state = kOff;
  int64_t counts = 0;
  int hz = 0;
  double wait_s = 0.0;
  int64_t gameplay_since_ns = 0;
  int64_t handed = 0;        // counts written into the game's slots during the test
  double turned = 0.0;       // the game's yaw change, summed read by read (wrapped to +-180 each step)
  float last_yaw = 0.0f;
  bool menu_warned = false;  // a menu took the input while running
  // [waw-decomp] 2026-12-08 read by read: the turn due from the counts handed at the read before against the game's
  // own turn, to show where the game's yaw speed limit (kYawSpeedLimit) cut a read short
  int32_t prev_dx = 0;
  double short_deg = 0.0, long_deg = 0.0;
  int short_reads = 0, long_reads = 0;
  int reads = 0;
  int64_t started_ns = 0;
  int64_t last_hand_ns = 0;
  float sens_at_start = 0.0f, yaw_dvar_at_start = 0.0f, fov_at_start = 0.0f;
} g_turn;

void TurnTestParse() {
  static bool parsed = false;
  if (parsed) return;
  parsed = true;
  const std::string text = REXCVAR_GET(bo1_mouse_turn_test);
  long long counts = 0;
  int hz = 0;
  double wait = 0.0;
  if (text.empty() || std::sscanf(text.c_str(), "%lld,%d,%lf", &counts, &hz, &wait) < 2 || counts <= 0 || hz < 1 ||
      hz > 16000)
    return;
  g_turn.counts = counts;
  g_turn.hz = hz;
  g_turn.wait_s = wait > 0.0 ? wait : 5.0;
  g_turn.state = TurnTest::kWaiting;
  REXLOG_INFO("bo1: turn test armed: {} counts at {} Hz after {:.1f} s of gameplay", counts, hz, g_turn.wait_s);
}

void TurnTestStep(const uint8_t* base, uint32_t cl, int32_t dx_now, int64_t now) {
  if (g_turn.state == TurnTest::kOff || g_turn.state == TurnTest::kDone) return;
  const float yaw = LoadBeF32(base, cl + kYaw);
  if (g_turn.state == TurnTest::kWaiting) {
    // [waw-decomp] 2026-12-08 gameplay counts only while the game gets the input: the s1 runs started the test with
    // the F2 window open (its test steps), so no count turned the view (turned 0.0000 in every run).
    if (!bo1::f2ui::GameGetsInput()) {
      g_turn.gameplay_since_ns = 0;
      return;
    }
    if (g_turn.gameplay_since_ns == 0) g_turn.gameplay_since_ns = now;
    if (double(now - g_turn.gameplay_since_ns) / 1e9 < g_turn.wait_s) return;
    g_motion.Clear();  // only the test's counts from here
    g_turn.state = TurnTest::kRunning;
    g_turn.last_yaw = yaw;
    g_turn.started_ns = now;
    g_turn.sens_at_start = DvarValue(base, kDvarSensitivity);
    g_turn.yaw_dvar_at_start = DvarValue(base, kDvarMYaw);
    g_turn.fov_at_start = LoadBeF32(base, cl + kFovScale);
    REXLOG_INFO("bo1: turn test starts: yaw {:.4f}, sensitivity {:.6g}, m_yaw {:.6g}, FOV scale {:.6g}, frame msec {}, "
                "the game's yaw speed limit {:.6g} (0: none)",
                yaw, g_turn.sens_at_start, g_turn.yaw_dvar_at_start, g_turn.fov_at_start,
                LoadBe32(base, kFrameMsec), kYawSpeedLimit ? LoadBeF32(base, cl + kYawSpeedLimit) : NAN);
    StartTestMouse(1, 0, g_turn.hz, g_turn.counts);
    return;
  }
  if (!bo1::f2ui::GameGetsInput() && !g_turn.menu_warned) {
    g_turn.menu_warned = true;
    REXLOG_WARN("bo1: turn test: a menu took the input during the test; the result doesn't count");
  }
  // kRunning: the yaw now includes what the game made of the counts handed at the read before.
  double step = double(yaw) - double(g_turn.last_yaw);
  step = std::remainder(step, 360.0);
  g_turn.turned += step;
  g_turn.last_yaw = yaw;
  ++g_turn.reads;
  {
    const double due = double(g_turn.prev_dx) * double(DvarValue(base, kDvarSensitivity)) *
                       double(LoadBeF32(base, cl + kFovScale)) * double(DvarValue(base, kDvarMYaw));
    const double diff = -step - due;  // the game's turn this read less what the counts asked for
    if (diff < -1e-4) { g_turn.short_deg -= diff; ++g_turn.short_reads; }
    if (diff > 1e-4) { g_turn.long_deg += diff; ++g_turn.long_reads; }
    g_turn.prev_dx = dx_now;
  }
  g_turn.handed += dx_now;
  if (dx_now) g_turn.last_hand_ns = now;
  // Done once every count was sent and handed, and one more read has passed since the last ones (so the game has
  // turned by them): the read here saw the yaw after the last hand-over only if this read handed nothing.
  // (A last fraction of a count may never become whole: 500 ms after the last hand-over the test ends anyway.)
  if (g_test_done.load(std::memory_order_acquire) && dx_now == 0 &&
      (g_turn.handed >= g_turn.counts || now - g_turn.last_hand_ns > 500'000'000)) {
    const float sens = DvarValue(base, kDvarSensitivity), m_yaw = DvarValue(base, kDvarMYaw);
    const float fov = LoadBeF32(base, cl + kFovScale);
    // The game turns yaw by -(counts x sens x fov scale x m_yaw): to the right is negative yaw.
    const double expected = double(g_turn.handed) * double(sens) * double(fov) * double(m_yaw);
    const double turned = -g_turn.turned;
    REXLOG_INFO("bo1: turn test: {} counts sent, {} handed in {} reads over {:.1f} ms; the view turned {:.4f} degrees, "
                "expected {:.4f} ({} x {:.6g} x {:.6g} x {:.6g}); off by {:.4f}; against 360: {:.4f} ({})",
                g_test_sent.load(), g_turn.handed, g_turn.reads, double(now - g_turn.started_ns) / 1e6, turned,
                expected, g_turn.handed, double(sens), double(fov), double(m_yaw), turned - expected, turned - 360.0,
                !g_turn.menu_warned && g_turn.handed == g_turn.counts && std::fabs(turned - 360.0) <= 0.01 ? "PASS" : "FAIL");
    REXLOG_INFO("bo1: turn test: read by read, {} reads turned less than their counts asked ({:.4f} degrees in all) "
                "and {} more ({:.4f}); the game's yaw speed limit now {:.6g}; turned + short - more = {:.4f}, against "
                "360: {:.4f}", g_turn.short_reads, g_turn.short_deg, g_turn.long_reads, g_turn.long_deg,
                kYawSpeedLimit ? LoadBeF32(base, cl + kYawSpeedLimit) : NAN,
                turned + g_turn.short_deg - g_turn.long_deg, turned + g_turn.short_deg - g_turn.long_deg - 360.0);
    if (sens != g_turn.sens_at_start || fov != g_turn.fov_at_start)
      REXLOG_WARN("bo1: turn test: sensitivity or FOV scale changed during the test ({:.6g} -> {:.6g}, {:.6g} -> {:.6g})",
                  g_turn.sens_at_start, sens, g_turn.fov_at_start, fov);
    g_turn.state = TurnTest::kDone;
  }
}

// The shared "Mouse sensitivity (game)" row: written into the game's own dvar at each read while chosen, and the
// game's value put back when it is switched off.
void ApplySensitivity(uint8_t* base) {
  static bool overriding = false;
  static float game_value = 0.0f;
  const uint32_t dvar = LoadBe32(base, kDvarSensitivity);
  if (!dvar) return;
  const bool own = REXCVAR_GET(f2_mouse_sens_own);
  if (own) {
    const float want = float(REXCVAR_GET(f2_mouse_sens));
    const float now = LoadBeF32(base, dvar + kDvarValue);
    if (!overriding) {
      game_value = now;
      overriding = true;
      REXLOG_INFO("bo1: mouse sensitivity {:.6g} (the game's was {:.6g})", double(want), double(now));
    }
    if (now != want) StoreBeF32(base, dvar + kDvarValue, want);
  } else if (overriding) {
    StoreBeF32(base, dvar + kDvarValue, game_value);
    overriding = false;
    REXLOG_INFO("bo1: mouse sensitivity back to the game's {:.6g}", double(game_value));
  }
}

}  // namespace

namespace bo1::mouse {

bool Enabled() { return REXCVAR_GET(bo1_mouse_look) && REXCVAR_GET(mnk_mode); }

bool InGameplay() { return InGame(); }

void Listener::OnMouseMove(rex::ui::MouseEvent& e) {
  UpdateCapture();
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
                    window->HasFocus() && bo1::f2ui::GameGetsInput();
  if (capture_.Update(window, want, "bo1")) g_motion.Clear();  // motion from before the switch was the menu's
}

}  // namespace bo1::mouse

// CL_GetMouseMovement(cl, &mx, &my): the host's counts go into the current slot first, then the game's own code reads
// them (with m_filter) and clears the next slot; CL_MouseMove, its only caller, turns the view right after.
namespace {
template <typename Ctx>
void GetMouseHook(Ctx& ctx, uint8_t* base, void (*original)(Ctx&, uint8_t*)) {
  const int64_t now = NowNs();
  g_last_read_ns.store(now, std::memory_order_relaxed);
  const uint32_t cl = ctx.r3.u32;
  // Only local client 0 (the keyboard player) takes the host's mouse; another client's pad turns it.
  if (cl == 0 || cl != LoadBe32(base, kClientBase)) {
    original(ctx, base);
    return;
  }
  StartDebugMouseOnce();
  TurnTestParse();
  ApplySensitivity(base);

  // [overnight-1215] 2026-12-15 a menu has the keys: nothing is added to the game's counts, nothing waits for later.
  g_base.store(base, std::memory_order_release);
  const bool menu = MenuHasKeys() || !bo1::f2ui::GameGetsInput();  // nor while the F2 window is in use
  if (menu) g_motion.Clear();

  int32_t dx = 0, dy = 0;
  if (!menu && (bo1::mouse::Enabled() || g_test_mouse_on.load(std::memory_order_relaxed))) {
    // The motion due now, as whole counts; the fractions stay for the next read (the game's slots are integers).
    static float carry_x = 0.0f, carry_y = 0.0f;
    float fx = 0.0f, fy = 0.0f;
    g_motion.Take(now, &fx, &fy);
    fx += carry_x;
    fy += carry_y;
    // [waw-decomp] 2026-12-08 a sum a hair under a whole count (float rounding of the spread batches, e.g. 0.99998) is
    // that count: plain trunc left the last count of every s1d turn test behind (7999 of 8000 handed).
    dx = static_cast<int32_t>(std::trunc(fx + std::copysign(1e-3f, fx)));
    dy = static_cast<int32_t>(std::trunc(fy + std::copysign(1e-3f, fy)));
    carry_x = fx - float(dx);
    carry_y = fy - float(dy);
  }
  TurnTestStep(base, cl, dx, now);
  if (dx != 0 || dy != 0) {
    const uint32_t slot = (LoadBe32(base, cl + kMouseIndex) & 1u) * 4u;
    StoreBe32(base, cl + kMouseDx + slot, LoadBe32(base, cl + kMouseDx + slot) + uint32_t(dx));
    StoreBe32(base, cl + kMouseDy + slot, LoadBe32(base, cl + kMouseDy + slot) + uint32_t(dy));
  }

  // The test mouse: the counts handed to the game each second (the same at any frame rate).
  if (g_test_mouse_on.load(std::memory_order_relaxed)) {
    static int64_t window_start = 0, sum_x = 0, sum_y = 0;
    static int reads = 0;
    if (window_start == 0) window_start = now;
    ++reads;
    sum_x += dx;
    sum_y += dy;
    if (now - window_start >= 1'000'000'000) {
      REXLOG_INFO("bo1: test mouse: {} reads, {},{} counts handed to the game in {:.1f} ms", reads, sum_x, sum_y,
                  double(now - window_start) / 1e6);
      window_start = now;
      sum_x = sum_y = 0;
      reads = 0;
    }
  }

  original(ctx, base);
}
}  // namespace

#ifdef BO1_MP
REX_EXTERN(__imp__sub_82247EA8);
REX_HOOK_RAW(sub_82247EA8) { GetMouseHook(ctx, base, __imp__sub_82247EA8); }
#else
REX_EXTERN(__imp__sub_823E97B8);
REX_HOOK_RAW(sub_823E97B8) { GetMouseHook(ctx, base, __imp__sub_823E97B8); }
#endif
