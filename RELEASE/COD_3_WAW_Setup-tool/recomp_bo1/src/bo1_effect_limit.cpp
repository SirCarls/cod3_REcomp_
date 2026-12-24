// bo1 - Black Ops: the game's own limit on particle effects starts switched off. [nglvk-oop] 2026-12-22
//
// r_effectLimit is there for the console's graphics chip. The game counts how many pixels the effects of an earlier
// picture covered (0x82593498). When that is a lot, it leaves out up to half of the new particles, a share that it
// follows smoothly from picture to picture (0x8222E020). It does so only below 59 pictures a second, so the same
// smoke, fire and blood would be thinner at 30 pictures a second than at 144.
//
// Only the value the setting starts with changes, where the game registers it. The root cause and its evidence:
// dev/agents/nglvk-oop/BO1-EFFECT-LIMIT.md.

#include <cstdint>

#include <rex/cvar.h>
#include <rex/hook.h>

#include <xplat/setting_start_value.hpp>

#include "generated/default/bo1_pch.h"

REXCVAR_DEFINE_BOOL(bo1_effect_limit, false, "bo1",
                    "The game's own limit on particle effects (its r_effectLimit): when smoke and fire cover much of "
                    "the screen below 59 frames a second, up to half of the new particles are left out, as on the "
                    "console. Off: always all of them. Needs a restart")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

namespace {

constexpr uint32_t kEffectLimitName = 0x820D8CDC;  // "r_effectLimit"

}  // namespace

// Dvar_RegisterBool(name r3, start value r4, flags r5, description r6): the game registers a yes/no setting.
REX_EXTERN(__imp__sub_82394E50);
REX_HOOK_RAW(sub_82394E50) {
  const xplat::SettingStartValue effect_limit(kEffectLimitName, REXCVAR_GET(bo1_effect_limit));
  ctx.r4.u64 = effect_limit.StartValue(ctx.r3.u32, ctx.r4.u64);
  __imp__sub_82394E50(ctx, base);
}
