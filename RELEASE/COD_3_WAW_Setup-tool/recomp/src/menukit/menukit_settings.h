// menukit - the generic "setting:" rows, for every port. [acct2-bro] 2026-11-29
//
// acct2-fh's in-game Options for each game (menus/<game>/pause_options.toml with rows "setting:<name>", beside it
// settings.toml, and the shared words in text_en.toml) need no code per row: each [[setting]] of settings.toml says
// what its row is (label and help text keys, kind, range or values and names, a "use my own" switch, its split-screen
// scope), and the port's SettingStore says what the setting holds now, through the calls the game's F2 rows already
// make (rex::cvar in the ReXGlue ports, Big Red One's settings store, Finest Hour's fh_setting_*). A setting the build
// doesn't have is a row the game doesn't have: View is false, so ParseMenu logs it once and leaves it out.
//
// Split screen (REQUIREMENTS 2): a whole-screen setting has one value; a per-player one is the player's own
// (`<name>_p2` .. `_p4` for players 2-4, player 1's own name until the game has those); the keyboard and mouse
// player's is shown to every player but only that player (SettingStore::KeyboardPlayer) changes it. Plain C++17, no
// game, SDK or platform include, like the rest of menukit.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "menukit/menukit.h"

namespace menukit {

enum class SettingKind : uint8_t {
  kCheck,         // on / off
  kChoice,        // one of `values`
  kSliderInt,     // a whole number in [min, max]
  kSliderDouble,  // a number in [min, max]
  kText,          // text typed in F2 (a name, key bindings): shown, changed in F2 until menukit has text entry
};

enum class SettingScope : uint8_t { kWholeScreen, kPerPlayer, kKeyboardPlayer };

struct Setting {
  std::string name;  // the store's name: "waw_fov", "display.fov"
  std::string label_key, help_key;
  SettingKind kind = SettingKind::kCheck;
  SettingScope scope = SettingScope::kWholeScreen;
  double min = 0.0, max = 1.0;
  double step = 0.0;                        // sliders; 0: a round step near a hundredth of the range (StepOf)
  std::vector<std::string> values, names;   // choices: the store's text for each, and its words (keys or English)
  std::string override_name;                // a "use my own" switch merged into the row: off shows Default
  bool after_restart = false;               // applies = "after a restart"
};

// Key -> English, e.g. text_en.toml's [text] table: the words for keys the adapter's own text doesn't know.
using TextTable = std::vector<std::pair<std::string, std::string>>;

// Reads settings.toml: every [[setting]] table (string keys, ["string", ...] arrays; bare numbers and true / false
// are read as their text; other tables are skipped). A table without a name or with an unknown kind is a problem
// and left out; one named "provider:name" is another provider's row, described there, and is skipped; a syntax
// error is a problem with its line, and the line is skipped. False when no setting is left.
bool ParseSettings(std::string_view text, std::string_view source, std::vector<Setting>* out,
                   std::vector<std::string>* problems);

// Reads the [text] table of text_en.toml (KEY = "words") into `out`, after what it holds.
bool ParseText(std::string_view text, std::string_view source, TextTable* out, std::vector<std::string>* problems);

// The step a slider row moves by: `s.step` when set, else the smallest of 1, 2 or 5 times a power of ten that is at
// least a hundredth of the range (whole numbers for kSliderInt).
double StepOf(const Setting& s);

// What a port gives for its settings: text in and out, as its F2 rows and its settings file hold them.
class SettingStore {
 public:
  virtual ~SettingStore() = default;
  // false when this build has no setting of that name.
  virtual bool Get(std::string_view name, std::string* value) const = 0;
  virtual bool Set(std::string_view name, std::string_view value) = 0;
  // Back to the setting's default; false when the store can't.
  virtual bool Reset(std::string_view name);
  // The local player (0-3) with the keyboard and mouse now.
  virtual int KeyboardPlayer() const;
};

// The "setting:" provider. The adapter that owns it passes itself (for its words) and its store.
class SettingRows final : public RowProvider {
 public:
  SettingRows(std::vector<Setting> settings, SettingStore& store, Adapter& adapter, TextTable english = {});

  std::string_view Prefix() const override { return "setting"; }
  bool View(std::string_view name, const Context& context, RowView* out) const override;
  bool Step(std::string_view name, const Context& context, int direction) override;
  bool SetNumber(std::string_view name, const Context& context, double value) override;
  bool Reset(std::string_view name, const Context& context) override;

  // A row's `when` that names a setting, for the adapter's Condition: "setting:<name>" holds while that switch is
  // on, "setting:<name>=<value>" while it holds that text, both as the menu's player sees it. False when `when`
  // isn't one of these (the adapter decides then).
  bool Holds(std::string_view when, const Context& context, bool* result) const;

  const Setting* Find(std::string_view name) const;
  const std::vector<Setting>& settings() const { return settings_; }

 private:
  std::string NameFor(const std::string& name, int player) const;
  bool Changeable(const Setting& s, const Context& context) const;
  bool OverrideOn(const Setting& s, int player, bool* on) const;
  std::string Word(std::string_view key, std::string_view english = {}) const;
  bool SetValue(const Setting& s, int player, double value);

  std::vector<Setting> settings_;
  SettingStore* store_;
  Adapter* adapter_;
  TextTable english_;
};

}  // namespace menukit
