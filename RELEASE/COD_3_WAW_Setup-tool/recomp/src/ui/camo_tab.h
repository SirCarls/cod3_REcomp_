// cod3 - F2 > Game > Camos. The owner, 2026-11-22: "the camo settings/gloves changes should be on a per-player and
// per gun basis, account for mid-game switches. Can be within f2 within game and a sub-tab."
//
// The rows only write settings: the camos' (game/ngl_camo.cpp: cod3_camo, cod3_camo_choices, cod3_camo_strength,
// cod3_camo_crawl, cod3_camo_largest_side) and the gloves' (game/ngl_gloves.cpp: cod3_gloves_on, cod3_glove_choices).
// The native renderer takes a change at its next frame.
#pragma once

namespace cod3::ui::camo_tab {

// The sub-tab's rows (inside ImGui's BeginTabItem("Camos")). Returns true when a setting changed (to be saved).
bool Draw();

}  // namespace cod3::ui::camo_tab
