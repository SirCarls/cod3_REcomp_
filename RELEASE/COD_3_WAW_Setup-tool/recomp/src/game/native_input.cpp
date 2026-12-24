// cod3 - [native1201] 2026-12-01 UNTESTED (E-input, for thread2): the game's XInput wrappers answered natively
// (game/native_input.h). Both programs: the wrappers' names are the campaign's; game/mp/mp_aliases.h makes them
// cod3mp's (mp/config/campaign_map.tsv rows sub_82344F90 / sub_82344F98 / sub_82344FA8).

#include "game/native_input.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/input/input.h>
#include <rex/input/input_system.h>
#include <rex/logging.h>
#include <rex/runtime.h>
#include <rex/system/kernel_state.h>
#include <rex/system/xtypes.h>

#include "game/button_prompts.h"  // AfterPadRead
#include "game/guest.h"
#include "game/rumble.h"  // OnSetState

// [native1201] review C4b/C5: a test switch (cod3/Debug, as the tree's other proof switches), one for the whole screen:
// it picks the path every player's pads take; it is not a per-player setting (players 2-4 have no _pN of it).
REXCVAR_DEFINE_BOOL(cod3_native_input, false, "cod3/Debug",
                    "Test switch, one for the whole screen (every player): controllers and keys reach the game "
                    "through the port's own code instead of the emulated XAM calls (the same pads, order, controller "
                    "kinds and quick presses)")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

REXCVAR_DEFINE_INT32(cod3_debug_input_trace, 0, "cod3/Debug",
                     "Log each player's controller state the game reads whenever it changes, up to this many lines "
                     "(0: off), and each vibration it asks for: to compare two runs button for button")
    .range(0, 1000000)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

// The wrappers' original code: each ends in the SDK's XAM import (the path with cod3_native_input off).
REX_EXTERN(__imp__sub_82344F90);
REX_EXTERN(__imp__sub_82344F98);
REX_EXTERN(__imp__sub_82344FA8);

namespace cod3::native_input {
namespace {

using rex::X_RESULT;  // the X_ERROR_* macros (rex/system/xtypes.h) name it unqualified

using rex::input::X_INPUT_CAPABILITIES;
using rex::input::X_INPUT_STATE;
using rex::input::X_INPUT_VIBRATION;

// The XInput flags the game can pass (XDK): a gamepad, and "any user".
constexpr uint32_t kFlagGamepad = 0x01;
constexpr uint32_t kFlagAnyUser = 1u << 30;

rex::input::InputSystem* Input() {
  auto* kernel = rex::system::kernel_state();
  auto* runtime = kernel ? kernel->emulator() : nullptr;
  auto* input = runtime ? static_cast<rex::input::InputSystem*>(runtime->input_system()) : nullptr;
  if (!input) {  // [native1201] review C6: said once, so a silent "no controllers" isn't taken for an input bug
    static std::once_flag told;
    std::call_once(told, [] {
      REXLOG_ERROR("cod3: input: the SDK's input system isn't there; the native path reads no controllers "
                   "(cod3_native_input)");
    });
  }
  return input;
}

// A guest buffer as the host sees it (the SDK's own translation: on Windows the physical views are offset).
template <typename T>
T* Guest(uint32_t address) {
  if (!address) return nullptr;
  auto* kernel = rex::system::kernel_state();
  return kernel && kernel->memory() ? kernel->memory()->TranslateVirtual<T*>(address) : nullptr;
}

// A query for another kind of device (flags name one, not the gamepad) finds none.
bool OtherDeviceKind(uint32_t flags) { return (flags & 0xFF) && !(flags & kFlagGamepad); }

// User 0xFF (any) and the ANY_USER flag read user 0, as on the console's default port.
uint32_t UserFor(uint32_t user, uint32_t flags) {
  return ((user & 0xFF) == 0xFF || (flags & kFlagAnyUser)) ? 0u : user;
}

uint32_t NativeGetState(uint32_t user, uint32_t flags, uint32_t state) {
  if (OtherDeviceKind(flags)) return X_ERROR_DEVICE_NOT_CONNECTED;
  auto* input = Input();
  if (!input) return X_ERROR_DEVICE_NOT_CONNECTED;
  return uint32_t(input->GetState(UserFor(user, flags), Guest<X_INPUT_STATE>(state)));
}

uint32_t NativeGetCapabilities(uint32_t user, uint32_t flags, uint32_t caps) {
  if (!caps) return X_ERROR_BAD_ARGUMENTS;
  if (OtherDeviceKind(flags)) return X_ERROR_DEVICE_NOT_CONNECTED;
  auto* input = Input();
  if (!input) return X_ERROR_DEVICE_NOT_CONNECTED;
  return uint32_t(input->GetCapabilities(UserFor(user, flags), flags, Guest<X_INPUT_CAPABILITIES>(caps)));
}

uint32_t NativeSetState(uint32_t user, uint32_t vibration) {
  if (!vibration) return X_ERROR_BAD_ARGUMENTS;
  auto* input = Input();
  if (!input) return X_ERROR_DEVICE_NOT_CONNECTED;
  // XamInputSetState takes only user 0xFF as user 0 (no flags in this call).
  return uint32_t(input->SetState((user & 0xFF) == 0xFF ? 0u : user, Guest<X_INPUT_VIBRATION>(vibration)));
}

// cod3_debug_input_trace: one line per change of a user's pad state as the game ends up reading it, with the user's
// read count and the time since the trace's first line (review C1: so a state the game saw for one read only can be
// told from a real difference), and each vibration. Reads and vibrations share one cap (review C2): reaching it is
// logged once ("trace cap reached"), and the compare tool fails a log that has that line.
struct Seen {
  bool any = false;
  uint32_t result = 0;
  std::array<uint8_t, 12> pad{};  // the X_INPUT_GAMEPAD bytes (packet number left out: it differs by design)
};
std::mutex g_trace_mutex;
std::array<Seen, 4> g_seen;
std::array<uint64_t, 4> g_reads{};  // reads per user since the trace started (under g_trace_mutex)
std::atomic<int> g_trace_lines{0};
std::chrono::steady_clock::time_point g_trace_start{};

// One more trace line allowed (and counted)? False from the cap on; the line at the cap says so once.
bool TakeTraceLine() {
  const int want = REXCVAR_GET(cod3_debug_input_trace);
  if (want <= 0) return false;
  int now = g_trace_lines.load(std::memory_order_relaxed);
  while (now < want) {
    if (g_trace_lines.compare_exchange_weak(now, now + 1, std::memory_order_relaxed)) {
      if (now + 1 == want) REXLOG_INFO("cod3: input trace: trace cap reached ({} lines); nothing more is logged", want);
      return now + 1 < want;
    }
  }
  return false;
}

double TraceMs() {
  const auto now = std::chrono::steady_clock::now();
  std::lock_guard lock(g_trace_mutex);
  if (g_trace_start == std::chrono::steady_clock::time_point{}) g_trace_start = now;
  return std::chrono::duration<double, std::milli>(now - g_trace_start).count();
}

std::atomic<int64_t> g_last_read_ns{0};  // [microstutter] 2026-12-21
void NoteRead() {
  const auto now = std::chrono::steady_clock::now().time_since_epoch();
  g_last_read_ns.store(std::chrono::duration_cast<std::chrono::nanoseconds>(now).count(), std::memory_order_relaxed);
}

void TraceRead(uint8_t* base, uint32_t user, uint32_t result, uint32_t state) {
  if (REXCVAR_GET(cod3_debug_input_trace) <= 0 || user > 3) return;
  Seen now;
  now.any = true;
  now.result = result;
  if (result == 0 && state >= 0x10000 && state < 0xC0000000u)
    for (size_t i = 0; i < now.pad.size(); ++i) now.pad[i] = cod3::guest::ReadU8(base, state + 4 + uint32_t(i));
  uint64_t read;
  {
    std::lock_guard lock(g_trace_mutex);
    read = ++g_reads[user];
    Seen& last = g_seen[user];
    if (last.any && last.result == now.result && last.pad == now.pad) return;
    last = now;
  }
  if (!TakeTraceLine()) return;
  const auto& p = now.pad;
  REXLOG_INFO("cod3: input trace: {} user {} read {} t {:.1f} result {:X} buttons {:02X}{:02X} triggers {} {} "
              "sticks {} {} {} {}",
              Enabled() ? "native" : "xam", user, read, TraceMs(), result, p[0], p[1], p[2], p[3],
              int16_t(p[4] << 8 | p[5]), int16_t(p[6] << 8 | p[7]), int16_t(p[8] << 8 | p[9]),
              int16_t(p[10] << 8 | p[11]));
}

void TraceVibration(uint8_t* base, uint32_t user, uint32_t vibration, uint32_t result) {
  if (!TakeTraceLine()) return;
  const bool readable = vibration >= 0x10000 && vibration < 0xC0000000u;
  REXLOG_INFO("cod3: input trace: {} vibration user {} left {} right {} result {:X}", Enabled() ? "native" : "xam",
              user, readable ? cod3::guest::ReadU16(base, vibration) : 0,
              readable ? cod3::guest::ReadU16(base, vibration + 2) : 0, result);
}

}  // namespace

bool Enabled() {
  static const bool enabled = REXCVAR_GET(cod3_native_input);  // restart: one path for the whole session
  return enabled;
}

void SetStateRaw(PPCContext& ctx, uint8_t* base) {
  const uint32_t user = ctx.r3.u32, vibration = ctx.r4.u32;
  if (Enabled()) {
    ctx.r3.u64 = NativeSetState(user, vibration);
  } else {
    __imp__sub_82344FA8(ctx, base);
  }
  TraceVibration(base, user, vibration, ctx.r3.u32);
}

int64_t LastReadNs() { return g_last_read_ns.load(std::memory_order_relaxed); }  // [microstutter]

}  // namespace cod3::native_input

using cod3::native_input::Enabled;

// XInputGetState(user r3, XINPUT_STATE* r4): the pads the game reads (every reader: the pad layer 0x820E7A40,
// 0x820E7B70, 0x820E7CC0 and 0x82377270), then the port's own work on what was read (button_prompts AfterPadRead).
REX_HOOK_RAW(sub_82344F98) {
  const uint32_t user = ctx.r3.u32;
  const uint32_t state = ctx.r4.u32;
  if (Enabled()) {
    ctx.r3.u64 = cod3::native_input::NativeGetState(user, 0, state);
  } else {
    __imp__sub_82344F98(ctx, base);
  }
  cod3::native_input::NoteRead();  // [microstutter] 2026-12-21
  cod3::prompts::AfterPadRead(ctx, base, user, state);
  cod3::native_input::TraceRead(base, user, ctx.r3.u32, state);
}

// XInputGetCapabilities(user r3, flags r4, XINPUT_CAPABILITIES* r5) (the pad layer 0x820E7A40, 0x820E7B70).
REX_HOOK_RAW(sub_82344F90) {
  if (Enabled()) {
    ctx.r3.u64 = cod3::native_input::NativeGetCapabilities(ctx.r3.u32, ctx.r4.u32, ctx.r5.u32);
  } else {
    __imp__sub_82344F90(ctx, base);
  }
}

// XInputSetState(user r3, XINPUT_VIBRATION* r4): rumble's hold-back of player 1's speeds, then sent (SetStateRaw).
REX_HOOK_RAW(sub_82344FA8) { cod3::rumble::OnSetState(ctx, base); }
