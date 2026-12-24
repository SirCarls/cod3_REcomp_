// waw - World at War: what a level script does for the first player alone, every player of a split screen sees.
// [split-detail] 2026-12-22
//
// Each player at the screen has effects, tracers and moving things of their own (effects: 8216DC28, the player's number
// * 0x1270; tracers: CG_AllocLocalEntity, 821152E8; things: 822FB650), and a view shows only its player's. What the
// server's scripts do reaches every player. The players' scripts name the player, playfx(0, ...), and most go through
// all of them. The functions listed in waw_split_screen_scripts.cpp only name the first: a mortar shakes everyone's
// view, but the others don't see the blast. bulletTracer has no player at all; the game always takes the first.

#include <cstdint>

#include <rex/hook.h>

#include "game/guest.h"
#include "generated/default/waw_pch.h"
#include "guest_memory/guest_words.h"
#include "waw_level_scripts.h"
#include "waw_split_screen.h"

namespace waw::split_detail {
namespace {

using cod3::guest::Call;
using guest_memory::GuestWords;

// Does for the other players what the game does for the first. Made before the game does it: an effect takes random
// numbers (_rand, 8244BAF0, one row of them for each thread), and the others' get the same ones as the first player's.
// So it looks alike in every view, and afterwards the row goes on as if there were only the first player.
class OtherPlayers {
 public:
  OtherPlayers(PPCContext& ctx, uint8_t* base)
      : call_(ctx, base), words_(base), random_(RandomOfThisThread()), before_(words_.Word(random_)) {}

  // Runs `step(call, player)` for every player at the screen but the first, whom the game has served by now.
  template <class Step>
  void Serve(const Step& step) {
    const uint32_t after = words_.Word(random_);
    const int players = Players(words_);
    for (int player = 1; player < players; ++player) {
      words_.SetWord(random_, before_);
      step(call_, uint64_t(player));
    }
    words_.SetWord(random_, after);
  }

 private:
  uint32_t RandomOfThisThread() {
    constexpr uint32_t kGetThreadData = 0x82450400, kRandom = 0x14;
    return uint32_t(call_.Invoke(kGetThreadData)) + kRandom;
  }

  Call call_;
  const GuestWords words_;
  const uint32_t random_, before_;   // where the last random number is, and what it was
};

// Whether the running script does this for the first player alone, and the others are to have it too.
bool OthersMissThis(uint32_t player, uint8_t* base) {
  return player == 0 && Players(GuestWords(base)) > 1 && Detail().On() &&
         PlayersScripts().ShowsToFirstPlayerAlone(GuestWords(base));
}

// While a script's bulletTracer runs: a gun's own tracers come from the server's events, for every player.
class ScriptTracer {
 public:
  ScriptTracer() { Running() = true; }
  ~ScriptTracer() { Running() = false; }
  static bool& Running() {
    static thread_local bool running = false;
    return running;
  }
};

// While the things of the other players go on the list that the game has made for the first one's.
class SameList {
 public:
  SameList() { Open() = true; }
  ~SameList() { Open() = false; }
  static bool& Open() {
    static thread_local bool open = false;
    return open;
  }
};

}  // namespace
}  // namespace waw::split_detail

// The last step of the players' scripts' playfx: the player, the effect, its angles and its place.
REX_EXTERN(__imp__sub_822F8D28);
REX_HOOK_RAW(sub_822F8D28) {
  using namespace waw::split_detail;
  if (!OthersMissThis(ctx.r3.u32, base)) return __imp__sub_822F8D28(ctx, base);
  const uint32_t effect = ctx.r4.u32, angles = ctx.r5.u32, place = ctx.r6.u32;
  OtherPlayers others(ctx, base);
  __imp__sub_822F8D28(ctx, base);
  others.Serve([&](Call& call, uint64_t other) { call.Invoke(0x822F8D28, {other, effect, angles, place}); });
}

// The players' scripts' bulletTracer. Not every call makes a tracer (cg_tracerchance).
REX_EXTERN(__imp__sub_822F95D0);
REX_HOOK_RAW(sub_822F95D0) {
  const waw::split_detail::ScriptTracer running;
  __imp__sub_822F95D0(ctx, base);
}

// CG_SpawnTracer: the player, where it starts and where it ends.
REX_EXTERN(__imp__sub_82133AC0);
REX_HOOK_RAW(sub_82133AC0) {
  using namespace waw::split_detail;
  if (ctx.r3.u32 != 0 || !ScriptTracer::Running() || !Detail().On()) return __imp__sub_82133AC0(ctx, base);
  const uint32_t start = ctx.r4.u32, end = ctx.r5.u32;
  OtherPlayers others(ctx, base);
  __imp__sub_82133AC0(ctx, base);
  others.Serve([&](Call& call, uint64_t other) { call.Invoke(0x82133AC0, {other, start, end}); });
}

// The last step of the players' scripts' getentarray: gives the script a list of a player's things that have this text
// in this field.
REX_EXTERN(__imp__sub_822FB650);
REX_HOOK_RAW(sub_822FB650) {
  using namespace waw::split_detail;
  if (!OthersMissThis(ctx.r5.u32, base)) return __imp__sub_822FB650(ctx, base);
  const uint32_t field = ctx.r3.u32, text = ctx.r4.u32;
  OtherPlayers others(ctx, base);
  __imp__sub_822FB650(ctx, base);
  const SameList same_list;
  others.Serve([&](Call& call, uint64_t other) { call.Invoke(0x822FB650, {field, text, other}); });
}

// Scr_MakeArray: begins a new list for a script of this program (1: the players').
REX_EXTERN(__imp__sub_823269A8);
REX_HOOK_RAW(sub_823269A8) {
  if (ctx.r3.u32 == 1 && waw::split_detail::SameList::Open()) return;
  __imp__sub_823269A8(ctx, base);
}
