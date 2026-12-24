// cod3 - F2's "Hold or press" section (see f2_hold_or_press.h).

#include "ui/f2_hold_or_press.h"

#include <algorithm>
#include <cstdio>

#include <imgui.h>

#include "game/movement/sprint_choice.h"
#include "game/program.h"
#include "game/use_hold.h"
#include "ui/slider_box.h"
#include "ui/theme.h"

namespace cod3::ui {
namespace {

using movement::SprintChoice;
using use_hold::Device;

constexpr int kGameMs = 250;  // the game's own hold with every controller layout; stored as "the game's own"
constexpr int kMostMs = 1000;

void Help(const char* text) {
  ImGui::PushTextWrapPos(0.0f);
  ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
  ImGui::TextUnformatted(text);
  ImGui::PopStyleColor();
  ImGui::PopTextWrapPos();
  ImGui::Spacing();
}

// 0 to 1000 ms; at 0 it reads "Press".
bool Milliseconds(const char* label, int* ms) {
  const bool changed = SliderIntBox(label, ms, 0, kMostMs, *ms == 0 ? "Press" : "Hold %d ms");
  *ms = std::clamp(*ms, 0, kMostMs);
  return changed;
}

}  // namespace

std::span<const char* const> HoldOrPress::Settings() {
  static constexpr const char* kSettings[] = {
      "cod3_sprint_toggle", "cod3_use_hold_ms", use_hold::kKeyboardSettingName,
#if defined(COD3_MP)
      "cod3_sprint_toggle_p2", "cod3_sprint_toggle_p3", "cod3_sprint_toggle_p4",
      "cod3_use_hold_ms_p2", "cod3_use_hold_ms_p3", "cod3_use_hold_ms_p4",
#endif
  };
  return kSettings;
}

bool HoldOrPress::DrawSprint(int player) {
  static constexpr const char* kChoices[] = {"Player 1's", "Hold", "Tap or hold"};
  const int first = player == 0 ? SprintChoice::kHold : SprintChoice::kAsPlayer1;
  int choice = SprintChoice::OwnOf(player) - first;
  if (!ImGui::Combo("Sprint button", &choice, kChoices + (player == 0 ? 1 : 0), player == 0 ? 2 : 3)) return false;
  return SprintChoice::Pick(player, static_cast<SprintChoice::Own>(choice + first));
}

bool HoldOrPress::DrawUseOnController(int player) {
  const int own = use_hold::OwnSettingMs(player);
  const int games_own = player == 0 ? -1 : -2;
  auto store = [&](int ms) { return use_hold::PickMs(player, Device::kController, ms == kGameMs ? games_own : ms); };
  bool changed = false;
  if (player > 0) {
    static constexpr const char* kWhose[] = {"Player 1's", "Their own"};
    int whose = own == -1 ? 0 : 1;
    if (ImGui::Combo("Use on controller", &whose, kWhose, 2)) {
      const int now = use_hold::SettingMsFor(player, Device::kController);  // what they have now, to start from
      changed = whose == 0 ? use_hold::PickMs(player, Device::kController, -1) : store(now < 0 ? kGameMs : now);
    }
    if (whose == 0 || changed) return changed;
  }
  int ms = own < 0 ? kGameMs : own;
  return Milliseconds(player == 0 ? "Use on controller" : "##use", &ms) && store(ms);
}

bool HoldOrPress::DrawUseOnKeyboard() {
  const int now = use_hold::KeyboardSettingMs();
  int ms = now < 0 ? kGameMs : now;
  return Milliseconds("Use on keyboard", &ms) && use_hold::PickMs(0, Device::kKeyboard, ms == kGameMs ? -1 : ms);
}

bool HoldOrPress::DrawOtherPlayers() {
  if (!ImGui::TreeNode("Split screen: players 2 to 4")) return false;
  bool changed = false;
  for (int player = 1; player < SprintChoice::kPlayers; ++player) {
    ImGui::PushID(player);
    char title[16];
    std::snprintf(title, sizeof(title), "Player %d", player + 1);
    ImGui::SeparatorText(title);
    changed |= DrawSprint(player);
    changed |= DrawUseOnController(player);
    ImGui::PopID();
  }
  Help("Each player can also change their own from their own controller: Pause > OPTIONS > GAMEPLAY. The hints on "
       "each player's screen follow their own choice.");
  ImGui::TreePop();
  return changed;
}

bool HoldOrPress::Draw() {
  Section("Hold or press");
  bool changed = DrawSprint(0);
  Help("Hold: you sprint while the button is held. Tap or hold: a short tap also keeps you sprinting until you stop "
       "moving forward, aim, fire, crouch or tap again; holding still works.");
  changed |= DrawUseOnController(0);
  Help("How long the controller's Use button is held to pick up a weapon or ammo, man a gun or get into a vehicle. The "
       "same button reloads, so a shorter press reloads; as a press (0) it takes what is in reach and reloads only "
       "when nothing is. The game's own is 250 ms.");
  changed |= DrawUseOnKeyboard();
  Help("The same for the keyboard's Use key. It starts as a press, because reloading has a key of its own. The hints "
       "say \"Press\" or \"Press and hold\" to match. Planting a charge and the other timed holds in a level keep "
       "their own time.");
  if (kMultiplayer) changed |= DrawOtherPlayers();
  return changed;
}

}  // namespace cod3::ui
