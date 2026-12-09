// [menus-native] 2026-11-30 Big Red One's native in-game Options (bro_menus.h): Finest Hour's
// (fh/src/menus/fh_menus.cpp,
// [acct2-fh] 2026-11-29, itself Call of Duty 3's recomp/src/ui/menus/cod3_menukit.cpp) for Big Red One, on menukit,
// the core every port shares. Here: the adapter (its text, its rows' provider, its conditions), the menu files, the
// controller, keyboard and mouse, and opening and closing. bro_menus_draw.cpp draws.
//
// One provider, "setting": a row "setting:display.vsync" is that bro.toml setting, described by settings.toml (made by
// dev/agents/acct2-bro/menus/genmenus2.py from the F2 window's own rows, so the menus and F2 never disagree):
//   Check        ON / OFF
//   Choice       its values, shown by their names
//   SliderInt    a number in its range, stepped by 1 (by 5 when the range is 100 or more)
//   SliderDouble a number in its range, stepped by a twentieth of it (0.05 for a range up to 1)
//   TextRow      shown, locked: typed in F2, as menukit has no text box yet
// Each reads and changes the setting with the calls F2's rows make (f2::Get, rex::cvar::SetFlagByName, the default
// from rex::cvar::GetFlagInfo: bro_f2_store.cpp), so a change applies as it does from F2, and the page writes bro.toml
// when it closes. A row whose setting the build doesn't have is left out and logged (menukit's rule).

#include "menus/bro_menus.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <SDL3/SDL.h>
#include <imgui.h>
#include <rex/cvar.h>  // Big Red One's shim (src/f2/shim/rex/cvar.h), over bro_f2_store.cpp

#include "f2/f2_rows.h"
#include "bro_f2_store.h"
#include "menukit/menukit.h"
#include "menus/bro_menus_shown.h"

extern "C" {
// [menus-native] 2026-11-30 bro_ui_paused: the in-game screen manager's pause menu is up
#include "input/bro_menu_mouse.h"
}

namespace bro::menus {
namespace {

// The files as they were when the program was built (CMake writes bro_menus_data.inc from bro/menus/: kPauseOptions,
// kSettings, kText), for when the copies beside the program are missing or unreadable.
#include "bro_menus_data.inc"

// --- reading the files -------------------------------------------------------------------------------------------

std::string ReadBeside(const char* relative) {
  const char* base = SDL_GetBasePath();  // the program's folder, ending in a separator (SDL owns it)
  if (!base) return {};
  std::ifstream file(std::string(base) + relative, std::ios::binary);
  if (!file) return {};
  std::stringstream text;
  text << file.rdbuf();
  return text.str();
}

std::string Trim(std::string_view s) {
  size_t a = 0, z = s.size();
  while (a < z && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
  while (z > a && std::isspace(static_cast<unsigned char>(s[z - 1]))) --z;
  return std::string(s.substr(a, z - a));
}

std::vector<std::string> Lines(const std::string& text) {
  std::vector<std::string> lines;
  std::string line;
  std::istringstream in(text);
  while (std::getline(in, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    lines.push_back(line);
  }
  return lines;
}

// The strings of a value, one ("...") or a list (["...", "..."]), and the comment after it ("# %d%%"). False when a
// string isn't closed. The files are the menus' TOML, written by genmenus2.py: strings only.
bool Strings(std::string_view value, std::vector<std::string>* out, std::string* comment) {
  out->clear();
  bool quoted = false;
  std::string current;
  size_t i = 0;
  for (; i < value.size(); ++i) {
    const char ch = value[i];
    if (quoted) {
      if (ch == '\\' && i + 1 < value.size()) {
        const char next = value[++i];
        current += next == 'n' ? '\n' : next == 't' ? '\t' : next;
      } else if (ch == '"') {
        quoted = false;
        out->push_back(current);
        current.clear();
      } else {
        current += ch;
      }
    } else if (ch == '"') {
      quoted = true;
    } else if (ch == '#') {
      break;
    }
  }
  if (comment) *comment = i < value.size() ? Trim(value.substr(i + 1)) : std::string();
  return !quoted;
}

enum class SpecKind { kCheck, kChoice, kInt, kDouble, kText };

struct Spec {
  std::string name, label, help, format;
  SpecKind kind = SpecKind::kCheck;
  double min = 0.0, max = 1.0;
  std::vector<std::string> values, names;
};

std::vector<Spec> ReadSpecs(const std::string& text) {
  std::vector<Spec> specs;
  bool in_setting = false;
  for (const std::string& line : Lines(text)) {
    const std::string t = Trim(line);
    if (t.empty() || t[0] == '#') continue;
    if (t == "[[setting]]") {
      specs.emplace_back();
      in_setting = true;
      continue;
    }
    if (t[0] == '[') {
      in_setting = false;
      continue;
    }
    const size_t eq = t.find('=');
    if (!in_setting || eq == std::string::npos) continue;
    Spec& s = specs.back();
    const std::string key = Trim(std::string_view(t).substr(0, eq));
    std::vector<std::string> v;
    std::string comment;
    if (!Strings(std::string_view(t).substr(eq + 1), &v, &comment)) continue;
    if (key == "name" && v.size() == 1) s.name = v[0];
    else if (key == "label" && v.size() == 1) s.label = v[0];
    else if (key == "help" && v.size() == 1) s.help = v[0];
    else if (key == "values") s.values = v;
    else if (key == "names") s.names = v;
    else if (key == "range" && v.size() == 2) {
      s.min = std::strtod(v[0].c_str(), nullptr);
      s.max = std::strtod(v[1].c_str(), nullptr);
      s.format = comment;
    } else if (key == "kind" && v.size() == 1) {
      s.kind = v[0] == "Check"          ? SpecKind::kCheck
               : v[0] == "Choice"       ? SpecKind::kChoice
               : v[0] == "SliderInt"    ? SpecKind::kInt
               : v[0] == "SliderDouble" ? SpecKind::kDouble
                                        : SpecKind::kText;
    }
  }
  specs.erase(std::remove_if(specs.begin(), specs.end(), [](const Spec& s) { return s.name.empty(); }), specs.end());
  return specs;
}

std::unordered_map<std::string, std::string> ReadText(const std::string& text) {
  std::unordered_map<std::string, std::string> words;
  for (const std::string& line : Lines(text)) {
    const std::string t = Trim(line);
    const size_t eq = t.find('=');
    if (t.empty() || t[0] == '#' || t[0] == '[' || eq == std::string::npos) continue;
    std::vector<std::string> v;
    if (Strings(std::string_view(t).substr(eq + 1), &v, nullptr) && v.size() == 1)
      words[Trim(std::string_view(t).substr(0, eq))] = v[0];
  }
  return words;
}

struct Data {
  std::vector<Spec> specs;
  std::unordered_map<std::string, std::string> text;
  uint32_t backdrop = IM_COL32(59, 69, 39, 255);
  float dim = 0.72f;
};

Data& TheData() {
  static Data data;
  return data;
}

// Words the files don't have (the buttons line, the locked rows' note).
struct English {
  const char* key;
  const char* text;
};
constexpr English kEnglish[] = {
    {"OPT_MENU_TITLE", "Options"},
    {"OPT_TYPED_IN_F2", "Typed in the F2 window (F2): this needs a text box."},
    {"OPT_PROMPTS", "A / ENTER  CHANGE     X / DELETE  DEFAULT     LB RB / Q E  PAGE     B / ESC  BACK"},
    {"OPT_PROMPTS_ORIGINAL", "A  CHANGE    X  DEFAULT    LB RB  PAGE    B  BACK"},
};

// A text key's words: the menus' text file, else the English above, else the key's own words ("OPT_PAGE_AUDIO" ->
// "AUDIO"), as CoD3's adapter falls back.
std::string Words(const std::string& key) {
  const Data& d = TheData();
  const auto found = d.text.find(key);
  if (found != d.text.end()) return found->second;
  for (const English& e : kEnglish)
    if (key == e.key) return e.text;
  std::string words = key.rfind("OPT_", 0) == 0 ? key.substr(4) : key;
  if (words.size() > 5 && words.compare(words.size() - 5, 5, "_HELP") == 0) words.resize(words.size() - 5);
  const size_t page = words.rfind("PAGE_", 0) == 0 ? 5 : 0;  // "OPT_PAGE_AUDIO" -> "AUDIO"
  words = words.substr(page);
  std::replace(words.begin(), words.end(), '_', ' ');
  return words;
}

std::string Upper(std::string s) {
  for (char& ch : s) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
  return s;
}

uint32_t ColorOf(const std::string& hex, uint32_t fallback) {
  if (hex.size() != 7 || hex[0] != '#') return fallback;
  char* end = nullptr;
  const unsigned long v = std::strtoul(hex.c_str() + 1, &end, 16);
  if (!end || *end) return fallback;
  return IM_COL32((v >> 16) & 0xFF, (v >> 8) & 0xFF, v & 0xFF, 255);
}

// The menu file without its [menu.backdrop] table (menukit's reader doesn't take it), which is read here instead.
std::string WithoutBackdrop(const std::string& text, Data* d) {
  std::string kept;
  bool in_backdrop = false;
  for (const std::string& line : Lines(text)) {
    const std::string t = Trim(line);
    if (!t.empty() && t[0] == '[') in_backdrop = t == "[menu.backdrop]";
    if (!in_backdrop) {
      kept += line;
      kept += '\n';
      continue;
    }
    const size_t eq = t.find('=');
    if (eq == std::string::npos) continue;
    const std::string key = Trim(std::string_view(t).substr(0, eq));
    std::vector<std::string> v;
    if (key == "fallback" && Strings(std::string_view(t).substr(eq + 1), &v, nullptr) && v.size() == 1) {
      d->backdrop = ColorOf(v[0], d->backdrop);
    } else if (key == "dim") {
      const std::string number = Trim(std::string_view(t).substr(eq + 1, t.find('#', eq) - eq - 1));
      const double dim = std::strtod(number.c_str(), nullptr);
      if (dim >= 0.0 && dim <= 1.0) d->dim = static_cast<float>(dim);
    }
  }
  return kept;
}

// --- the rows ------------------------------------------------------------------------------------------------------

const Spec* FindSpec(std::string_view name) {
  for (const Spec& s : TheData().specs)
    if (s.name == name) return &s;
  return nullptr;
}

bool IsOn(const std::string& v) { return v == "true" || v == "1" || v == "on" || v == "yes"; }

int IndexOf(const Spec& s, const std::string& v) {
  for (size_t i = 0; i < s.values.size(); ++i)
    if (s.values[i] == v) return static_cast<int>(i);
  return -1;
}

double StepOf(const Spec& s) {
  const double range = s.max - s.min;
  if (s.kind == SpecKind::kInt) return range >= 100.0 ? 5.0 : 1.0;
  return range <= 1.0 ? 0.05 : range / 20.0;
}

// A number as the row shows it, from the F2 row's format ("%d%%", "%.2f"): built here, not passed to printf, so a
// menus file can't give a format that reads the wrong thing.
std::string NumberText(const Spec& s, double v) {
  const bool percent = s.format.find("%%") != std::string::npos;
  char text[48];
  if (s.kind == SpecKind::kInt) {
    std::snprintf(text, sizeof text, "%lld", static_cast<long long>(std::llround(v)));
  } else {
    int decimals = 2;
    const size_t dot = s.format.find("%.");
    const bool digit = dot != std::string::npos && dot + 2 < s.format.size() &&
                       std::isdigit(static_cast<unsigned char>(s.format[dot + 2]));
    if (digit) decimals = s.format[dot + 2] - '0';
    std::snprintf(text, sizeof text, "%.*f", decimals, v);
  }
  return std::string(text) + (percent ? "%" : "");
}

// The number written into bro.toml: whole for SliderInt, else up to 3 decimals without trailing zeros.
std::string Stored(const Spec& s, double v) {
  char text[48];
  if (s.kind == SpecKind::kInt) {
    std::snprintf(text, sizeof text, "%lld", static_cast<long long>(std::llround(v)));
    return text;
  }
  std::snprintf(text, sizeof text, "%.3f", v);
  std::string t = text;
  while (!t.empty() && t.back() == '0') t.pop_back();
  if (!t.empty() && t.back() == '.') t.pop_back();
  return t;
}

bool g_changed = false;  // something to write into bro.toml when the page closes

bool Set(const std::string& key, const std::string& value) {
  if (f2::Get(key.c_str()) == value) return false;
  if (!rex::cvar::SetFlagByName(key, value)) return false;
  g_changed = true;
  return true;
}

class SettingRows final : public menukit::RowProvider {
 public:
  std::string_view Prefix() const override { return "setting"; }

  bool View(std::string_view name, const menukit::Context&, menukit::RowView* out) const override {
    const Spec* s = FindSpec(name);
    const std::string key(name);
    if (!s || !f2::Has(key.c_str())) return false;
    out->label = Upper(Words(s->label));
    out->note = Words(s->help);
    out->locked = false;
    const std::string v = f2::Get(key.c_str());
    switch (s->kind) {
      case SpecKind::kCheck:
        out->kind = menukit::Kind::kChoice;
        out->value = IsOn(v) ? "ON" : "OFF";
        break;
      case SpecKind::kChoice: {
        out->kind = menukit::Kind::kChoice;
        const int i = IndexOf(*s, v);
        const bool named = i >= 0 && static_cast<size_t>(i) < s->names.size();
        out->value = Upper(named ? s->names[static_cast<size_t>(i)] : v.empty() ? std::string("DEFAULT") : v);
        break;
      }
      case SpecKind::kInt:
      case SpecKind::kDouble: {
        out->kind = menukit::Kind::kSlider;
        out->number.min = s->min;
        out->number.max = s->max;
        out->number.step = StepOf(*s);
        const double n = std::clamp(v.empty() ? s->min : std::strtod(v.c_str(), nullptr), s->min, s->max);
        out->number_value = n;
        out->value = NumberText(*s, n);
        break;
      }
      case SpecKind::kText:
        out->kind = menukit::Kind::kChoice;
        out->locked = true;
        out->value = v.empty() ? "DEFAULT" : Upper(v.size() > 16 ? v.substr(0, 14) + "..." : v);
        out->note = Words(s->help) + " " + Words("OPT_TYPED_IN_F2");
        break;
    }
    return true;
  }

  bool Step(std::string_view name, const menukit::Context&, int direction) override {
    const Spec* s = FindSpec(name);
    const std::string key(name);
    if (!s || !f2::Has(key.c_str()) || direction == 0) return false;
    const std::string v = f2::Get(key.c_str());
    switch (s->kind) {
      case SpecKind::kCheck:
        return Set(key, IsOn(v) ? "false" : "true");
      case SpecKind::kChoice: {
        const int n = static_cast<int>(s->values.size());
        if (n == 0) return false;
        int i = IndexOf(*s, v);
        if (i < 0) i = direction > 0 ? -1 : 0;
        return Set(key, s->values[static_cast<size_t>(((i + direction) % n + n) % n)]);
      }
      case SpecKind::kInt:
      case SpecKind::kDouble: {
        const double now = v.empty() ? s->min : std::strtod(v.c_str(), nullptr);
        return Set(key, Stored(*s, std::clamp(now + direction * StepOf(*s), s->min, s->max)));
      }
      case SpecKind::kText:
        return false;
    }
    return false;
  }

  bool SetNumber(std::string_view name, const menukit::Context&, double value) override {
    const Spec* s = FindSpec(name);
    const std::string key(name);
    if (!s || !f2::Has(key.c_str()) || (s->kind != SpecKind::kInt && s->kind != SpecKind::kDouble)) return false;
    const double step = StepOf(*s);
    const double snapped = s->min + std::round((value - s->min) / step) * step;  // on the slider's steps
    return Set(key, Stored(*s, std::clamp(snapped, s->min, s->max)));
  }

  bool Reset(std::string_view name, const menukit::Context&) override {
    const Spec* s = FindSpec(name);
    if (!s || s->kind == SpecKind::kText) return false;
    const rex::cvar::FlagInfo* info = rex::cvar::GetFlagInfo(name);
    return info && Set(std::string(name), info->default_value);
  }
};

// --- the adapter ---------------------------------------------------------------------------------------------------

class BroAdapter final : public menukit::Adapter {
 public:
  std::string_view Game() const override { return "bro"; }
  bool HasTag(std::string_view tag) const override { return tag == "bro" || tag == "sp"; }
  // Pages and titles in capitals, as Call of Duty 3's (and the game's own pause menu); help lines as written.
  std::string Text(std::string_view key) const override {
    const std::string k(key);
    const bool help = k.size() > 5 && k.compare(k.size() - 5, 5, "_HELP") == 0;
    return help ? Words(k) : Upper(Words(k));
  }
  menukit::RowProvider* Provider(std::string_view prefix) override {
    return prefix == rows_.Prefix() ? &rows_ : nullptr;
  }
  // `when`: the switch a row waits for (a Check setting), true when the build doesn't have it.
  bool Condition(std::string_view when, const menukit::Context&) const override {
    const std::string k(when);
    return !f2::Has(k.c_str()) || f2::GetBool(k.c_str());
  }
  // [menus-native] 2026-11-30 silent for now: the game's own menu sounds (its screens' vtable +0x10) are still to be
  // wired.
  void Play(menukit::Sound, const menukit::Context&) override {}

 private:
  SettingRows rows_;
};

BroAdapter& TheAdapter() {
  static BroAdapter adapter;
  return adapter;
}

const menukit::Context& Me() {
  static const menukit::Context context{};  // player 1: Big Red One is single player
  return context;
}

// The menu, read once (the first time the page opens): settings.toml and the text first (the menu's rows are checked
// against them), then pause_options.toml; each from beside the program when it reads well, else built in.
const menukit::Menu* TheMenu() {
  static bool read = false, usable = false;
  static menukit::Menu menu;
  if (read) return usable ? &menu : nullptr;
  read = true;
  Data& d = TheData();
  std::string specs = ReadBeside("menus/bro/settings.toml");
  d.specs = ReadSpecs(specs);
  const char* specs_from = "menus/bro/settings.toml";
  if (d.specs.empty()) {
    d.specs = ReadSpecs(kSettings);
    specs_from = "settings.toml (built in)";
  }
  std::string words = ReadBeside("menus/common/text_en.toml");
  d.text = ReadText(words);
  if (d.text.empty()) d.text = ReadText(kText);
  const auto parse = [&](const std::string& text, const char* source) {
    std::vector<std::string> problems;
    menu = menukit::Menu{};
    const bool ok = menukit::ParseMenu(WithoutBackdrop(text, &d), source, TheAdapter(), &menu, &problems);
    for (const std::string& p : problems) std::fprintf(stderr, "[menus] %s\n", p.c_str());
    return ok;
  };
  const char* source = "menus/bro/pause_options.toml";
  const std::string beside = ReadBeside(source);
  usable = !beside.empty() && parse(beside, source);
  if (!usable) {
    source = "pause_options.toml (built in)";
    usable = parse(kPauseOptions, source);
  }
  size_t rows = 0;
  for (const menukit::Page& page : menu.pages) rows += page.rows.size();
  std::fprintf(stderr, "[menus] Options from %s (rows from %s): %zu pages, %zu rows%s\n", source, specs_from,
               menu.pages.size(), rows, usable ? "" : " (nothing usable: the page doesn't open)");
  return usable ? &menu : nullptr;
}

menukit::Look ChosenLook() {
  const char* v = std::getenv("BRO_MENU_STYLE");
  return v && std::string(v) == "original" ? menukit::Look::kOriginal : menukit::Look::kModern;
}

// --- the page's state (game thread) ----------------------------------------------------------------------------------

constexpr int kInputs = 9;  // menukit::Input's kUp .. kDefault
constexpr int64_t kRepeatAfterNs = 400'000'000;
constexpr int64_t kRepeatEveryNs = 90'000'000;
constexpr int16_t kStickPush = 16000;  // a stick pushed this far counts as the d-pad

struct State {
  menukit::Navigator navigator;
  menukit::Look look = menukit::Look::kModern;
  std::vector<menukit::DrawItem> items;  // the last layout (the pointer's hit test)
  bool hold = false;     // closed: the game gets no input until every key and button is let go
  bool test = false;     // opened by the test script: stays up when the game isn't paused
  bool click = false;    // the left button went down this frame
  float last_x = -1.0f, last_y = -1.0f;
  bool was[kInputs] = {};
  int64_t since[kInputs] = {}, last[kInputs] = {};
  bool back_was = false;  // the controller's Back, for the opening tap
  bool take_over = false;  // [menus-native] 2026-11-30 the game's Pause > Options was chosen: open at the next frame
};

State& S() {
  static State state;
  return state;
}

int64_t NowNs() {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

bool Open(bool test) {
  State& s = S();
  if (s.navigator.IsOpen()) return true;
  const menukit::Menu* menu = TheMenu();
  if (!menu) return false;
  s.look = ChosenLook();
  s.navigator.Open(menu, s.look, TheAdapter(), Me());
  s.test = test;
  s.hold = false;
  g_changed = false;
  std::fprintf(stderr, "[menus] Options open (%s look)\n", s.look == menukit::Look::kModern ? "modern" : "original");
  return true;
}

void Press(menukit::Input input) {
  State& s = S();
  if (!s.navigator.IsOpen()) return;
  if (s.navigator.Press(input, TheAdapter(), Me()) == menukit::Outcome::kLeave) Close();
}

bool KeyInput(SDL_Keycode key, menukit::Input* in) {
  switch (key) {
    case SDLK_UP: *in = menukit::Input::kUp; return true;
    case SDLK_DOWN: *in = menukit::Input::kDown; return true;
    case SDLK_LEFT: *in = menukit::Input::kLeft; return true;
    case SDLK_RIGHT: *in = menukit::Input::kRight; return true;
    case SDLK_RETURN:
    case SDLK_KP_ENTER:
    case SDLK_SPACE: *in = menukit::Input::kAccept; return true;
    case SDLK_ESCAPE:
    case SDLK_BACKSPACE: *in = menukit::Input::kBack; return true;
    case SDLK_PAGEUP:
    case SDLK_Q: *in = menukit::Input::kPagePrev; return true;
    case SDLK_PAGEDOWN:
    case SDLK_E:
    case SDLK_TAB: *in = menukit::Input::kPageNext; return true;
    case SDLK_DELETE: *in = menukit::Input::kDefault; return true;
    default: return false;
  }
}

bool IsDirection(int input) { return input <= static_cast<int>(menukit::Input::kRight); }

SDL_Gamepad* ThePad() {
  static SDL_Gamepad* pad = nullptr;
  if (pad && SDL_GamepadConnected(pad)) return pad;
  pad = nullptr;
  int count = 0;
  SDL_JoystickID* ids = SDL_GetGamepads(&count);
  if (ids && count > 0) {
    pad = SDL_GetGamepadFromID(ids[0]);  // bro_pad.c's, when it has it open
    if (!pad) pad = SDL_OpenGamepad(ids[0]);
  }
  SDL_free(ids);
  return pad;
}

// The controller's inputs this frame, as menukit's: the d-pad or the left stick, A, B, the bumpers, X.
void PadInputs(SDL_Gamepad* pad, bool down[kInputs]) {
  for (int i = 0; i < kInputs; ++i) down[i] = false;
  if (!pad) return;
  const auto button = [pad](SDL_GamepadButton b) { return SDL_GetGamepadButton(pad, b); };
  const int16_t x = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX);
  const int16_t y = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY);
  down[static_cast<int>(menukit::Input::kUp)] = button(SDL_GAMEPAD_BUTTON_DPAD_UP) || y < -kStickPush;
  down[static_cast<int>(menukit::Input::kDown)] = button(SDL_GAMEPAD_BUTTON_DPAD_DOWN) || y > kStickPush;
  down[static_cast<int>(menukit::Input::kLeft)] = button(SDL_GAMEPAD_BUTTON_DPAD_LEFT) || x < -kStickPush;
  down[static_cast<int>(menukit::Input::kRight)] = button(SDL_GAMEPAD_BUTTON_DPAD_RIGHT) || x > kStickPush;
  down[static_cast<int>(menukit::Input::kAccept)] = button(SDL_GAMEPAD_BUTTON_SOUTH);
  down[static_cast<int>(menukit::Input::kBack)] = button(SDL_GAMEPAD_BUTTON_EAST);
  down[static_cast<int>(menukit::Input::kPagePrev)] = button(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER);
  down[static_cast<int>(menukit::Input::kPageNext)] = button(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);
  down[static_cast<int>(menukit::Input::kDefault)] = button(SDL_GAMEPAD_BUTTON_WEST);
}

bool AnythingDown() {
  int count = 0;
  const bool* keys = SDL_GetKeyboardState(&count);
  for (int i = 0; keys && i < count; ++i)
    if (keys[i]) return true;
  SDL_Gamepad* pad = ThePad();
  if (!pad) return false;
  bool down[kInputs];
  PadInputs(pad, down);
  for (bool d : down)
    if (d) return true;
  return SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_BACK) || SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_START);
}

// The pointer over the last layout: the row or page under it, and for a click which side (or where on a gauge).
void Pointer(float mx, float my, bool moved, bool click) {
  State& s = S();
  for (auto it = s.items.rbegin(); it != s.items.rend(); ++it) {
    const menukit::DrawItem& d = *it;
    if (d.index < 0 || mx < d.box.x0 || mx > d.box.x1 || my < d.box.y0 || my > d.box.y1) continue;
    if (d.what != menukit::What::kCategory && d.what != menukit::What::kLabel && d.what != menukit::What::kValue &&
        d.what != menukit::What::kGauge && d.what != menukit::What::kArrows)
      continue;
    if (moved) s.navigator.Hover(d.index, d.category, TheAdapter(), Me());
    if (click) {
      const float width = std::max(1.0f, d.box.x1 - d.box.x0);
      const float fraction = d.what == menukit::What::kGauge ? (mx - d.box.x0) / width : -1.0f;
      const int side = d.what == menukit::What::kLabel ? 0 : mx < (d.box.x0 + d.box.x1) * 0.5f ? -1 : 1;
      if (s.navigator.Click(d.index, d.category, side, fraction, TheAdapter(), Me()) == menukit::Outcome::kLeave)
        Close();
    }
    return;
  }
  if (moved) s.navigator.Hover(-1, false, TheAdapter(), Me());
}

}  // namespace

bool Up() { return S().navigator.IsOpen(); }

void Close() {
  State& s = S();
  if (!s.navigator.IsOpen()) return;
  s.navigator.Close();
  s.items.clear();
  s.hold = true;
  s.test = false;
  if (g_changed) {
    std::string error;
    if (!bro_f2::Save(&error)) std::fprintf(stderr, "[menus] the settings weren't saved: %s\n", error.c_str());
    g_changed = false;
  }
  std::fprintf(stderr, "[menus] Options closed\n");
}

void Events(const SDL_Event* events, int count, bool f2_open) {
  State& s = S();
  if (f2_open) {  // F2 has the keys: one window at a time
    Close();
    return;
  }
  for (int i = 0; i < count; ++i) {
    const SDL_Event& e = events[i];
    if (!s.navigator.IsOpen()) {
      if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && e.key.key == SDLK_O && !s.hold && bro_ui_paused())
        Open(false);
      continue;
    }
    menukit::Input in;
    if (e.type == SDL_EVENT_KEY_DOWN && KeyInput(e.key.key, &in)) {
      if (!e.key.repeat || IsDirection(static_cast<int>(in))) Press(in);  // the arrows repeat as SDL repeats them
    } else if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.button == SDL_BUTTON_LEFT) {
      s.click = true;
    } else if (e.type == SDL_EVENT_MOUSE_WHEEL && e.wheel.y != 0.0f) {
      Press(e.wheel.y > 0.0f ? menukit::Input::kUp : menukit::Input::kDown);
    }
  }
}

void Frame(const ImGuiIO& io, float pointer_x, float pointer_y, bool over) {
  State& s = S();
  SDL_Gamepad* pad = ThePad();
  bool down[kInputs];
  PadInputs(pad, down);
  const int64_t now = NowNs();
  if (s.take_over) {  // [menus-native] 2026-11-30 the game's Pause > Options item, a frame ago (recomp_manual.c)
    s.take_over = false;
    if (!s.navigator.IsOpen() && Open(false)) {
      for (int i = 0; i < kInputs; ++i) s.was[i] = down[i];  // the A that chose it doesn't press again
      s.back_was = true;
    }
  }
  if (!s.navigator.IsOpen()) {
    // Back on the controller (not with Start: Back + Start held is F2's), while the game is paused
    const bool back = pad && SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_BACK);
    const bool start = pad && SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_START);
    if (back && !s.back_was && !start && !s.hold && bro_ui_paused() && Open(false))
      for (int i = 0; i < kInputs; ++i) s.was[i] = down[i];  // what is already held doesn't press
    s.back_was = back;
    s.click = false;
    return;
  }
  s.back_was = true;  // let go of Back before it can open the page again
  if (!s.test && !bro_ui_paused()) {  // the game went on (a level's end): the page goes with its pause menu
    Close();
    return;
  }
  for (int i = 0; i < kInputs; ++i) {
    if (down[i] && !s.was[i]) {
      Press(static_cast<menukit::Input>(i));
      s.since[i] = s.last[i] = now;
    } else if (down[i] && IsDirection(i) && now - s.since[i] >= kRepeatAfterNs && now - s.last[i] >= kRepeatEveryNs) {
      Press(static_cast<menukit::Input>(i));
      s.last[i] = now;
    }
    s.was[i] = down[i];
    if (!s.navigator.IsOpen()) return;  // that press closed it
  }
  const Area f = AreaFor(io);
  if (over) {
    const float mx = f.MenuX(pointer_x), my = f.MenuY(pointer_y);
    const bool moved = mx != s.last_x || my != s.last_y;
    s.last_x = mx;
    s.last_y = my;
    Pointer(mx, my, moved, s.click);
    if (!s.navigator.IsOpen()) return;
  }
  s.click = false;
  s.items = menukit::LayOut(s.navigator, TheAdapter(), Me(), menukit::Box{});
  Shown shown;
  shown.look = s.look;
  shown.items = s.items;
  shown.prompts = Words(s.look == menukit::Look::kModern ? "OPT_PROMPTS" : "OPT_PROMPTS_ORIGINAL");
  shown.backdrop = TheData().backdrop;
  shown.dim = TheData().dim;
  Draw(io, shown);
}

bool TestStep(const std::string& words) {
  if (words == "options") return Open(true);
  if (words.rfind("options ", 0) != 0) return false;
  static const struct {
    const char* word;
    menukit::Input input;
  } kWords[] = {{"up", menukit::Input::kUp},         {"down", menukit::Input::kDown},
                {"left", menukit::Input::kLeft},     {"right", menukit::Input::kRight},
                {"accept", menukit::Input::kAccept}, {"back", menukit::Input::kBack},
                {"prev", menukit::Input::kPagePrev}, {"next", menukit::Input::kPageNext},
                {"default", menukit::Input::kDefault}};
  const std::string word = words.substr(8);
  for (const auto& w : kWords) {
    if (word == w.word) {
      if (!Up()) return false;
      Press(w.input);
      return true;
    }
  }
  return false;
}

}  // namespace bro::menus

// [menus-native] 2026-11-30 Pause > Options (recomp_manual.c). [waw-decomp/bro1] 2026-11-30: off by default (the
// game's own page, which has rows this page lacks: controller layout, subtitles, audio); BRO_NATIVE_OPTIONS=1 opens
// this page instead.
extern "C" int bro_menus_take_over_ready(void) {
  static const int on = [] {
    const char* v = std::getenv("BRO_NATIVE_OPTIONS");
    const bool off = !(v && v[0] == '1' && v[1] == '\0');
    std::fprintf(stderr, "[menus] Pause > Options: %s\n",
                 off ? "the game's own page (BRO_NATIVE_OPTIONS=1: this page)" : "this page (BRO_NATIVE_OPTIONS=1)");
    return off ? 0 : 1;
  }();
  if (!on || !bro_ui_paused()) return 0;
  const bro::menus::State& s = bro::menus::S();
  if (s.navigator.IsOpen() || s.hold) return 0;
  return bro::menus::TheMenu() ? 1 : 0;
}

extern "C" void bro_menus_take_over_options(void) {
  bro::menus::S().take_over = true;
  std::fprintf(stderr, "[menus] Pause > Options chosen: this page instead of the game's\n");
}

extern "C" int bro_menus_hold_input(void) {
  bro::menus::State& s = bro::menus::S();
  if (s.navigator.IsOpen()) return 1;
  if (s.hold && !bro::menus::AnythingDown()) s.hold = false;
  return s.hold ? 1 : 0;
}
