// What each player's guns wear (a camo), or what the player wears with each gun (a pair of arms). The choices live in
// one setting as text, so they are saved with the other settings and can be given on a command line:
//
//   p1 springfield=camo_0123456789ab; p1 *=camo_ba9876543210; p2:all=camo_0123456789ab
//
// "p" and the player (1 to 4), the gun as its own textures name it or * (or "all") for every gun, then the id of what
// was chosen, or "none" for a gun that keeps the game's own look whatever the choice for every gun is. What an id
// looks like is up to the kind of thing chosen.
#pragma once

#include <map>
#include <string>
#include <string_view>
#include <utility>

namespace cod3::camo {

class GunChoices {
 public:
  using IdRule = bool (*)(std::string_view id);

  static constexpr std::string_view kNothing = "none";   // chosen on purpose, where "" means that nothing was chosen

  // Reads the text; anything that is not a well-formed choice is skipped.
  GunChoices(std::string_view text, IdRule is_id);

  // What this player's gun wears: the gun's own choice, else the player's for every gun, else "" (also for "none").
  std::string IdFor(int player, std::string_view weapon) const;
  // The choice made for exactly this player and gun name ("*" for the every-gun row), "none" too, else "".
  std::string Exact(int player, std::string_view weapon) const;
  // Sets or (with an empty id) removes one choice. Returns false when the names are not well formed.
  bool Set(int player, std::string_view weapon, std::string_view id);
  // The text form, for the setting.
  std::string Text() const;
  bool empty() const { return choices_.empty(); }

  // Letters, digits, "_" and "*", at most 64.
  static bool IsWeaponName(std::string_view weapon);

  static constexpr int kMostPlayers = 4;

 private:
  void ReadOne(std::string_view choice);
  static std::string_view WithoutSpaces(std::string_view text);

  static constexpr size_t kMostChoices = 256;
  IdRule is_id_;
  std::map<std::pair<int, std::string>, std::string> choices_;  // (player, gun or "*") -> id
};

}  // namespace cod3::camo
