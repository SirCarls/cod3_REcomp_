// A section of F2 > Game > Camos in which a player chooses something from an imported list, for all guns at once or
// gun by gun. The tab has two of them that work alike: the camos on the guns (game/ngl_camo.h) and the first-person
// arms with their gloves (game/ngl_gloves.h).
//
// It only writes settings, which are saved with F2's others; the native renderer takes a change at its next frame.
#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "game/camo/camo_index.h"

namespace cod3::ui {

class GunChoiceSection {
 public:
  // What is chosen in this section: the words for it, and where its list and its choices are.
  struct Subject {
    const char* title;
    const char* switch_setting;   // the setting that switches all of it on or off
    const char* switch_label;
    const char* explanation;
    const char* imported;         // said after the count, such as "camos imported."
    const char* none_imported;    // said when the list is empty
    const char* nothing;          // the choice of nothing at all, such as "None"
    camo::CamoList (*list)();
    void (*look_again)();
    std::string (*choice)(int player, std::string_view gun);   // gun "*": all guns; "": nothing was chosen
    void (*set_choice)(int player, std::string_view gun, std::string_view id);
  };

  explicit GunChoiceSection(const Subject& subject) : subject_(subject) {}

  // The switch, what was imported, and this player's choices: one for all guns and one for each of `guns`. True when a
  // setting changed.
  bool Draw(int player, const std::vector<std::string>& guns);

 private:
  using Entries = std::vector<camo::IndexEntry>;

  // Which choice a row changes, and what it offers beside the imported list.
  struct Row {
    std::string label;
    int player;
    std::string gun;
    bool may_follow_all_guns;   // a gun's own row: "Same as all guns" is one more choice
  };

  bool DrawSwitch() const;
  void DrawImportedLine(const Entries& entries) const;
  bool DrawRow(const Row& row, const Entries& entries);
  bool DrawChoices(const Row& row, const std::string& now, const Entries& entries);
  bool DrawChoice(const Row& row, const std::string& now, const char* label, std::string_view id) const;
  std::string ShownName(const Row& row, const std::string& id, const Entries& entries) const;
  static std::string LowerCase(std::string text);

  static constexpr const char* kFollowAllGuns = "Same as all guns";
  static constexpr int kMostShown = 400;   // an open list draws this many entries; the filter narrows the rest

  const Subject subject_;
  char filter_[64] = "";
};

}  // namespace cod3::ui
