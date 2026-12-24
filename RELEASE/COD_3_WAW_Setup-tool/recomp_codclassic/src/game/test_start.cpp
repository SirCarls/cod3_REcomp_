// codclassic - test runs straight into a level: a console command after the game's first frames.
// [acct2-uo]
//
// Tests only, off by default:
//   codclassic_debug_start_command  a console command (for example "devmap <map>" or "map <map>"), run once
//                                   through the game's own command buffer
//   codclassic_debug_start_delay    seconds after the game's first event loop (default 10), so the front end
//                                   has opened before the command runs
//   codclassic_debug_script         [codclassic 2026-12-08] a timed list for gameplay tests,
//                                   "SECONDS:command|SECONDS:command|...", each run once when that many seconds
//                                   have passed since the first event loop (wall clock, so the same at any
//                                   frame rate). Example: "12:devmap training|30:+forward|33:-forward|34:+attack"
// Not a test switch ([codclassic] 2026-12-08, the frame-rate rule): the same at any frame rate, players' movement steps
// in fixed pieces. The game modules already hold Quake III's fixed step (game_sp's ClientThink at 0x87033F8C clamps
// pmove_msec to 8..33 and rounds each command's serverTime up to a multiple of it when pmove_fixed is set; cgame_sp
// registers both too, as system-info cvars), but pmove_fixed defaults to "0", so movement stepped by each frame's
// whole milliseconds and jumps differed with the frame rate. The port sets it at the first frame, before any map:
//   codclassic_fixed_movement   default on: "set pmove_fixed 1"
//   codclassic_movement_msec    the step, 8-33 ms (default 8, the modules' own default; 125 steps a second)
// One for the whole game (the server's rule), so every local player gets the same.
// The command goes in with Cbuf_AddText, from inside a hook on Com_EventLoop, which Quake III's frame calls once
// a frame on the game's main thread. Addresses (x360-family's names, the "selfname" pass: each function's own
// strings name it): campaign Cbuf_AddText 0x82071190, Com_EventLoop 0x8207DAD0; multiplayer 0x8207A960,
// 0x82087168.

#include <algorithm>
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

REXCVAR_DEFINE_STRING(codclassic_debug_start_command, "", "codclassic/Debug",
                      "Tests: a console command the game runs once, codclassic_debug_start_delay seconds "
                      "after its first frame (for example \"devmap <map>\")");
REXCVAR_DEFINE_INT32(codclassic_debug_start_delay, 10, "codclassic/Debug",
                     "Tests: seconds before codclassic_debug_start_command runs")
    .range(0, 600);
REXCVAR_DEFINE_BOOL(codclassic_fixed_movement, true, "codclassic/Gameplay",
                    "Movement in fixed steps (the game's pmove_fixed), so jumps and movement are the same at any "
                    "frame rate");
REXCVAR_DEFINE_INT32(codclassic_movement_msec, 8, "codclassic/Gameplay",
                     "The fixed movement step in milliseconds (the game's pmove_msec, 8-33)")
    .range(8, 33);
REXCVAR_DEFINE_STRING(codclassic_debug_script, "", "codclassic/Debug",
                      "Tests: timed console commands, \"SECONDS:command|SECONDS:command|...\", each run once "
                      "that many seconds after the first frame");

#if defined(CODCLASSIC_MP)
#define CODCLASSIC_CBUF_ADD_TEXT sub_8207A960
#define CODCLASSIC_COM_EVENT_LOOP sub_82087168
#else
#define CODCLASSIC_CBUF_ADD_TEXT sub_82071190
#define CODCLASSIC_COM_EVENT_LOOP sub_8207DAD0
#endif
#define CODCLASSIC_IMP_(name) __imp__##name
#define CODCLASSIC_IMP(name) CODCLASSIC_IMP_(name)

REX_EXTERN(CODCLASSIC_IMP(CODCLASSIC_CBUF_ADD_TEXT));   // Cbuf_AddText(text r3)
REX_EXTERN(CODCLASSIC_IMP(CODCLASSIC_COM_EVENT_LOOP));  // Com_EventLoop() -> r3

void CodclassicDebugTrackFrame(uint8_t* base);  // test_track.cpp

namespace {

using Clock = std::chrono::steady_clock;

Clock::time_point g_first_frame{};  // only touched on the game's main thread
bool g_command_sent = false;
bool g_movement_set = false;

// codclassic_debug_script, parsed on first use: (seconds, command) in the order given.
struct ScriptStep {
  double seconds;
  std::string command;
};
std::vector<ScriptStep> g_script;
size_t g_script_next = 0;
bool g_script_parsed = false;

void ParseScript(const std::string& text) {
  size_t start = 0;
  while (start <= text.size()) {
    size_t end = text.find('|', start);
    if (end == std::string::npos) end = text.size();
    const std::string item = text.substr(start, end - start);
    const size_t colon = item.find(':');
    if (colon != std::string::npos && colon > 0) {
      char* parse_end = nullptr;
      const std::string number = item.substr(0, colon);
      const double seconds = std::strtod(number.c_str(), &parse_end);
      if (parse_end && *parse_end == '\0' && seconds >= 0.0) {
        g_script.push_back({seconds, item.substr(colon + 1)});
      } else {
        REXLOG_WARN("codclassic: debug script step \"{}\" has no valid time; skipped", item);
      }
    } else if (!item.empty()) {
      REXLOG_WARN("codclassic: debug script step \"{}\" has no \"SECONDS:\"; skipped", item);
    }
    start = end + 1;
  }
}

// Appends `command` and a line end to the game's command buffer. Runs inside a hook on the game's main thread:
// the text is written to the guest stack well below the current frame, the call gets a frame of its own below
// that, and the whole register state is put back afterwards, so the hooked function sees nothing.
void QueueCommand(PPCContext& ctx, uint8_t* base, const std::string& command) {
  const std::string text = command + "\n";
  const PPCContext saved = ctx;
  const uint32_t text_address = (ctx.r1.u32 - 0x400u - static_cast<uint32_t>(text.size())) & ~0xFu;
  std::memcpy(codclassic::guest::At(base, text_address), text.c_str(), text.size() + 1);
  ctx.r1.u32 = text_address - 0x100u;
  ctx.r3.u64 = text_address;
  CODCLASSIC_IMP(CODCLASSIC_CBUF_ADD_TEXT)(ctx, base);
  ctx = saved;
  ctx.fpscr.restoreGuestBits(saved.fpscr.csr);
}

}  // namespace

REX_HOOK_RAW(CODCLASSIC_COM_EVENT_LOOP) {
  if (g_first_frame == Clock::time_point{}) g_first_frame = Clock::now();
  CodclassicDebugTrackFrame(base);
  if (!g_movement_set) {
    g_movement_set = true;
    if (REXCVAR_GET(codclassic_fixed_movement)) {
      const std::string command = "set pmove_fixed 1; set pmove_msec " +
                                  std::to_string(std::clamp(REXCVAR_GET(codclassic_movement_msec), 8, 33));
      REXLOG_INFO("codclassic: fixed movement step: \"{}\"", command);
      QueueCommand(ctx, base, command);
      return CODCLASSIC_IMP(CODCLASSIC_COM_EVENT_LOOP)(ctx, base);  // one command a frame
    }
  }
  if (!g_script_parsed) {
    g_script_parsed = true;
    ParseScript(REXCVAR_GET(codclassic_debug_script));
  }
  if (g_script_next < g_script.size()) {
    const double elapsed = std::chrono::duration<double>(Clock::now() - g_first_frame).count();
    // At most one step a frame: the command buffer runs each before the next frame's step goes in.
    if (elapsed >= g_script[g_script_next].seconds) {
      const ScriptStep& step = g_script[g_script_next++];
      REXLOG_INFO("codclassic: test script at {:.1f} s: \"{}\"", elapsed, step.command);
      QueueCommand(ctx, base, step.command);
    }
  }
  if (!g_command_sent) {
    const std::string command = REXCVAR_GET(codclassic_debug_start_command);
    if (command.empty()) {
      g_command_sent = true;  // nothing to do; stop checking
    } else {
      const auto now = Clock::now();
      if (now - g_first_frame >= std::chrono::seconds(REXCVAR_GET(codclassic_debug_start_delay))) {
        g_command_sent = true;
        REXLOG_INFO("codclassic: test start command \"{}\"", command);
        QueueCommand(ctx, base, command);
      }
    }
  }
  CODCLASSIC_IMP(CODCLASSIC_COM_EVENT_LOOP)(ctx, base);
}
