// cod3mp: [rexglue-native thread2] 2026-12-01 UNTESTED Tests only: a local match created with the split-screen create
// page ends by the game's own time limit, the shortest the page offers, so a test run reaches the game's own match
// end and map rotation (cod3_test_match_timelimit; -1, off, by default).
//
// Why a switch: the gametype reads mp_timelimit into level + 0x114 once, at level start (0x821E46C8, called from
// 0x82218BE8), and again only through the import callback +0xD38 (0x822049A8 -> 0x82201998), which the engine calls
// only right after 0x823F4078 copies the session settings into the dvars (0x823ABB80, 0x823EAC90). So a console
// "mp_timelimit 1" in a running match does nothing (run r5rot2g). The time limit a local match plays is the session
// settings byte 0x82680CA8 + 0x5F, an index into the int table 0x82061910 (minutes; 0x823F4078:
// `lbz r9,95(r31)`, `rotlwi r10,r9,2`, table 0x82060000 + 6416, then Cvar_SetValue on "mp_timelimit" 0x820608FC).
//
// How, the game's own path, as a player would: CreateLocalSessionMenu (vtable 0x8207F85C; RTTI
// .?AVCreateLocalSessionMenu@@) is the split-screen create page. Its A, vfunc_36 0x823D14B0 (vtable + 0x90), copies
// the page's combos into the settings block 0x82680CA8: the mode combo (page + 0xB8) to + 0x59, the map combo
// (+ 0xBC) to + 0x58, the TIME LIMIT combo (page + 0xC0) to + 0x5F, (+ 0xC4) to + 0x60, (+ 0xCC) to + 0x5D, each
// combo's u16 index at + 0x18 (generated cod3mp_recomp.11.cpp: `lwz r11,192(r30)`, `lhz r11,24(r11)`,
// `stb r11,95(r31)`); then 0x823FB048(1, 1) and the session map start 0x823FD4F8(5) -> 0x823FD238, which calls
// 0x823F4078(1) (mp_timelimit := table[+0x5F]) BEFORE it queues "spmap <map>" (Cbuf_AddText): the level that then
// starts reads the short limit. The page's constructor (0x823CC3F8) fills the time-limit combo with the table's
// first 5 entries (0x82061910 up to 0x82061924, shown with "%i"); its refresh (0x823CC200) shows the block's
// + 0x5F. With this switch set, the hook writes the combo's index just before the
// page's own A reads it, as cod3_test_syslink_mode does for the LAN create page's mode combo (test_syslink_mp.cpp).
// The block keeps the index, so the after-match rotation (OverlayMenu vfunc_23 0x823B2D20 -> 0x823FD4F8 ->
// 0x823FD238 -> 0x823F4078) plays the next map with the same limit.
//
// The table's values are read from the player's own game at run time (logged), never written here. The combo's
// label is not redrawn (the value the page's A reads is what counts); the setting is for the whole session (one
// time limit for every split-screen player: a per-player value makes no sense here).
//
// The switch also logs each copy into the dvars (0x823F4078): the block's index and the minutes it means.

#include <cstdint>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>

#include "game/guest.h"

REXCVAR_DEFINE_INT32(cod3_test_match_timelimit, -1, "cod3",
                     "Tests only: a split-screen match created on the local create page uses this entry of the "
                     "page's time limit list (0 is the shortest); -1: off")
    .range(-1, 4)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REX_EXTERN(__imp__CreateLocalSessionMenu__vfunc_36);  // 0x823D14B0: the split-screen create page's A
REX_EXTERN(__imp__sub_823F4078);                      // the session settings into the dvars (r3: 1 = 0x82680CA8)

namespace {

namespace g = cod3::guest;

constexpr uint32_t kCreateLocalVtable = 0x8207F85C;  // CreateLocalSessionMenu
constexpr uint32_t kCreateLocalA = 0x823D14B0;       // its vtable + 0x90
constexpr uint32_t kVtableA = 0x90;
constexpr uint32_t kTimeLimitCombo = 0xC0;           // page + 0xC0: the time limit combo
constexpr uint32_t kComboIndex = 0x18;               // combo + 0x18: its u16 index
constexpr int32_t kTimeLimitChoices = 5;             // the constructor's 5 entries (0x823CC3F8)
constexpr uint32_t kSettingsLocal = 0x82680CA8;      // the session settings block 0x823F4078(1) copies
constexpr uint32_t kSettingsOther = 0x82680D58;      // the block 0x823F4078(0) copies
constexpr uint32_t kSettingsTimeLimit = 0x5F;        // block + 0x5F: the time limit index
constexpr uint32_t kTimeLimitMinutes = 0x82061910;   // int table: minutes by index (0x823F4078)

bool Valid(uint32_t p) { return p >= 0x10000 && (p & 3) == 0; }

}  // namespace

REX_HOOK_RAW(CreateLocalSessionMenu__vfunc_36) {
  const int32_t want = REXCVAR_GET(cod3_test_match_timelimit);
  const uint32_t page = ctx.r3.u32;
  if (want >= 0 && want < kTimeLimitChoices) {
    const uint32_t vtable = Valid(page) ? g::ReadU32(base, page) : 0;
    const uint32_t combo = Valid(page) ? g::ReadU32(base, page + kTimeLimitCombo) : 0;
    if (vtable != kCreateLocalVtable || !Valid(vtable) || g::ReadU32(base, vtable + kVtableA) != kCreateLocalA ||
        !Valid(combo)) {
      REXLOG_WARN("cod3mp: test match time limit: the create page {:08X} (vtable {:08X}) has no time limit list: "
                  "left as it is", page, vtable);
    } else {
      const uint16_t was = g::ReadU16(base, combo + kComboIndex);
      g::WriteU16(base, combo + kComboIndex, static_cast<uint16_t>(want));
      REXLOG_INFO("cod3mp: test match time limit: create page {:08X}: time limit list {} -> {} ({} minutes), before "
                  "the page's own A copies it", page, was, want,
                  g::ReadS32(base, kTimeLimitMinutes + 4 * static_cast<uint32_t>(want)));
    }
  }
  __imp__CreateLocalSessionMenu__vfunc_36(ctx, base);
}

REX_HOOK_RAW(sub_823F4078) {
  const bool log = REXCVAR_GET(cod3_test_match_timelimit) >= 0;
  const uint32_t block = (ctx.r3.u32 & 0xFF) != 0 ? kSettingsLocal : kSettingsOther;
  const uint32_t caller = static_cast<uint32_t>(ctx.lr);
  __imp__sub_823F4078(ctx, base);
  if (!log) return;
  const uint8_t index = g::ReadU8(base, block + kSettingsTimeLimit);
  REXLOG_INFO("cod3mp: test match time limit: session settings {:08X} into the dvars (from {:08X}): time limit "
              "index {} = mp_timelimit {}", block, caller, index,
              g::ReadS32(base, kTimeLimitMinutes + 4 * static_cast<uint32_t>(index)));
}
