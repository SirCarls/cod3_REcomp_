// codclassic - tests: controller buttons pressed at set times. [codclassic] 2026-12-08
//
// Tests only, off by default:
//   codclassic_debug_pad   "SECONDS=BUTTON;SECONDS=BUTTON;...", seconds after the program's first controller read
//                          (wall clock, so the same at any frame rate). Each press is held 150 ms on the first
//                          controller. BUTTON: A B X Y START BACK UP DOWN LEFT RIGHT LB RB LS RS.
//                          Example: "40=A;41=A" gets past a level's "Press A to Start the Mission".
// A level's briefing waits for a controller button, which a console command can't give (run r2, 2026-12-08: the
// training level loaded and held at that screen). The presses go into the game's own controller read,
// XInputGetState(user r3, state r4) -> error r3, a two-line wrapper of XamInputGetState: campaign 0x82129EE0,
// multiplayer 0x821383E0 (each the only caller of the import, found in the generated code). As Call of Duty 2's
// cod2_debug_buttons (recomp_cod2/src/game/test_start.cpp): with no controller, it answers as one connected, at rest.

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>

#include "guest_addr.h"  // (same folder: this file is also built into the game modules)

REXCVAR_DEFINE_STRING(codclassic_debug_pad, "", "codclassic/Debug",
                      "Tests: controller buttons at set times, \"SECONDS=BUTTON;...\" (A B X Y START BACK UP DOWN "
                      "LEFT RIGHT LB RB LS RS), each held 150 ms on the first controller");

#if defined(CODCLASSIC_MP)
#define CODCLASSIC_XINPUT_GET_STATE sub_821383E0
#else
#define CODCLASSIC_XINPUT_GET_STATE sub_82129EE0
#endif
#define CODCLASSIC_PAD_IMP_(name) __imp__##name
#define CODCLASSIC_PAD_IMP(name) CODCLASSIC_PAD_IMP_(name)

REX_EXTERN(CODCLASSIC_PAD_IMP(CODCLASSIC_XINPUT_GET_STATE));

void CodclassicDebugWatchPoll(uint8_t* base);  // test_watch.cpp

namespace {

using Clock = std::chrono::steady_clock;
constexpr double kHoldSeconds = 0.150;

struct Press {
  double at;
  uint16_t bits;
  std::string name;
  bool logged = false;
};

std::vector<Press> g_presses;
bool g_parsed = false;
Clock::time_point g_first_read{};

uint16_t ButtonBits(const std::string& name) {
  static const struct { const char* name; uint16_t bits; } kButtons[] = {
      {"UP", 0x0001},    {"DOWN", 0x0002}, {"LEFT", 0x0004}, {"RIGHT", 0x0008}, {"START", 0x0010},
      {"BACK", 0x0020},  {"LS", 0x0040},   {"RS", 0x0080},   {"LB", 0x0100},    {"RB", 0x0200},
      {"A", 0x1000},     {"B", 0x2000},    {"X", 0x4000},    {"Y", 0x8000}};
  for (const auto& b : kButtons)
    if (name == b.name) return b.bits;
  return 0;
}

void Parse(const std::string& text) {
  size_t start = 0;
  while (start < text.size()) {
    size_t end = text.find(';', start);
    if (end == std::string::npos) end = text.size();
    const std::string item = text.substr(start, end - start);
    const size_t eq = item.find('=');
    if (eq != std::string::npos) {
      char* parse_end = nullptr;
      const std::string number = item.substr(0, eq);
      const double at = std::strtod(number.c_str(), &parse_end);
      const std::string name = item.substr(eq + 1);
      const uint16_t bits = ButtonBits(name);
      if (parse_end && *parse_end == '\0' && at >= 0.0 && bits)
        g_presses.push_back({at, bits, name});
      else
        REXLOG_WARN("codclassic: debug pad step \"{}\" not understood; skipped", item);
    }
    start = end + 1;
  }
}

uint32_t LoadBE32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }
void StoreBE32(uint8_t* p, uint32_t v) { p[0] = uint8_t(v >> 24); p[1] = uint8_t(v >> 16); p[2] = uint8_t(v >> 8); p[3] = uint8_t(v); }
uint16_t LoadBE16(const uint8_t* p) { return uint16_t(p[0] << 8 | p[1]); }
void StoreBE16(uint8_t* p, uint16_t v) { p[0] = uint8_t(v >> 8); p[1] = uint8_t(v); }

}  // namespace

REX_HOOK_RAW(CODCLASSIC_XINPUT_GET_STATE) {
  const uint32_t user = ctx.r3.u32, state = ctx.r4.u32;
  CODCLASSIC_PAD_IMP(CODCLASSIC_XINPUT_GET_STATE)(ctx, base);
  if (user == 0) CodclassicDebugWatchPoll(base);
  if (user != 0 || state == 0) return;
  if (!g_parsed) {  // the game's main thread reads the controllers, so this runs there once
    g_parsed = true;
    g_first_read = Clock::now();
    Parse(REXCVAR_GET(codclassic_debug_pad));
  }
  if (g_presses.empty()) return;
  const double elapsed = std::chrono::duration<double>(Clock::now() - g_first_read).count();
  for (Press& p : g_presses) {
    if (elapsed < p.at || elapsed >= p.at + kHoldSeconds) continue;
    uint8_t* s = codclassic::guest::At(base, state);
    if (ctx.r3.u32 != 0) {  // no controller: answer as a connected one at rest
      std::memset(s, 0, 16);
      ctx.r3.u64 = 0;
    }
    StoreBE32(s, LoadBE32(s) + 1);  // dwPacketNumber: the state changed
    StoreBE16(s + 4, LoadBE16(s + 4) | p.bits);
    if (!p.logged) {
      p.logged = true;
      REXLOG_INFO("codclassic: test pad: {} pressed at {:.1f} s", p.name, elapsed);
    }
  }
}
