// f2 - the F2 window's own colors, for every game's window (Call of Duty 3's ui/theme.cpp and the shared
// f2/f2_theme.cpp both use this). [menus-native] 2026-12-07
//
// Owner 2026-12-07 22:04: "the F2 menu colors should be able to be changed. This goes for all games. Please make sure
// the default value is close to the game's main-menu color. Also make sure theres a reset button for the colors".
//
// One text setting per game (cod3_ui_colors, interface.colors, ...) holds four colors, "RRGGBB,RRGGBB,RRGGBB,RRGGBB":
// background, panels and buttons, highlight, text. An empty field is the theme's own color; an empty setting is the
// theme exactly as it is. Every other color of the window (hover, pressed, title bar, borders, dim text, table rows)
// follows from the four, the way the themes' own colors relate. "Reset colors" empties the setting.

#pragma once

#include <cstdio>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include <imgui.h>

namespace f2::custom_colors {

inline constexpr int kCount = 4;
inline constexpr const char* kLabels[kCount] = {"Background", "Panels and buttons", "Highlight", "Text"};
inline constexpr const char* kHelp =
    "The window's own colors. Each starts at the theme's; change any of them and the rest of the window follows. "
    "Reset colors puts back the theme's.";

struct Four {
  ImVec4 color[kCount];
  bool set[kCount] = {};
};

inline int HexDigit(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

inline bool ParseHex(std::string_view s, ImVec4* out) {
  if (!s.empty() && s.front() == '#') s.remove_prefix(1);
  if (s.size() != 6) return false;
  int v[6];
  for (int i = 0; i < 6; ++i)
    if ((v[i] = HexDigit(s[i])) < 0) return false;
  *out = ImVec4((v[0] * 16 + v[1]) / 255.0f, (v[2] * 16 + v[3]) / 255.0f, (v[4] * 16 + v[5]) / 255.0f, 1.0f);
  return true;
}

inline std::string Hex(const ImVec4& c) {
  auto byte = [](float f) { return int(f < 0 ? 0 : f > 1 ? 255 : f * 255.0f + 0.5f); };
  char text[8];
  std::snprintf(text, sizeof(text), "%02X%02X%02X", byte(c.x), byte(c.y), byte(c.z));
  return text;
}

// The setting's text; a field that isn't six hex digits counts as empty.
inline Four Parse(std::string_view text) {
  Four f;
  for (int i = 0; i < kCount; ++i) {
    const size_t comma = text.find(',');
    const std::string_view field = text.substr(0, comma);
    f.set[i] = ParseHex(field, &f.color[i]);
    if (comma == std::string_view::npos) break;
    text.remove_prefix(comma + 1);
  }
  return f;
}

inline std::string Join(const Four& f) {
  bool any = false;
  for (bool s : f.set) any |= s;
  if (!any) return std::string();
  std::string out;
  for (int i = 0; i < kCount; ++i) {
    if (i) out += ',';
    if (f.set[i]) out += Hex(f.color[i]);
  }
  return out;
}

// a toward b by t, keeping a's alpha.
inline ImVec4 Mix(const ImVec4& a, const ImVec4& b, float t) {
  return ImVec4(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w);
}
inline ImVec4 Alpha(const ImVec4& c, float a) { return ImVec4(c.x, c.y, c.z, a); }

// The four as the theme has them: its window, frame, accent and text.
template <class C>
void FillFromTheme(const C& theme, Four* f) {
  const ImVec4 base[kCount] = {theme.window, theme.frame, theme.accent, theme.text};
  for (int i = 0; i < kCount; ++i)
    if (!f->set[i]) f->color[i] = Alpha(base[i], 1.0f);
}

// The theme with the player's colors in it. `C` is Call of Duty 3's ui::Colors or f2::ThemeColors: the same fields;
// Call of Duty 3's also has a palette (accent, accent_text, muted) that follows.
// [menus-native] 2026-12-07 f2colors: true when the theme has a palette (CoD3's ui/theme.h), as a C++17 test.
template <class C, class = void>
struct HasPalette : std::false_type {};
template <class C>
struct HasPalette<C, std::void_t<decltype(std::declval<C&>().palette.muted)>> : std::true_type {};

template <class C>
C Derive(const C& theme, std::string_view setting) {
  Four f = Parse(setting);
  bool any = false;
  for (bool s : f.set) any |= s;
  if (!any) return theme;
  FillFromTheme(theme, &f);
  const ImVec4 bg = f.color[0], panel = f.color[1], hi = f.color[2], text = f.color[3];
  const ImVec4 black(0, 0, 0, 1);
  C c = theme;
  c.window = bg;
  c.popup = Alpha(Mix(bg, panel, 0.15f), theme.popup.w);
  c.frame = panel;
  c.frame_hover = Mix(panel, hi, 0.25f);
  c.frame_active = Mix(panel, hi, 0.45f);
  c.button = Mix(panel, bg, 0.2f);
  c.button_hover = Mix(panel, hi, 0.35f);
  c.button_active = Mix(panel, hi, 0.6f);
  c.title = Mix(bg, black, 0.25f);
  c.title_active = Mix(bg, panel, 0.6f);
  c.border = Alpha(hi, theme.border.w);
  c.text = text;
  c.text_dim = Mix(text, bg, 0.4f);
  c.accent = hi;
  c.accent_text = Mix(hi, text, 0.25f);
  c.row_alt = Alpha(text, theme.row_alt.w);
  if constexpr (HasPalette<C>::value) {  // C++17 (FH's fh_f2 is built as C++17)
    c.palette.accent = c.accent;
    c.palette.accent_text = c.accent_text;
    c.palette.muted = c.text_dim;
  }
  return c;
}

// The four color rows and "Reset colors", under the Theme row. Returns true and the new setting text in `*out` when
// the player changed a color or reset them; the caller saves it under its own setting name.
template <class C>
bool DrawRows(const C& theme, std::string_view setting, std::string* out) {
  Four f = Parse(setting);
  bool any = false;
  for (bool s : f.set) any |= s;
  FillFromTheme(theme, &f);
  bool changed = false;
  for (int i = 0; i < kCount; ++i) {
    float rgb[3] = {f.color[i].x, f.color[i].y, f.color[i].z};
    if (ImGui::ColorEdit3(kLabels[i], rgb, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoAlpha)) {
      f.color[i] = ImVec4(rgb[0], rgb[1], rgb[2], 1.0f);
      f.set[i] = true;
      changed = true;
    }
  }
  ImGui::BeginDisabled(!any);
  if (ImGui::Button("Reset colors")) {
    for (bool& s : f.set) s = false;
    changed = true;
  }
  ImGui::EndDisabled();
  if (changed) *out = Join(f);
  return changed;
}

}  // namespace f2::custom_colors
