// codclassic / codclassicmp - aim with the mouse through Call of Duty Classic's own PC mouse look (see
// codclassic_mouse.h). [bo1-mouse]
//
// Black Ops' bo1_mouse.cpp with Call of Duty Classic's addresses (read in Classic's own code; nothing is carried over
// by address). Quake III keeps the view and the mouse slots in globals, so the hook is on CL_MouseMove itself.
// Tests: codclassic_debug_mouse_events (a test mouse) and codclassic_mouse_turn_test (the 360-degree check).

#include "game/codclassic_mouse.h"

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

#include "inputkit/mouse.h"  // the motion queue shared by every port

#include "guest_addr.h"  // (same folder: this file is also built into the game modules)
#include "codclassic_f2.h"  // [overnight-1215] 2026-12-15 codclassic::f2ui::GameGetsInput (the F2 window has landed)

REXCVAR_DEFINE_BOOL(codclassic_mouse_look, true, "codclassic",
                    "Aim with the mouse through the game's own PC mouse look (its sensitivity, m_yaw, m_pitch, "
                    "m_filter and cl_mouseAccel), the pointer held while a level plays");
REXCVAR_DEFINE_BOOL(codclassic_mouse_sens_own, false, "codclassic",
                    "Use codclassic_mouse_sensitivity as the game's sensitivity (a count turns 0.022 degrees x it)");
REXCVAR_DEFINE_DOUBLE(codclassic_mouse_sensitivity, 2.0, "codclassic",
                      "The game's mouse sensitivity while codclassic_mouse_sens_own is on")
    .range(0.01, 100.0);
// Tests (command line or environment only). The owner, 2026-12-08: the mouse works up to 8000 Hz, always, with no
// polling-rate setting: the queue spreads and keeps every count at any rate.
REXCVAR_DEFINE_STRING(codclassic_debug_mouse_events, "", "codclassic/Debug",
                      "Debug: a test mouse \"dx,dy,hz\": dx,dy counts hz times a second (1 to 16000) from a thread of "
                      "its own; once a second the log shows the counts handed to the game");
REXCVAR_DEFINE_STRING(codclassic_mouse_turn_test, "", "codclassic/Debug",
                      "Debug: the 360-degree turn test \"counts,hz,wait_s\": after wait_s seconds in a level a test "
                      "mouse sends `counts` counts to the right at hz a second; the log shows how far the game's own "
                      "view yaw turned against counts x sensitivity x zoom scale x m_yaw");

REXCVAR_DECLARE(bool, mnk_mode);

#if defined(CODCLASSIC_MP)
#define CODCLASSIC_CL_MOUSE_MOVE sub_8205CAD0
#else
#define CODCLASSIC_CL_MOUSE_MOVE sub_8205B048
#endif
#define CODCLASSIC_MOUSE_IMP_(name) __imp__##name
#define CODCLASSIC_MOUSE_IMP(name) CODCLASSIC_MOUSE_IMP_(name)

REX_EXTERN(CODCLASSIC_MOUSE_IMP(CODCLASSIC_CL_MOUSE_MOVE));  // CL_MouseMove(usercmd_t* r3)

namespace {

// Read in Call of Duty Classic's own code (codclassic_mouse.h has where).
#if defined(CODCLASSIC_MP)
constexpr uint32_t kMouseDx = 0x8353402Cu;
constexpr uint32_t kMouseDy = 0x83534034u;
constexpr uint32_t kMouseIndex = 0x8353403Cu;
constexpr uint32_t kYaw = 0x835340ACu;
constexpr uint32_t kZoomScale = 0x83534060u;
constexpr uint32_t kCvarSensitivity = 0x83659360u;
constexpr uint32_t kCvarMYaw = 0x8365936Cu;
constexpr uint32_t kCvarMouseAccel = 0x83912DECu;
constexpr uint32_t kFrameMsec = 0x8395F0E8u;
constexpr uint32_t kKeyCatchers = 0x836593E4u;  // [overnight-1215] cls.keyCatchers (CL_MouseEvent 0x8205C1D8)
#else
constexpr uint32_t kMouseDx = 0x834C4FF0u;
constexpr uint32_t kMouseDy = 0x834C4FF8u;
constexpr uint32_t kMouseIndex = 0x834C5000u;
constexpr uint32_t kYaw = 0x834C5070u;
constexpr uint32_t kZoomScale = 0x834C5028u;
constexpr uint32_t kCvarSensitivity = 0x834CEFC4u;
constexpr uint32_t kCvarMYaw = 0x834CEFCCu;
constexpr uint32_t kCvarMouseAccel = 0x834CF210u;
constexpr uint32_t kFrameMsec = 0x835564C0u;
constexpr uint32_t kKeyCatchers = 0x834CEFE4u;  // [overnight-1215] cls.keyCatchers (CL_MouseEvent 0x8205A860)
#endif
// [overnight-1215] 2026-12-15 The game's own CL_MouseEvent is still in the program (campaign 0x8205A860,
// multiplayer 0x8205C1D8; nothing calls it on the 360): it adds the counts to the slots only while key catcher bits
// 2 (a menu) and 8 (the cgame's own pointer) are both clear, and gives the mouse to the menu otherwise. The port's
// counts follow the same rule; before, the view turned behind the pause menu.
constexpr uint32_t kCatchersTakeMouse = 0x2u | 0x8u;
constexpr uint32_t kCvarValue = 0x1C;  // cvar_t.value, the float CL_MouseMove reads

using Clock = std::chrono::steady_clock;
constexpr int64_t kInGameWindowNs = 1'500'000'000;

std::atomic<int64_t> g_last_read_ns{0};
std::atomic<const uint8_t*> g_base{nullptr};  // [overnight-1215] guest memory, set at the first read
inputkit::mouse::MotionQueue g_motion;

int64_t NowNs() { return Clock::now().time_since_epoch().count(); }

uint32_t LoadBe32(const uint8_t* base, uint32_t address) {
  const uint8_t* p = codclassic::guest::At(base, address);
  return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | uint32_t(p[3]);
}

void StoreBe32(uint8_t* base, uint32_t address, uint32_t value) {
  uint8_t* p = codclassic::guest::At(base, address);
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

// A cvar's value, or NAN while the cvar isn't registered yet.
float CvarValue(const uint8_t* base, uint32_t pointer_address) {
  const uint32_t cvar = LoadBe32(base, pointer_address);
  return cvar ? LoadBeF32(base, cvar + kCvarValue) : NAN;
}

// [overnight-1215] 2026-12-15 Asked live, at every mouse event. A paused campaign stops reading the mouse, so a flag
// set at the reads stayed clear, and the counts waited behind the menu and turned the view when it closed (Call of
// Duty 4's killhouse: 10 s of a 1000 Hz test mouse came out as one turn of about 1100 degrees).
bool MenuHasMouse() {
  const uint8_t* base = g_base.load(std::memory_order_acquire);
  return base && (LoadBe32(base, kKeyCatchers) & kCatchersTakeMouse) != 0;
}

// Every mouse event, any thread: into the queue, which spreads each batch over the time it arrived in (always on).
void AddMotion(float dx, float dy) {
  if (MenuHasMouse()) {  // the menu's motion, never the view's
    g_motion.Clear();
    return;
  }
  g_motion.Add(dx, dy, NowNs(), true);
}

bool InGame() { return NowNs() - g_last_read_ns.load(std::memory_order_relaxed) < kInGameWindowNs; }

// A test mouse on its own thread: `total` events (0 = no end) of (dx, dy) at hz a second.
std::atomic<bool> g_test_mouse_on{false};
std::atomic<int64_t> g_test_sent{0};
std::atomic<bool> g_test_done{false};
void StartTestMouse(int dx, int dy, int hz, int64_t total) {
  g_test_mouse_on.store(true, std::memory_order_relaxed);
  REXLOG_INFO("codclassic: test mouse: {},{} counts {} times a second, {} events (0: no end)", dx, dy, hz, total);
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
  static bool tried = false;
  if (tried) return;
  tried = true;
  const std::string text = REXCVAR_GET(codclassic_debug_mouse_events);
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
  int64_t handed = 0;
  double turned = 0.0;
  float last_yaw = 0.0f;
  int reads = 0;
  int64_t started_ns = 0;
  int64_t last_hand_ns = 0;
  float sens_at_start = 0.0f, zoom_at_start = 0.0f;
} g_turn;

void TurnTestParse() {
  static bool parsed = false;
  if (parsed) return;
  parsed = true;
  const std::string text = REXCVAR_GET(codclassic_mouse_turn_test);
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
  REXLOG_INFO("codclassic: turn test armed: {} counts at {} Hz after {:.1f} s in a level", counts, hz, g_turn.wait_s);
}

void TurnTestStep(const uint8_t* base, int32_t dx_now, int64_t now) {
  if (g_turn.state == TurnTest::kOff || g_turn.state == TurnTest::kDone) return;
  const float yaw = LoadBeF32(base, kYaw);
  if (g_turn.state == TurnTest::kWaiting) {
    if (g_turn.gameplay_since_ns == 0) g_turn.gameplay_since_ns = now;
    if (double(now - g_turn.gameplay_since_ns) / 1e9 < g_turn.wait_s) return;
    g_motion.Clear();
    g_turn.state = TurnTest::kRunning;
    g_turn.last_yaw = yaw;
    g_turn.started_ns = now;
    g_turn.sens_at_start = CvarValue(base, kCvarSensitivity);
    g_turn.zoom_at_start = LoadBeF32(base, kZoomScale);
    REXLOG_INFO("codclassic: turn test starts: yaw {:.4f}, sensitivity {:.6g}, m_yaw {:.6g}, cl_mouseAccel {:.6g}, "
                "zoom scale {:.6g}, frame msec {}",
                yaw, g_turn.sens_at_start, CvarValue(base, kCvarMYaw), CvarValue(base, kCvarMouseAccel),
                g_turn.zoom_at_start, LoadBe32(base, kFrameMsec));
    StartTestMouse(1, 0, g_turn.hz, g_turn.counts);
    return;
  }
  // kRunning: the yaw now includes what the game made of the counts handed at the call before.
  g_turn.turned += std::remainder(double(yaw) - double(g_turn.last_yaw), 360.0);
  g_turn.last_yaw = yaw;
  ++g_turn.reads;
  g_turn.handed += dx_now;
  if (dx_now) g_turn.last_hand_ns = now;
  if (g_test_done.load(std::memory_order_acquire) && dx_now == 0 &&
      (g_turn.handed >= g_turn.counts || now - g_turn.last_hand_ns > 500'000'000)) {
    const float sens = CvarValue(base, kCvarSensitivity), m_yaw = CvarValue(base, kCvarMYaw);
    const float zoom = LoadBeF32(base, kZoomScale);
    // yaw -= m_yaw x counts x sensitivity x zoom scale (cl_mouseAccel 0): to the right is negative yaw.
    const double expected = double(g_turn.handed) * double(sens) * double(zoom) * double(m_yaw);
    const double turned = -g_turn.turned;
    REXLOG_INFO("codclassic: turn test: {} counts sent, {} handed in {} reads over {:.1f} ms; the view turned {:.4f} "
                "degrees, expected {:.4f} ({} x {:.6g} x {:.6g} x {:.6g}); off by {:.4f}; against 360: {:.4f} ({})",
                g_test_sent.load(), g_turn.handed, g_turn.reads, double(now - g_turn.started_ns) / 1e6, turned,
                expected, g_turn.handed, double(sens), double(zoom), double(m_yaw), turned - expected, turned - 360.0,
                g_turn.handed == g_turn.counts && std::fabs(turned - 360.0) <= 0.01 ? "PASS" : "FAIL");
    if (sens != g_turn.sens_at_start || zoom != g_turn.zoom_at_start)
      REXLOG_WARN("codclassic: turn test: sensitivity or zoom scale changed during the test");
    g_turn.state = TurnTest::kDone;
  }
}

// codclassic_mouse_sensitivity written into the game's own cvar while chosen; the game's value put back after.
void ApplySensitivity(uint8_t* base) {
  static bool overriding = false;
  static float game_value = 0.0f;
  const uint32_t cvar = LoadBe32(base, kCvarSensitivity);
  if (!cvar) return;
  if (REXCVAR_GET(codclassic_mouse_sens_own)) {
    const float want = float(REXCVAR_GET(codclassic_mouse_sensitivity));
    const float now = LoadBeF32(base, cvar + kCvarValue);
    if (!overriding) {
      game_value = now;
      overriding = true;
      REXLOG_INFO("codclassic: mouse sensitivity {:.6g} (the game's was {:.6g})", double(want), double(now));
    }
    if (now != want) StoreBeF32(base, cvar + kCvarValue, want);
  } else if (overriding) {
    StoreBeF32(base, cvar + kCvarValue, game_value);
    overriding = false;
    REXLOG_INFO("codclassic: mouse sensitivity back to the game's {:.6g}", double(game_value));
  }
}

}  // namespace

namespace codclassic::mouse {

bool Enabled() { return REXCVAR_GET(codclassic_mouse_look) && REXCVAR_GET(mnk_mode); }

bool InGameplay() { return InGame(); }

void Listener::OnMouseMove(rex::ui::MouseEvent& e) {
  UpdateCapture();
  float dx = 0.0f, dy = 0.0f;
  if (capture_.Motion(window, e, &dx, &dy)) AddMotion(dx, dy);
}

void Listener::OnMouseDown(rex::ui::MouseEvent& e) {
  (void)e;  // the buttons go on to the SDK's driver
  UpdateCapture();
}

void Listener::UpdateCapture() {
  if (!window) return;
  // [overnight-1215] 2026-12-15 not while a menu has the mouse (the game's key catchers) or the F2 window is in use
  const bool want = Enabled() && InGame() && !MenuHasMouse() &&
                    window->HasFocus() && codclassic::f2ui::GameGetsInput();
  if (capture_.Update(window, want, "codclassic")) g_motion.Clear();
}

}  // namespace codclassic::mouse

// CL_MouseMove(cmd): the host's whole counts go into the slot it is about to read (mouseIndex), then the game's own
// code turns the view with them and clears the other slot.
REX_HOOK_RAW(CODCLASSIC_CL_MOUSE_MOVE) {
  const int64_t now = NowNs();
  g_last_read_ns.store(now, std::memory_order_relaxed);
  StartDebugMouseOnce();
  TurnTestParse();
  ApplySensitivity(base);

  // [overnight-1215] 2026-12-15 a menu has the mouse: nothing is added to the slots and nothing waits for later.
  g_base.store(base, std::memory_order_release);
  const bool menu = MenuHasMouse() || !codclassic::f2ui::GameGetsInput();  // nor while the F2 window is in use
  if (menu) g_motion.Clear();

  int32_t dx = 0, dy = 0;
  if (!menu && (codclassic::mouse::Enabled() || g_test_mouse_on.load(std::memory_order_relaxed))) {
    static float carry_x = 0.0f, carry_y = 0.0f;  // the fractions stay for the next command (the slots are integers)
    float fx = 0.0f, fy = 0.0f;
    g_motion.Take(now, &fx, &fy);
    fx += carry_x;
    fy += carry_y;
    dx = static_cast<int32_t>(std::trunc(fx));
    dy = static_cast<int32_t>(std::trunc(fy));
    carry_x = fx - float(dx);
    carry_y = fy - float(dy);
  }
  TurnTestStep(base, dx, now);
  if (dx != 0 || dy != 0) {
    const uint32_t slot = (LoadBe32(base, kMouseIndex) & 1u) * 4u;
    StoreBe32(base, kMouseDx + slot, LoadBe32(base, kMouseDx + slot) + uint32_t(dx));
    StoreBe32(base, kMouseDy + slot, LoadBe32(base, kMouseDy + slot) + uint32_t(dy));
  }

  if (g_test_mouse_on.load(std::memory_order_relaxed)) {
    static int64_t window_start = 0, sum_x = 0, sum_y = 0;
    static int reads = 0;
    if (window_start == 0) window_start = now;
    ++reads;
    sum_x += dx;
    sum_y += dy;
    if (now - window_start >= 1'000'000'000) {
      REXLOG_INFO("codclassic: test mouse: {} reads, {},{} counts handed to the game in {:.1f} ms", reads, sum_x,
                  sum_y, double(now - window_start) / 1e6);
      window_start = now;
      sum_x = sum_y = 0;
      reads = 0;
    }
  }

  CODCLASSIC_MOUSE_IMP(CODCLASSIC_CL_MOUSE_MOVE)(ctx, base);
}
