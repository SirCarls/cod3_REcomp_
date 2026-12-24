// cod3 - F2 > Game > Camos (what and why: camo_tab.h, game/ngl_camo.h, game/ngl_gloves.h).
//
// One player at a time (split-screen players 1-4 in multiplayer, player 1 in the campaign): the camos on the guns,
// then the first-person arms with their gloves, each for all guns and gun by gun (gun_choice_section.h), then what
// both have in common: how fast moving pictures move, how large pictures may be, and the memory they take.
//
// Nothing here touches the game: the rows only write settings, which are saved with F2's others, and the native
// renderer takes a change at its next frame.
//
// History: the tab came with the camo lane (2026-11-22, gloves 2026-11-23); rewritten as classes on 2026-12-22 with
// the camo converter (camos and gloves from any Call of Duty at full size, gloves gun by gun).

#include "ui/camo_tab.h"

#include <algorithm>
#include <cstdlib>
#include <string>
#include <vector>

#include <imgui.h>

#include <rex/cvar.h>

#include "game/ngl_camo.h"
#include "game/ngl_gloves.h"
#include "ui/gun_choice_section.h"

namespace cod3::ui::camo_tab {
namespace {

// One whole-number setting of the game, read and written by its name and kept within its range.
class NumberSetting {
 public:
  NumberSetting(const char* name, int when_unset, int lowest, int highest)
      : name_(name), when_unset_(when_unset), lowest_(lowest), highest_(highest) {}

  int Get() const {
    const std::string text = rex::cvar::GetFlagByName(name_);
    return std::clamp(text.empty() ? when_unset_ : std::atoi(text.c_str()), lowest_, highest_);
  }
  void Set(int value) const { rex::cvar::SetFlagByName(name_, std::to_string(std::clamp(value, lowest_, highest_))); }

  // A slider for it, in percent. True when it was moved.
  bool DrawPercentSlider(const char* label) const {
    int value = Get();
    const bool changed = ImGui::SliderInt(label, &value, lowest_, highest_, "%d%%");
    if (changed) Set(value);
    return changed;
  }

 private:
  const char* name_;
  int when_unset_, lowest_, highest_;
};

// The tab: what it remembers between frames (the player shown, each section's filter) and its rows.
class CamoTab {
 public:
  // Draws every row. True when a setting changed (to be saved).
  bool Draw();

 private:
  // A size the "Largest size" row offers (0: the picture's own full size).
  struct SizeChoice {
    int side;
    const char* label;
  };
  static constexpr SizeChoice kSizeChoices[] = {
      {0, "Full size (as imported)"}, {2048, "2048"}, {1024, "1024"}, {512, "512"}};

  static const GunChoiceSection::Subject kCamos, kArms;

  void DrawPlayerRow();
  bool DrawPictureRows();
  bool DrawSizeRow();
  void DrawMemoryLines() const;

  const NumberSetting strength_{"cod3_camo_strength", 100, 0, 100};
  const NumberSetting motion_speed_{"cod3_camo_crawl", 100, 0, 400};
  const NumberSetting largest_side_{"cod3_camo_largest_side", 0, 0, 8192};
  GunChoiceSection camos_{kCamos}, arms_{kArms};
  int player_ = 1;
};

const GunChoiceSection::Subject CamoTab::kCamos = {
    .title = "Camos on the guns",
    .switch_setting = "cod3_camo",
    .switch_label = "Camos on the guns",
    .explanation = "Camos from your own Call of Duty games and camo packs, on your first-person guns, with the native "
                   "renderer. Only you see them: nothing is sent to other players and the game itself is unchanged. A "
                   "change shows as soon as the camo is loaded, also in the middle of a match.",
    .imported = "camos imported.",
    .none_imported = "No camos imported yet: the setup tool imports them into data/cod3/camos.",
    .nothing = "None",
    .list = ngl_camo::List,
    .look_again = ngl_camo::Rescan,
    .choice = ngl_camo::Choice,
    .set_choice = ngl_camo::SetChoice};

const GunChoiceSection::Subject CamoTab::kArms = {
    .title = "Arms and gloves",
    .switch_setting = "cod3_gloves_on",
    .switch_label = "Other arms and gloves",
    .explanation = "First-person arms with their gloves and sleeves from your own Call of Duty games, in place of the "
                   "game's own arms (native renderer). They move with the game's own animations. Only you see them.",
    .imported = "pairs of arms imported.",
    .none_imported = "No arms imported yet: the setup tool imports them into data/cod3/arms.",
    .nothing = "The game's own",
    .list = ngl_gloves::List,
    .look_again = ngl_gloves::Rescan,
    .choice = ngl_gloves::Choice,
    .set_choice = ngl_gloves::SetChoice};

bool CamoTab::Draw() {
  DrawPlayerRow();
  const std::vector<std::string> guns = ngl_camo::GunsSeen();
  bool changed = camos_.Draw(player_, guns);
  changed |= strength_.DrawPercentSlider("Camo strength");
  changed |= arms_.Draw(player_, guns);
  changed |= DrawPictureRows();
  return changed;
}

void CamoTab::DrawPlayerRow() {
#if defined(COD3_MP)
  ImGui::SliderInt("Player", &player_, 1, 4);
  ImGui::SameLine();
  ImGui::TextDisabled("(split screen: each player has their own)");
#else
  player_ = 1;
#endif
}

// Camos and gloves alike. Moving pictures (sliding ones and flip books) move by real time, the same at any frame rate;
// the first row scales it.
bool CamoTab::DrawPictureRows() {
  ImGui::SeparatorText("Pictures of both");
  bool changed = motion_speed_.DrawPercentSlider("Motion speed");
  changed |= DrawSizeRow();
  DrawMemoryLines();
  return changed;
}

// Pictures are used at their full size; a graphics card with little memory can cap them.
bool CamoTab::DrawSizeRow() {
  const int now = largest_side_.Get();
  std::string shown = std::to_string(now) + " pixels";
  for (const SizeChoice& choice : kSizeChoices)
    if (choice.side == now) shown = choice.label;
  bool changed = false;
  if (ImGui::BeginCombo("Largest size", shown.c_str())) {
    for (const SizeChoice& choice : kSizeChoices) {
      if (ImGui::Selectable(choice.label, choice.side == now)) {
        largest_side_.Set(choice.side);
        changed = true;
      }
    }
    ImGui::EndCombo();
  }
  ImGui::SameLine();
  ImGui::TextDisabled("(lower it if video memory is short)");
  return changed;
}

// What the loaded pictures cost now, and whether any file was refused.
void CamoTab::DrawMemoryLines() const {
  constexpr double kMegabyte = 1024.0 * 1024.0;
  const ngl_camo::Counts camos = ngl_camo::GetCounts();
  const ngl_gloves::Counts arms = ngl_gloves::GetCounts();
  ImGui::TextDisabled("In video memory now: %.0f MB for camos, %.0f MB for arms and gloves.%s",
                      double(camos.loaded_bytes) / kMegabyte, double(arms.loaded_bytes) / kMegabyte,
                      camos.waiting + arms.waiting ? " More are loading." : "");
  if (const uint32_t refused = camos.refused + arms.refused)
    ImGui::TextDisabled("%u files could not be used (the log says why). \"Look again\" tries them again.", refused);
}

}  // namespace

bool Draw() {
  static CamoTab tab;   // the menu's one Camos tab: its player and filter texts stay from frame to frame
  return tab.Draw();
}

}  // namespace cod3::ui::camo_tab
