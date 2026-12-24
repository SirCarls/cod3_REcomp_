// waw - World at War: the game's own limit on particle effects starts switched off. [nglvk-oop] 2026-12-22
//
// r_effectLimit is there for the console's graphics chip. The game counts how many pixels the last picture's effects
// covered; from 3 million on it leaves out new particles, from 6 million on up to half of them (0x82406C70). It does so
// only while the last picture took longer than 1/59 of a second, so the same explosion has fewer particles at 30
// pictures a second than at 144.
//
// Only the value the setting starts with changes, where the game registers it. Its own code goes back to that value at
// every level's start (0x822C5E08), so nothing has to be set again later.

#include <cstdint>

#include <rex/cvar.h>
#include <rex/hook.h>

#include <xplat/setting_start_value.hpp>

#include "generated/default/waw_pch.h"

REXCVAR_DEFINE_BOOL(waw_effect_limit, false, "waw",
                    "The game's own limit on particle effects (its r_effectLimit): when smoke and fire cover much of "
                    "the screen below 59 frames a second, up to half of the new particles are left out, as on the "
                    "console. Off: always all of them. Split screen never has the limit. Needs a restart")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

namespace {

constexpr uint32_t kEffectLimitName = 0x820AACC8;  // "r_effectLimit"

}  // namespace

// Dvar_RegisterBool(name r3, start value r4, flags r5, description r6): the game registers a yes/no setting.
REX_EXTERN(__imp__sub_82276718);
REX_HOOK_RAW(sub_82276718) {
  const xplat::SettingStartValue effect_limit(kEffectLimitName, REXCVAR_GET(waw_effect_limit));
  ctx.r4.u64 = effect_limit.StartValue(ctx.r3.u32, ctx.r4.u64);
  __imp__sub_82276718(ctx, base);
}
