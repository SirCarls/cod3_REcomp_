// f2 - which player each controller plays as (the SDK's input_player_order, patch 0071): reading, changing and
// writing the setting. [acct2-main] 2026-11-28
//
// Call of Duty 3's CONTROLS > Controller > Controllers (ui/hud_overlay.cpp DrawControllerOrder) and the ports' copy
// (f2_common.cpp DrawControllerOrderRows) had the same parser and swap written out twice; both use these now, and
// dev/agents/acct2-main/f2-controls-test.cpp checks them with the odd settings a hand-edited file can hold.
//
// The setting: one digit a controller, in the order the controllers connected, the first controller's player first
// ("2134": the first controller plays as player 2). Spaces and commas are skipped. "" (or "1234") is the connection
// order. A shorter text gives the rest the players not named yet, lowest first ("3" = 3124).
//
// Header only, no ImGui.
#pragma once

#include <string>
#include <string_view>

namespace f2::player_order {

inline constexpr int kPads = 4;

// `order[i]`: the player (0-3) of the i-th controller to connect. False (and the connection order in `order`) when
// the text isn't an order: a character other than 1-4, space or comma, a player named twice, or more than four.
inline bool Parse(std::string_view text, int (&order)[kPads]) {
  int parsed[kPads] = {0, 1, 2, 3};
  bool used[kPads] = {};
  int count = 0;
  for (const char c : text) {
    if (c == ' ' || c == ',') continue;
    if (c < '1' || c > '4' || count >= kPads || used[c - '1']) {
      for (int i = 0; i < kPads; ++i) order[i] = i;
      return false;
    }
    used[c - '1'] = true;
    parsed[count++] = c - '1';
  }
  for (int i = count; i < kPads; ++i) {
    int u = 0;
    while (used[u]) ++u;
    used[u] = true;
    parsed[i] = u;
  }
  for (int i = 0; i < kPads; ++i) order[i] = parsed[i];
  return true;
}

// Controller `pad` plays as `player` now; the controller that had `player` takes `pad`'s old one, so each player
// still has one controller. False when nothing changed (or out of range).
inline bool Give(int (&order)[kPads], int pad, int player) {
  if (pad < 0 || pad >= kPads || player < 0 || player >= kPads || order[pad] == player) return false;
  for (int j = 0; j < kPads; ++j)
    if (order[j] == player) order[j] = order[pad];
  order[pad] = player;
  return true;
}

// The setting's text for `order`: "" for the connection order.
inline std::string Text(const int (&order)[kPads]) {
  std::string text;
  for (int i = 0; i < kPads; ++i) text += static_cast<char>('1' + order[i]);
  return text == "1234" ? std::string() : text;
}

}  // namespace f2::player_order
