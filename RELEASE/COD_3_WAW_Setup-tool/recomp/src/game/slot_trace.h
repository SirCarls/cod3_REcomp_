// cod3 - [rexglue-native thread2] 2026-12-01 P16 debug lane: shared slots checked by view, pass and thread.
// DRAFT, UNTESTED (paper; -fsyntax-only only).
//
// The P16 signature is per-view or per-pass state kept in one process-wide slot: a writer for one view or pass, a
// reader for another (another thread, a later view, a later pass). With cod3_debug_shared_slots on, each slot keeps
// per view the pass (list) and thread of its last write; a read for that view counts when nothing was written for
// it ("missing"), when the last write was for another pass, and (for slots meant to stay on one thread) when it was
// written on another thread. Once a second, per slot and view: writes, reads and the three counts. Expected after the
// P16 root change: every count 0 at SP and at 2, 3, 4 players (P16-SWEEP.md section 9). Off (the default) each call
// is one relaxed load of the switch.
//
// view: the game's own identity (cod3mp: the scene's r3 + 40, the menu system's player; the campaign 0), -1 none.
// pass: the list number (g_frames) or a per-call number the slot's owner gives; -1 when it doesn't apply.
// Header only (inline), so no CMake change: the switch is defined in ngl_side.cpp (built in both programs).
#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <thread>

#include <rex/cvar.h>
#include <rex/logging.h>

REXCVAR_DECLARE(bool, cod3_debug_shared_slots);

namespace cod3::slot_trace {

enum Slot : int {
  kSceneView = 0,     // post_effects.cpp: the scene end's view, read by effect 10 (KeepMenuBlurView)
  kMenuBlurArm,       // the game's per-view menu blur arm (cod3mp 0x82BCC8C0 + 4v): menu writes, scene end consumes
  kPostEffectWords,   // ngl_side.cpp g_post_effects[type]: one record per type for every view (H1/H3)
  kFilmTime,          // ngl_side.cpp g_film_time (post effect 7's time)
  kHeatStrip,         // ngl_side.cpp g_heat_strips: the first view's strip for the whole picture
  kBlurInset,         // post_effects.cpp ScaleBlur/RestoreBlur: the game's one inset word (cod3mp 0x825D68F4)
  kGunApproachDvar,   // helpers/vehicles/fix-v2 gun_approach.cpp: the rate dvar's value lent for one call (V2)
  kSlots
};
inline constexpr const char* kSlotNames[kSlots] = {"scene view", "menu blur arm", "post effect words",
                                                   "film time", "heat haze strip", "motion blur inset",
                                                   "gun approach dvar (lent)"};

struct SlotState {
  std::atomic<uint64_t> last{~uint64_t{0}};  // pass (24 bits) | thread (32 bits) of this view's last write
  std::atomic<uint64_t> writes{0}, reads{0}, missing{0}, other_pass{0}, other_thread{0};
};
// one state per slot and view (index view + 1: -1 "no view", 0..3 the players; -2 counts as -1)
inline std::array<std::array<SlotState, 5>, kSlots> g_slots;
inline std::atomic<int64_t> g_next_report_ms{0};

inline bool On() { return REXCVAR_GET(cod3_debug_shared_slots); }

inline uint32_t ThreadTag() {
  return static_cast<uint32_t>(std::hash<std::thread::id>{}(std::this_thread::get_id()));
}
inline uint64_t Pack(int64_t pass) { return ((uint64_t(pass) & 0xFFFFFF) << 32) | ThreadTag(); }
inline int Index(int view) { return view >= 0 && view < 4 ? view + 1 : 0; }

inline void Report() {
  const int64_t now = std::chrono::duration_cast<std::chrono::milliseconds>(
                          std::chrono::steady_clock::now().time_since_epoch())
                          .count();
  int64_t next = g_next_report_ms.load(std::memory_order_relaxed);
  if (now < next || !g_next_report_ms.compare_exchange_strong(next, now + 1000)) return;
  if (next == 0) return;  // the first second starts now
  for (int s = 0; s < kSlots; ++s) {
    for (int v = 0; v < 5; ++v) {
      SlotState& st = g_slots[s][v];
      const uint64_t w = st.writes.exchange(0), r = st.reads.exchange(0);
      if (!w && !r) continue;
      REXLOG_INFO("cod3: shared slot {} view {}: {} writes, {} reads; reads with no write for the view {}, of "
                  "another pass {}, on another thread {} (cod3_debug_shared_slots)",
                  kSlotNames[s], v - 1, w, r, st.missing.exchange(0), st.other_pass.exchange(0),
                  st.other_thread.exchange(0));
    }
  }
}

// At a write of the slot (the writer's view and pass)
inline void Write(Slot s, int view, int64_t pass) {
  if (!On()) return;
  SlotState& st = g_slots[s][Index(view)];
  st.last.store(Pack(pass), std::memory_order_relaxed);
  st.writes.fetch_add(1, std::memory_order_relaxed);
  Report();
}

// At a read of the slot for this view and pass (pass -1: not compared)
// threads: true when the slot is meant to be written and read on one thread (a scope), so another thread counts
inline void Read(Slot s, int view, int64_t pass, bool threads = true) {
  if (!On()) return;
  SlotState& st = g_slots[s][Index(view)];
  st.reads.fetch_add(1, std::memory_order_relaxed);
  const uint64_t last = st.last.load(std::memory_order_relaxed);
  if (last == ~uint64_t{0}) {
    st.missing.fetch_add(1, std::memory_order_relaxed);
  } else {
    if (pass >= 0 && ((last >> 32) & 0xFFFFFF) != (uint64_t(pass) & 0xFFFFFF))
      st.other_pass.fetch_add(1, std::memory_order_relaxed);
    if (threads && uint32_t(last) != ThreadTag()) st.other_thread.fetch_add(1, std::memory_order_relaxed);
  }
  Report();
}

// A guest word lent for the length of one call (gun_approach.cpp V2: the rate dvar's value, SP 0x82A0D788 /
// 0x82A0F348, cod3mp 0x82B9E8F8 / 0x82BA06F8): LendBegin before the write, LendEnd after the game's value is back.
// Any reader that can see guest words on another thread (the port's dvar pages and console on the UI thread, a dvar
// dump) calls ForeignRead with the word's address; a read of the lent word from another thread while the lend is on
// is counted (slot kGunApproachDvar's "another thread").
inline std::atomic<uint32_t> g_lent_address{0};
inline std::atomic<uint32_t> g_lent_thread{0};
inline void LendBegin(uint32_t address, int view) {
  if (!On()) return;
  g_lent_thread.store(ThreadTag(), std::memory_order_relaxed);
  g_lent_address.store(address, std::memory_order_release);
  Write(kGunApproachDvar, view, -1);
}
inline void LendEnd() {
  if (!On()) return;
  g_lent_address.store(0, std::memory_order_release);
}
inline void ForeignRead(uint32_t address) {
  if (!On() || !address || g_lent_address.load(std::memory_order_acquire) != address) return;
  SlotState& st = g_slots[kGunApproachDvar][0];
  st.reads.fetch_add(1, std::memory_order_relaxed);
  if (g_lent_thread.load(std::memory_order_relaxed) != ThreadTag())
    st.other_thread.fetch_add(1, std::memory_order_relaxed);
  Report();
}

}  // namespace cod3::slot_trace
