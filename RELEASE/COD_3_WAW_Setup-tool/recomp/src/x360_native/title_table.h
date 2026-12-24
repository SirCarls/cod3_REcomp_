// Shared by every Xbox 360 title's port - [native-convert] 2026-12-15
// Per-game address tables for the shared native layer: one class, one table per program. A shared native file never
// holds a game's address; it asks the table by name, and a missing name is a COMPILE error (consteval lookup), so a
// title cannot ship with a shared file that silently has no address for it.
//
//   // recomp_waw/src/waw_title_table.cpp (one per program; addresses from that game's own decompile notes)
//   IW_TITLE_TABLE(waw, 0x82000000, 0x82A00000,
//       {"xapi.begin", 0x82xxxxxx}, {"xapi.end", 0x82xxxxxx}, {"DB_AllocXZoneMemory", 0x82xxxxxx});
//   // a shared file
//   uint32_t a = iw::x360::Title().at("DB_AllocXZoneMemory");   // run-time lookup, 0 = this game has none
//   constexpr uint32_t b = IW_TITLE_ADDR("xapi.begin");          // compile-time, must exist (only in the table's TU)
// Every address in a table carries its source in the table file's comment (decompile note path), per the project rule
// "say which source each finding came from". No address is guessed or carried over from another game.
#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace iw::x360 {

struct AddrEntry {
  std::string_view name;
  uint32_t addr;
};

class TitleTable {
 public:
  constexpr TitleTable(std::string_view title, uint32_t image_begin, uint32_t image_end, std::span<const AddrEntry> e)
      : title_(title), image_begin_(image_begin), image_end_(image_end), entries_(e) {}
  constexpr std::string_view title() const { return title_; }
  constexpr uint32_t image_begin() const { return image_begin_; }
  constexpr uint32_t image_end() const { return image_end_; }
  constexpr bool in_image(uint32_t a) const { return a >= image_begin_ && a < image_end_; }
  // 0 when this program has no such entry (a shared file then skips that feature and says so once in the log).
  constexpr uint32_t at(std::string_view name) const {
    for (const AddrEntry& e : entries_)
      if (e.name == name) return e.addr;
    return 0;
  }
  constexpr bool has(std::string_view name) const { return at(name) != 0; }
  // [begin, end) range named "<name>.begin" / "<name>.end".
  constexpr bool in_range(std::string_view begin_name, std::string_view end_name, uint32_t a) const {
    const uint32_t b = at(begin_name), e = at(end_name);
    return b != 0 && a >= b && a < e;
  }
  constexpr std::span<const AddrEntry> entries() const { return entries_; }

 private:
  std::string_view title_;
  uint32_t image_begin_, image_end_;
  std::span<const AddrEntry> entries_;
};

// Checked when the table is built: every address inside the image, no name twice, begin < end.
constexpr bool ValidTable(const TitleTable& t) {
  if (t.image_begin() >= t.image_end()) return false;
  const auto e = t.entries();
  for (size_t i = 0; i < e.size(); ++i) {
    if (!t.in_image(e[i].addr) && e[i].addr != t.image_end()) return false;
    for (size_t j = i + 1; j < e.size(); ++j)
      if (e[i].name == e[j].name) return false;
  }
  return true;
}
consteval uint32_t MustHave(const TitleTable& t, std::string_view name) {
  const uint32_t a = t.at(name);
  if (a == 0) throw "this title's table has no such address: add it to the title table with its source";
  return a;
}

// The one table of the program being built (defined by IW_TITLE_TABLE in that program's own source).
const TitleTable& Title();

}  // namespace iw::x360

#define IW_TITLE_TABLE(title, image_begin, image_end, ...)                                              \
  namespace iw::x360::tables {                                                                          \
  inline constexpr AddrEntry k_##title##_entries[] = {__VA_ARGS__};                                     \
  inline constexpr TitleTable k_##title{#title, image_begin, image_end, k_##title##_entries};           \
  static_assert(ValidTable(k_##title), #title ": address outside the image, a repeated name, or an empty image"); \
  }                                                                                                     \
  const iw::x360::TitleTable& iw::x360::Title() { return iw::x360::tables::k_##title; }                 \
  namespace iw::x360::tables { inline constexpr const TitleTable& kThisTitle = k_##title; }
#define IW_TITLE_ADDR(name) (::iw::x360::MustHave(::iw::x360::tables::kThisTitle, name))
