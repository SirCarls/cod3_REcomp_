#include "ui/gun_choice_section.h"

#include <imgui.h>

#include <rex/cvar.h>

#include "game/camo/gun_choices.h"

namespace cod3::ui {

bool GunChoiceSection::Draw(int player, const std::vector<std::string>& guns) {
  ImGui::PushID(subject_.title);   // both sections have rows of the same names
  ImGui::SeparatorText(subject_.title);
  bool changed = DrawSwitch();
  const camo::CamoList list = subject_.list();
  DrawImportedLine(*list);
  if (!list->empty()) {
    changed |= DrawRow({"All guns", player, "*", false}, *list);
    if (guns.empty()) ImGui::TextDisabled("Each gun gets its own row here once you have held it.");
    for (const std::string& gun : guns) changed |= DrawRow({gun, player, gun, true}, *list);
  }
  ImGui::PopID();
  return changed;
}

bool GunChoiceSection::DrawSwitch() const {
  const std::string text = rex::cvar::GetFlagByName(subject_.switch_setting);
  bool on = text == "true" || text == "1";
  const bool changed = ImGui::Checkbox(subject_.switch_label, &on);
  if (changed) rex::cvar::SetFlagByName(subject_.switch_setting, on ? "true" : "false");
  ImGui::TextWrapped("%s", subject_.explanation);
  return changed;
}

void GunChoiceSection::DrawImportedLine(const Entries& entries) const {
  if (entries.empty()) ImGui::TextDisabled("%s", subject_.none_imported);
  else ImGui::Text("%zu %s", entries.size(), subject_.imported);
  ImGui::SameLine();
  if (ImGui::SmallButton("Look again")) subject_.look_again();
}

// A closed row shows its choice; opened, it is a list with a filter box on top (a pack can hold thousands of camos).
bool GunChoiceSection::DrawRow(const Row& row, const Entries& entries) {
  const std::string now = subject_.choice(row.player, row.gun);
  const std::string shown = ShownName(row, now, entries);
  if (!ImGui::BeginCombo(row.label.c_str(), shown.c_str(), ImGuiComboFlags_HeightLarge)) return false;
  ImGui::SetNextItemWidth(-1.0f);
  ImGui::InputTextWithHint("##filter", "Filter (part of a name)", filter_, sizeof filter_);
  const bool changed = DrawChoices(row, now, entries);
  ImGui::EndCombo();
  return changed;
}

bool GunChoiceSection::DrawChoices(const Row& row, const std::string& now, const Entries& entries) {
  bool changed = false;
  if (row.may_follow_all_guns) {
    changed |= DrawChoice(row, now, kFollowAllGuns, "");
    changed |= DrawChoice(row, now, subject_.nothing, camo::GunChoices::kNothing);
  } else {
    changed |= DrawChoice(row, now, subject_.nothing, "");
  }
  const std::string wanted = LowerCase(filter_);
  int shown = 0;
  for (const camo::IndexEntry& entry : entries) {
    if (entry.search_name.find(wanted) == std::string::npos) continue;
    if (++shown > kMostShown) {
      ImGui::TextDisabled("... more: type in the filter");
      break;
    }
    changed |= DrawChoice(row, now, entry.name.c_str(), entry.id);
  }
  return changed;
}

bool GunChoiceSection::DrawChoice(const Row& row, const std::string& now, const char* label,
                                  std::string_view id) const {
  ImGui::PushID(id.data(), id.data() + id.size());   // two entries may have the same name
  const bool picked = ImGui::Selectable(label, now == id);
  ImGui::PopID();
  if (picked) subject_.set_choice(row.player, row.gun, id);
  return picked;
}

std::string GunChoiceSection::ShownName(const Row& row, const std::string& id, const Entries& entries) const {
  if (id.empty()) return row.may_follow_all_guns ? kFollowAllGuns : subject_.nothing;
  if (id == camo::GunChoices::kNothing) return subject_.nothing;
  for (const camo::IndexEntry& entry : entries)
    if (entry.id == id) return entry.name;
  return id + " (not in the imported list)";
}

// ASCII letters only, the same rule the list's search names are made by.
std::string GunChoiceSection::LowerCase(std::string text) {
  for (char& letter : text)
    if (letter >= 'A' && letter <= 'Z') letter = char(letter - 'A' + 'a');
  return text;
}

}  // namespace cod3::ui
