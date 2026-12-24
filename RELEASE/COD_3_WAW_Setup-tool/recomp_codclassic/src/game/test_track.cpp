// codclassic - tests: the player's position and speed, logged once a frame, for frame-rate checks.
// [codclassic] 2026-12-08
//
// Tests only, off by default, campaign only:
//   codclassic_debug_track  "START-END", seconds after the first frame (wall clock). In that window each frame logs
//                           "track T X Y Z VZ" for the local player: T seconds, origin X Y Z, vertical speed VZ.
//                           Jump height and walking distance are then the same numbers at 20, 30, 60, 144 and
//                           uncapped if movement doesn't depend on the frame rate.
// Where the numbers come from (game_sp.xdl, read in the generated code 2026-12-08): Pmove, 0x870287B0, takes a
// pmove_t whose first word is the playerState_t pointer, and stores that pmove_t's address in the module's global
// 0x87301ED0 ("pm") before stepping. The player state is the client's own (not on a stack), so its address is
// taken once from there and read from then on. Its layout matches Quake III's start: +0 commandTime, +12 pm_flags
// (Pmove tests 0x4000, 0x10000 and 0x8 there), +20 origin[3], +32 velocity[3].

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>

#include <rex/cvar.h>
#include <rex/logging.h>

#include "guest_addr.h"  // (same folder: this file is also built into the game modules)

REXCVAR_DEFINE_STRING(codclassic_debug_track, "", "codclassic/Debug",
                      "Tests (campaign): \"START-END\" seconds; logs the player's origin and vertical speed each frame");

namespace {

constexpr uint32_t kPmGlobal = 0x87301ED0;  // game_sp.xdl: the pmove_t* Pmove is stepping
constexpr uint32_t kGameImageLow = 0x87000000, kGameImageHigh = 0x87310000;
// The player's state where every run of 2026-12-08 found it (game_sp.xdl's level.clients[0], in its image): used
// when the pm route finds nothing in the first second of the window (one 20 fps run, 11:24, logged no track lines).
constexpr uint32_t kKnownPlayerState = 0x872D8120;

bool g_parsed = false;
double g_start_s = -1, g_end_s = -1;
uint32_t g_player_state = 0;
std::chrono::steady_clock::time_point g_first;

uint32_t LoadBE32(const uint8_t* base, uint32_t address) {
  uint32_t v;
  std::memcpy(&v, codclassic::guest::At(base, address), 4);
  return __builtin_bswap32(v);
}

float LoadBEFloat(const uint8_t* base, uint32_t address) {
  const uint32_t bits = LoadBE32(base, address);
  float f;
  std::memcpy(&f, &bits, 4);
  return f;
}

bool InGuestData(uint32_t address) { return address >= 0x40000000u && address < 0xA0000000u; }

}  // namespace

// Called once a frame from the frame hook (test_start.cpp), on the game's main thread.
void CodclassicDebugTrackFrame(uint8_t* base) {
#if !defined(CODCLASSIC_MP)
  if (!g_parsed) {
    g_parsed = true;
    g_first = std::chrono::steady_clock::now();
    const std::string text = REXCVAR_GET(codclassic_debug_track);
    const size_t dash = text.find('-');
    if (!text.empty() && dash != std::string::npos) {
      g_start_s = std::atof(text.substr(0, dash).c_str());
      g_end_s = std::atof(text.substr(dash + 1).c_str());
    }
  }
  if (g_start_s < 0) return;
  const double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - g_first).count();
  if (t < g_start_s || t > g_end_s) return;
  if (g_player_state == 0) {
    // game_sp.xdl must be loaded (its image holds the global) and have stepped the player once.
    const uint32_t pm = LoadBE32(base, kPmGlobal);
    const uint32_t ps = InGuestData(pm) ? LoadBE32(base, pm) : 0;
    if (!InGuestData(ps)) {
      if (t < g_start_s + 1.0) return;
      g_player_state = kKnownPlayerState;
      REXLOG_INFO("codclassic: track: pm 0x{:08X} leads nowhere; the known player state 0x{:08X}", pm,
                  kKnownPlayerState);
      return;
    }
    g_player_state = ps;
    REXLOG_INFO("codclassic: track: player state at 0x{:08X} (pm 0x{:08X}, game image {:08X}-{:08X})", ps, pm,
                kGameImageLow, kGameImageHigh);
  }
  const uint32_t ps = g_player_state;
  REXLOG_INFO("codclassic: track {:.4f} {:.3f} {:.3f} {:.3f} {:.3f} ct={}", t, LoadBEFloat(base, ps + 20),
              LoadBEFloat(base, ps + 24), LoadBEFloat(base, ps + 28), LoadBEFloat(base, ps + 40),
              static_cast<int32_t>(LoadBE32(base, ps)));
#else
  (void)base;
#endif
}
