// menukit - the generic "setting:" rows (menukit_settings.h). [acct2-bro] 2026-11-29
//
// Numbers are read and written here without the C library's locale (a decimal comma would change "0.72"), and the
// reader is a small one of its own for the part of TOML the settings and text files use, so menukit_data.cpp is
// left as it is.

#include "menukit/menukit_settings.h"

#include <algorithm>
#include <cmath>

namespace menukit {

bool SettingStore::Reset(std::string_view) { return false; }
int SettingStore::KeyboardPlayer() const { return 0; }

namespace {

void Problem(std::vector<std::string>* problems, std::string text) {
  for (const std::string& p : *problems)
    if (p == text) return;
  problems->push_back(std::move(text));
}

// --- reading -----------------------------------------------------------------------------------------------------

// One `key = value` of the file, with the table it is in.
struct Entry {
  std::string table;    // "setting" for [[setting]], "text" for [text], "" before any table
  int table_index = 0;  // which [[table]] of the file it is in (counted over every [[...]] header)
  int line = 0;
  std::string key;
  std::vector<std::string> items;  // one for a single value, each item of an array
  bool array = false;
};

class Scanner {
 public:
  Scanner(std::string_view text, std::string_view source, std::vector<std::string>* problems)
      : text_(text), source_(source), problems_(problems) {}

  std::vector<Entry> ReadAll() {
    std::vector<Entry> out;
    std::string table;
    int index = 0;
    while (SkipBlank(), pos_ < text_.size()) {
      if (Peek() == '[') {
        bool array = false;
        std::string name;
        if (ReadHeader(&name, &array)) {
          table = name;
          if (array) ++index;
        }
        continue;
      }
      Entry e;
      e.table = table;
      e.table_index = index;
      e.line = line_;
      if (!ReadKey(&e.key)) {
        Fail("expected a key, a [table] or a comment");
        continue;
      }
      SkipSpaces();
      if (Peek() != '=') {
        Fail("expected = after the key " + e.key);
        continue;
      }
      Next();
      SkipSpaces();
      if (ReadValue(&e) && EndOfLine()) out.push_back(std::move(e));
    }
    return out;
  }

 private:
  char Peek() const { return pos_ < text_.size() ? text_[pos_] : '\0'; }
  void Next() {
    if (Peek() == '\n') ++line_;
    ++pos_;
  }
  void SkipSpaces() {
    while (Peek() == ' ' || Peek() == '\t' || Peek() == '\r') Next();
  }
  void SkipComment() {
    if (Peek() == '#')
      while (pos_ < text_.size() && Peek() != '\n') Next();
  }
  void SkipBlank() {
    for (;;) {
      SkipSpaces();
      SkipComment();
      if (Peek() != '\n') return;
      Next();
    }
  }
  void Fail(const std::string& what) {
    Problem(problems_, std::string(source_) + ":" + std::to_string(line_) + ": " + what);
    while (pos_ < text_.size() && Peek() != '\n') Next();
  }
  bool EndOfLine() {
    SkipSpaces();
    SkipComment();
    if (pos_ >= text_.size() || Peek() == '\n') return true;
    Fail("unexpected text after the value");
    return false;
  }
  static bool KeyChar(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
  }
  bool ReadKey(std::string* key) {
    while (KeyChar(Peek())) {
      key->push_back(Peek());
      Next();
    }
    return !key->empty();
  }
  bool ReadHeader(std::string* name, bool* array) {
    Next();  // '['
    *array = Peek() == '[';
    if (*array) Next();
    SkipSpaces();
    while (KeyChar(Peek()) || Peek() == '.') {  // [menu.backdrop] too
      name->push_back(Peek());
      Next();
    }
    SkipSpaces();
    for (int i = 0; i < (*array ? 2 : 1); ++i) {
      if (name->empty() || Peek() != ']') {
        Fail("a [table] header that isn't one");
        return false;
      }
      Next();
    }
    return EndOfLine();
  }
  bool ReadString(std::string* out) {
    Next();  // '"'
    while (pos_ < text_.size() && Peek() != '"' && Peek() != '\n') {
      char c = Peek();
      if (c == '\\') {
        Next();
        const char e = Peek();
        if (e != 'n' && e != 't' && e != '"' && e != '\\') {
          Fail("an unknown escape in a string");
          return false;
        }
        c = e == 'n' ? '\n' : e == 't' ? '\t' : e;
      }
      out->push_back(c);
      Next();
    }
    if (Peek() != '"') {
      Fail("a string without its closing quote");
      return false;
    }
    Next();
    return true;
  }
  // A bare number or true / false, read as its text.
  bool ReadBare(std::string* out) {
    while (pos_ < text_.size()) {
      const char c = Peek();
      if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == ',' || c == ']' || c == '#') break;
      out->push_back(c);
      Next();
    }
    const bool word = *out == "true" || *out == "false";
    const bool number = !out->empty() && out->find_first_not_of("0123456789+-.eE_") == std::string::npos;
    if (word || number) return true;
    Fail("values are \"strings\", numbers, true / false or [arrays] of them");
    return false;
  }
  bool ReadItem(std::string* out) {
    if (Peek() == '"') return ReadString(out);
    if (Peek() == '[' || Peek() == '{') {
      Fail("arrays of arrays and inline tables aren't read here");
      return false;
    }
    return ReadBare(out);
  }
  bool ReadValue(Entry* e) {
    if (Peek() != '[') {
      e->items.emplace_back();
      return ReadItem(&e->items.back());
    }
    e->array = true;
    Next();  // '['
    for (;;) {
      SkipBlank();
      if (Peek() == ']') {
        Next();
        return true;
      }
      if (pos_ >= text_.size()) {
        Fail("an array without its closing ]");
        return false;
      }
      e->items.emplace_back();
      if (!ReadItem(&e->items.back())) return false;
      SkipBlank();
      if (Peek() == ',') {
        Next();
      } else if (Peek() != ']') {
        Fail("expected , or ] in an array");
        return false;
      }
    }
  }

  std::string_view text_, source_;
  std::vector<std::string>* problems_;
  size_t pos_ = 0;
  int line_ = 1;
};

// --- numbers, without the locale -----------------------------------------------------------------------------------

bool ReadNumber(std::string_view text, double* out) {
  size_t i = 0;
  while (i < text.size() && (text[i] == ' ' || text[i] == '\t')) ++i;
  bool negative = false;
  if (i < text.size() && (text[i] == '-' || text[i] == '+')) negative = text[i++] == '-';
  double value = 0.0;
  bool digits = false;
  for (; i < text.size() && ((text[i] >= '0' && text[i] <= '9') || text[i] == '_'); ++i) {
    if (text[i] == '_') continue;
    value = value * 10.0 + (text[i] - '0');
    digits = true;
  }
  if (i < text.size() && text[i] == '.') {
    double scale = 0.1;
    for (++i; i < text.size() && text[i] >= '0' && text[i] <= '9'; ++i, scale *= 0.1) {
      value += (text[i] - '0') * scale;
      digits = true;
    }
  }
  if (!digits) return false;
  if (i < text.size() && (text[i] == 'e' || text[i] == 'E')) {
    ++i;
    bool down = false;
    if (i < text.size() && (text[i] == '-' || text[i] == '+')) down = text[i++] == '-';
    int power = 0;
    bool any = false;
    for (; i < text.size() && text[i] >= '0' && text[i] <= '9' && power < 400; ++i) {
      power = power * 10 + (text[i] - '0');
      any = true;
    }
    if (!any) return false;
    value *= std::pow(10.0, down ? -power : power);
  }
  while (i < text.size() && (text[i] == ' ' || text[i] == '\t')) ++i;
  if (i != text.size() || !std::isfinite(value)) return false;
  *out = negative ? -value : value;
  return true;
}

// The decimals a step needs (0.5: 1, 0.05: 2, 10: 0), at most 6.
int DecimalsOf(double step) {
  int d = 0;
  double scaled = std::fabs(step);
  while (d < 6 && std::fabs(scaled - std::round(scaled)) > 1e-7 * std::max(1.0, scaled)) {
    scaled *= 10.0;
    ++d;
  }
  return d;
}

std::string WriteNumber(double value, int decimals) {
  double scale = 1.0;
  for (int i = 0; i < decimals; ++i) scale *= 10.0;
  const long long scaled = std::llround(std::fabs(value) * scale);
  const long long whole = scaled / static_cast<long long>(scale), part = scaled % static_cast<long long>(scale);
  std::string out = (value < 0.0 && scaled != 0) ? "-" : "";
  out += std::to_string(whole);
  if (decimals > 0) {
    std::string frac = std::to_string(part);
    out += "." + std::string(static_cast<size_t>(decimals) - std::min(frac.size(), size_t(decimals)), '0') + frac;
  }
  return out;
}

std::string Lower(std::string_view text) {
  std::string out(text);
  for (char& c : out)
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  return out;
}

bool IsOn(std::string_view text) {
  const std::string t = Lower(text);
  if (t == "true" || t == "on" || t == "yes") return true;
  double v = 0.0;
  return ReadNumber(t, &v) && v != 0.0;
}

// The store's own way of writing a switch: "1" / "0" when it holds a number, else "true" / "false".
std::string SwitchText(std::string_view now, bool on) {
  double v = 0.0;
  if (ReadNumber(now, &v)) return on ? "1" : "0";
  return on ? "true" : "false";
}

bool SameValue(std::string_view a, std::string_view b) {
  if (a == b) return true;
  double x = 0.0, y = 0.0;
  if (ReadNumber(a, &x) && ReadNumber(b, &y)) return std::fabs(x - y) <= 1e-9 * std::max(1.0, std::fabs(x));
  return Lower(a) == Lower(b);
}

// menukit's own words, for keys neither the adapter nor the text table knows.
struct Builtin {
  const char* key;
  const char* english;
};
constexpr Builtin kBuiltin[] = {
    {"MENUKIT_ON", "On"},
    {"MENUKIT_OFF", "Off"},
    {"MENUKIT_DEFAULT", "Default"},
    {"MENUKIT_AFTER_RESTART", "Takes effect after a restart."},
    {"MENUKIT_KEYBOARD_PLAYERS", "Set by the player with the keyboard and mouse."},
    {"MENUKIT_IN_F2", "Change it in F2."},
};

}  // namespace

// --- the files -----------------------------------------------------------------------------------------------------

bool ParseSettings(std::string_view text, std::string_view source, std::vector<Setting>* out,
                   std::vector<std::string>* problems) {
  const std::vector<Entry> entries = Scanner(text, source, problems).ReadAll();
  const std::string where(source);
  const size_t start = out->size();
  for (size_t i = 0; i < entries.size();) {
    if (entries[i].table != "setting") {
      ++i;
      continue;
    }
    const int index = entries[i].table_index, line = entries[i].line;
    Setting s;
    std::string kind, scope, applies;
    bool have_range = false;
    for (; i < entries.size() && entries[i].table == "setting" && entries[i].table_index == index; ++i) {
      const Entry& e = entries[i];
      const std::string one = e.items.empty() ? std::string() : e.items[0];
      if (e.key == "name") s.name = one;
      else if (e.key == "label") s.label_key = one;
      else if (e.key == "help") s.help_key = one;
      else if (e.key == "kind") kind = one;
      else if (e.key == "scope") scope = Lower(one);
      else if (e.key == "applies") applies = Lower(one);
      else if (e.key == "override") s.override_name = one;
      else if (e.key == "values") s.values = e.items;
      else if (e.key == "names") s.names = e.items;
      else if (e.key == "step") {
        if (!ReadNumber(one, &s.step))
          Problem(problems, where + ":" + std::to_string(e.line) + ": step isn't a number");
      } else if (e.key == "range") {
        have_range = e.items.size() == 2 && ReadNumber(e.items[0], &s.min) && ReadNumber(e.items[1], &s.max);
        if (!have_range) Problem(problems, where + ":" + std::to_string(e.line) + ": range is [\"min\", \"max\"]");
      }
    }
    const std::string at = where + ":" + std::to_string(line) + ": setting " + (s.name.empty() ? "?" : s.name);
    if (s.name.empty()) {
      Problem(problems, at + " has no name; left out");
      continue;
    }
    if (s.name.find(':') != std::string::npos) continue;  // another provider's row ("aim:crosshair"), noted there
    if (kind == "Check") s.kind = SettingKind::kCheck;
    else if (kind == "Choice") s.kind = SettingKind::kChoice;
    else if (kind == "SliderInt") s.kind = SettingKind::kSliderInt;
    else if (kind == "SliderDouble") s.kind = SettingKind::kSliderDouble;
    else if (kind == "TextRow") s.kind = SettingKind::kText;
    else {
      Problem(problems, at + ": kind \"" + kind + "\" isn't one menukit draws; left out");
      continue;
    }
    const bool slider = s.kind == SettingKind::kSliderInt || s.kind == SettingKind::kSliderDouble;
    if (slider && (!have_range || s.max <= s.min)) {
      Problem(problems, at + ": a slider needs range = [\"min\", \"max\"] with min < max; left out");
      continue;
    }
    if (s.kind == SettingKind::kChoice && s.values.empty()) {
      Problem(problems, at + ": a choice needs values = [ ... ]; left out");
      continue;
    }
    for (size_t k = s.names.size(); k < s.values.size(); ++k) s.names.push_back(s.values[k]);
    s.names.resize(s.values.size());
    // acct2-fh's words: "per player (the player with the keyboard and mouse ...)", "per player (_p2.._p4 ...)",
    // "whole screen (...)".
    if (scope.rfind("per player", 0) == 0)
      s.scope = scope.find("keyboard") != std::string::npos ? SettingScope::kKeyboardPlayer : SettingScope::kPerPlayer;
    s.after_restart = applies.find("restart") != std::string::npos;
    bool again = false;
    for (size_t k = start; k < out->size(); ++k) again |= (*out)[k].name == s.name;
    if (again) {
      Problem(problems, at + ": named twice; the first is kept");
      continue;
    }
    out->push_back(std::move(s));
  }
  return out->size() > start;
}

bool ParseText(std::string_view text, std::string_view source, TextTable* out, std::vector<std::string>* problems) {
  const size_t before = out->size();
  for (const Entry& e : Scanner(text, source, problems).ReadAll())
    if (e.table == "text" && !e.array && e.items.size() == 1) out->emplace_back(e.key, e.items[0]);
  return out->size() > before;
}

double StepOf(const Setting& s) {
  const bool whole = s.kind == SettingKind::kSliderInt;
  if (s.step > 0.0) return whole ? std::max(1.0, std::round(s.step)) : s.step;
  const double target = (s.max - s.min) / 100.0;
  if (!(target > 0.0)) return 1.0;
  const double power = std::pow(10.0, std::floor(std::log10(target)));
  double step = 10.0 * power;
  for (double m : {1.0, 2.0, 5.0}) {
    if (m * power >= target * (1.0 - 1e-9)) {
      step = m * power;
      break;
    }
  }
  return whole ? std::max(1.0, std::round(step)) : step;
}

// --- the rows ------------------------------------------------------------------------------------------------------

SettingRows::SettingRows(std::vector<Setting> settings, SettingStore& store, Adapter& adapter, TextTable english)
    : settings_(std::move(settings)), store_(&store), adapter_(&adapter), english_(std::move(english)) {
  std::stable_sort(english_.begin(), english_.end(),
                   [](const auto& a, const auto& b) { return a.first < b.first; });
}

const Setting* SettingRows::Find(std::string_view name) const {
  for (const Setting& s : settings_)
    if (s.name == name) return &s;
  return nullptr;
}

std::string SettingRows::Word(std::string_view key, std::string_view english) const {
  if (key.empty()) return std::string(english);
  std::string t = adapter_->Text(key);
  if (!t.empty() && t != key) return t;
  const auto it = std::lower_bound(english_.begin(), english_.end(), key,
                                   [](const auto& entry, std::string_view k) { return entry.first < k; });
  if (it != english_.end() && it->first == key) return it->second;
  for (const Builtin& b : kBuiltin)
    if (key == b.key) return b.english;
  return english.empty() ? std::string(key) : std::string(english);
}

std::string SettingRows::NameFor(const std::string& name, int player) const {
  if (player <= 0 || name.empty()) return name;
  const std::string own = name + "_p" + std::to_string(player + 1);
  std::string ignored;
  return store_->Get(own, &ignored) ? own : name;
}

bool SettingRows::Changeable(const Setting& s, const Context& context) const {
  return s.kind != SettingKind::kText &&
         (s.scope != SettingScope::kKeyboardPlayer || context.player == store_->KeyboardPlayer());
}

// The "use my own" switch of `s` for that player: false when the row has none (or the build hasn't).
bool SettingRows::OverrideOn(const Setting& s, int player, bool* on) const {
  std::string text;
  if (s.override_name.empty() ||
      !store_->Get(s.scope == SettingScope::kPerPlayer ? NameFor(s.override_name, player) : s.override_name, &text))
    return false;
  *on = IsOn(text);
  return true;
}

bool SettingRows::View(std::string_view name, const Context& context, RowView* out) const {
  const Setting* s = Find(name);
  if (!s) return false;
  const int player = s->scope == SettingScope::kPerPlayer ? context.player : 0;
  std::string text;
  if (!store_->Get(NameFor(s->name, player), &text)) return false;  // not in this build
  out->label = Word(s->label_key, s->name);
  out->note = Word(s->help_key, "");
  const bool changeable = Changeable(*s, context);
  out->locked = !changeable;
  if (s->kind == SettingKind::kText) out->note += (out->note.empty() ? "" : " ") + Word("MENUKIT_IN_F2");
  else if (!changeable) out->note += (out->note.empty() ? "" : " ") + Word("MENUKIT_KEYBOARD_PLAYERS");
  if (s->after_restart) out->note += (out->note.empty() ? "" : " ") + Word("MENUKIT_AFTER_RESTART");
  bool own = true;
  const bool has_override = OverrideOn(*s, player, &own);
  switch (s->kind) {
    case SettingKind::kCheck:
      out->kind = Kind::kChoice;
      out->value = IsOn(text) ? Word("MENUKIT_ON") : Word("MENUKIT_OFF");
      break;
    case SettingKind::kChoice: {
      out->kind = Kind::kChoice;
      out->value = text;
      for (size_t i = 0; i < s->values.size(); ++i)
        if (SameValue(s->values[i], text)) {
          out->value = Word(s->names[i]);
          break;
        }
      break;
    }
    case SettingKind::kSliderInt:
    case SettingKind::kSliderDouble: {
      out->kind = Kind::kSlider;
      double v = s->min;
      ReadNumber(text, &v);
      out->number.min = s->min;
      out->number.max = s->max;
      out->number.step = StepOf(*s);
      out->number_value = std::clamp(v, s->min, s->max);
      out->value = WriteNumber(v, s->kind == SettingKind::kSliderInt ? 0 : DecimalsOf(out->number.step));
      break;
    }
    case SettingKind::kText:
      out->kind = Kind::kChoice;
      out->value = text.size() > 24 ? text.substr(0, 23) + "~" : text;
      break;
  }
  if (has_override && !own) out->value = Word("MENUKIT_DEFAULT");
  return true;
}

bool SettingRows::SetValue(const Setting& s, int player, double value) {
  const double step = StepOf(s);
  double v = std::clamp(std::round(value / step) * step, s.min, s.max);
  if (s.kind == SettingKind::kSliderInt) v = std::round(v);
  const std::string name = NameFor(s.name, player);
  std::string now;
  double before = 0.0;
  if (store_->Get(name, &now) && ReadNumber(now, &before) && std::fabs(before - v) < step * 1e-6) return false;
  return store_->Set(name, WriteNumber(v, s.kind == SettingKind::kSliderInt ? 0 : DecimalsOf(step)));
}

bool SettingRows::Step(std::string_view name, const Context& context, int direction) {
  const Setting* s = Find(name);
  if (!s || !Changeable(*s, context) || direction == 0) return false;
  const int player = s->scope == SettingScope::kPerPlayer ? context.player : 0;
  const std::string own_name = s->scope == SettingScope::kPerPlayer ? NameFor(s->override_name, player)
                                                                    : s->override_name;
  bool own = true;
  const bool has_override = OverrideOn(*s, player, &own);
  std::string own_text;
  if (has_override) store_->Get(own_name, &own_text);
  if (has_override && !own)  // Default is the first step: right turns "use my own" on, at the value it holds
    return direction > 0 && store_->Set(own_name, SwitchText(own_text, true));
  const std::string key = NameFor(s->name, player);
  std::string text;
  if (!store_->Get(key, &text)) return false;
  switch (s->kind) {
    case SettingKind::kCheck: {
      const bool on = IsOn(text);
      if (has_override && direction < 0 && !on) return store_->Set(own_name, SwitchText(own_text, false));
      return store_->Set(key, SwitchText(text, !on));
    }
    case SettingKind::kChoice: {
      const int count = static_cast<int>(s->values.size());
      int at = -1;
      for (int i = 0; i < count; ++i)
        if (SameValue(s->values[size_t(i)], text)) at = i;
      if (has_override && direction < 0 && at <= 0) return store_->Set(own_name, SwitchText(own_text, false));
      const int next = at < 0 ? (direction > 0 ? 0 : count - 1) : (at + (direction > 0 ? 1 : -1) + count) % count;
      return next != at && store_->Set(key, s->values[size_t(next)]);
    }
    case SettingKind::kSliderInt:
    case SettingKind::kSliderDouble: {
      double v = s->min;
      ReadNumber(text, &v);
      if (SetValue(*s, player, v + (direction > 0 ? 1.0 : -1.0) * StepOf(*s))) return true;
      // At the bottom already: "use my own" off, back to the game's value.
      return has_override && direction < 0 && store_->Set(own_name, SwitchText(own_text, false));
    }
    case SettingKind::kText:
      return false;
  }
  return false;
}

bool SettingRows::SetNumber(std::string_view name, const Context& context, double value) {
  const Setting* s = Find(name);
  if (!s || !Changeable(*s, context) ||
      (s->kind != SettingKind::kSliderInt && s->kind != SettingKind::kSliderDouble))
    return false;
  const int player = s->scope == SettingScope::kPerPlayer ? context.player : 0;
  bool own = true;
  if (OverrideOn(*s, player, &own) && !own) {
    const std::string own_name = s->scope == SettingScope::kPerPlayer ? NameFor(s->override_name, player)
                                                                      : s->override_name;
    std::string own_text;
    store_->Get(own_name, &own_text);
    store_->Set(own_name, SwitchText(own_text, true));
    SetValue(*s, player, value);
    return true;
  }
  return SetValue(*s, player, value);
}

bool SettingRows::Reset(std::string_view name, const Context& context) {
  const Setting* s = Find(name);
  if (!s || !Changeable(*s, context)) return false;
  const int player = s->scope == SettingScope::kPerPlayer ? context.player : 0;
  bool own = true;
  bool changed = false;
  if (OverrideOn(*s, player, &own) && own) {
    const std::string own_name = s->scope == SettingScope::kPerPlayer ? NameFor(s->override_name, player)
                                                                      : s->override_name;
    std::string own_text;
    store_->Get(own_name, &own_text);
    changed = store_->Set(own_name, SwitchText(own_text, false));
  }
  return store_->Reset(NameFor(s->name, player)) || changed;
}

bool SettingRows::Holds(std::string_view when, const Context& context, bool* result) const {
  constexpr std::string_view kPrefix = "setting:";
  if (when.substr(0, kPrefix.size()) != kPrefix) return false;
  const std::string_view rest = when.substr(kPrefix.size());
  const size_t equals = rest.find('=');
  const std::string name(rest.substr(0, equals));
  const Setting* s = Find(name);
  const int player = s && s->scope == SettingScope::kPerPlayer ? context.player : 0;
  std::string text;
  if (!store_->Get(NameFor(name, player), &text)) {
    *result = false;  // a switch this build doesn't have: the rows under it stay hidden
    return true;
  }
  *result = equals == std::string_view::npos ? IsOn(text) : SameValue(text, rest.substr(equals + 1));
  return true;
}

}  // namespace menukit
