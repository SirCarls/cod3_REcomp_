// The list of imported camos (or of imported arms, which are listed the same way), for the F2 menu: index.tsv in their
// folder, one a line, "id <tab> name". The setup tool writes it; the game only reads it.
#pragma once

#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "game/camo/camo_choices.h"

namespace cod3::camo {

struct IndexEntry {
  std::string id;           // also the file's name
  std::string name;         // what the menu shows
  std::string search_name;  // the name in lower case, for the menu's filter box
};

// The whole list as it stood when it was read. Reading again makes a new list and leaves this one as it is, so a
// menu can keep drawing from the one it holds; nothing is copied when the list is handed out.
using CamoList = std::shared_ptr<const std::vector<IndexEntry>>;

class CamoIndex {
 public:
  // `is_id` says which ids are well formed; lines with another are left out.
  explicit CamoIndex(GunChoices::IdRule is_id = CamoChoices::IsCamoId) : is_id_(is_id) {}

  // The list (never null), read from the folder the first time it is asked for.
  CamoList Entries(const std::filesystem::path& folder);
  // Reads the list again (after an import).
  void Reread(const std::filesystem::path& folder);

  // Limits a damaged or made-up index can't get past. The setup tool keeps to the same (docs/CONVERTERS.md).
  static constexpr size_t kMostEntries = 65536, kLongestLine = 512;

 private:
  std::vector<IndexEntry> ReadIndexFile(const std::filesystem::path& folder) const;
  static std::string LowerCase(const std::string& text);

  const GunChoices::IdRule is_id_;
  std::mutex guard_;
  CamoList entries_;   // null until the first read
};

}  // namespace cod3::camo
