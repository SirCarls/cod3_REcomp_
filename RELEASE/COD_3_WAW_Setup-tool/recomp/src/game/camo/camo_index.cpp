#include "game/camo/camo_index.h"

#include <algorithm>
#include <fstream>

namespace cod3::camo {

CamoList CamoIndex::Entries(const std::filesystem::path& folder) {
  {
    std::lock_guard<std::mutex> lock(guard_);
    if (entries_) return entries_;
  }
  Reread(folder);
  std::lock_guard<std::mutex> lock(guard_);
  return entries_;
}

void CamoIndex::Reread(const std::filesystem::path& folder) {
  CamoList found = std::make_shared<const std::vector<IndexEntry>>(ReadIndexFile(folder));
  std::lock_guard<std::mutex> lock(guard_);
  entries_ = std::move(found);
}

// ASCII letters only: enough for a filter box, and the same on every system whatever its language.
std::string CamoIndex::LowerCase(const std::string& text) {
  std::string lower = text;
  for (char& c : lower)
    if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
  return lower;
}

// Lines that are not "an id <tab> a name" are left out, as are control characters in a name.
std::vector<IndexEntry> CamoIndex::ReadIndexFile(const std::filesystem::path& folder) const {
  std::vector<IndexEntry> found;
  std::ifstream file(folder / "index.tsv");
  std::string line;
  while (found.size() < kMostEntries && std::getline(file, line)) {
    if (line.empty() || line[0] == '#' || line.size() > kLongestLine) continue;
    const size_t tab = line.find('\t');
    if (tab == std::string::npos) continue;
    IndexEntry entry;
    entry.id = line.substr(0, tab);
    if (!is_id_(entry.id)) continue;
    const size_t next_tab = line.find('\t', tab + 1);
    entry.name = line.substr(tab + 1, next_tab == std::string::npos ? std::string::npos : next_tab - tab - 1);
    entry.name.erase(std::remove_if(entry.name.begin(), entry.name.end(),
                                    [](char c) { return static_cast<unsigned char>(c) < 32; }),
                     entry.name.end());
    if (entry.name.empty()) entry.name = entry.id;
    entry.search_name = LowerCase(entry.name);
    found.push_back(std::move(entry));
  }
  return found;
}

}  // namespace cod3::camo
